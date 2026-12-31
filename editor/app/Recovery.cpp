#include "Recovery.h"

#include <ayana/core/Debugger.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>
#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace ayana::editor {

namespace fs = std::filesystem;

// An exclusive lock on a file, held while this object lives. Child processes (dotnet, cmake and the build servers
// they leave running) must not inherit it, or the lock would outlive a crashed editor.
class Recovery::Lock {
public:
    static std::unique_ptr<Lock> take(const fs::path& path) {
#if defined(_WIN32)
        // No sharing: a second open fails while this handle is open. Handles aren't inherited by default.
        const HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return nullptr;
        return std::unique_ptr<Lock>(new Lock(h));
#else
        const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (fd < 0) return nullptr;
        if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
            ::close(fd);
            return nullptr;
        }
        return std::unique_ptr<Lock>(new Lock(fd));
#endif
    }
#if defined(_WIN32)
    ~Lock() { CloseHandle(m_handle); }

private:
    explicit Lock(HANDLE h) : m_handle(h) {}
    HANDLE m_handle;
#else
    ~Lock() { ::close(m_fd); }

private:
    explicit Lock(int fd) : m_fd(fd) {}
    int m_fd;
#endif
};

namespace {

constexpr const char* kHeader = "ayana-recovery 1";

std::optional<Recovery::Copy> read(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    std::string line;
    if (!f || !std::getline(f, line) || line != kHeader) return std::nullopt;
    Recovery::Copy copy;
    usize size = 0;
    std::vector<usize> sizes; // of the code
    while (std::getline(f, line) && line != "---") {
        const auto space = line.find(' ');
        const std::string key = line.substr(0, space);
        const std::string value = space == std::string::npos ? std::string() : line.substr(space + 1);
        if (key == "scene") copy.scenePath = value;
        else if (key == "name") copy.sceneName = value;
        else if (key == "time") copy.savedAt = std::strtoll(value.c_str(), nullptr, 10);
        else if (key == "bytes") size = static_cast<usize>(std::strtoull(value.c_str(), nullptr, 10));
        else if (key == "code") { // "code 120 Assets/Scripts/coin.lua"
            const auto gap = value.find(' ');
            if (gap == std::string::npos) return std::nullopt;
            sizes.push_back(static_cast<usize>(std::strtoull(value.c_str(), nullptr, 10)));
            copy.code.push_back({value.substr(gap + 1), {}});
        }
    }
    const std::string all(std::istreambuf_iterator<char>(f), {});
    // The sizes show a file that was cut short.
    if (line != "---" || (size == 0 && sizes.empty())) return std::nullopt;
    usize from = 0;
    const auto take = [&](usize n, std::string& into) {
        if (n > all.size() - from) return false;
        into = all.substr(from, n);
        from += n;
        return true;
    };
    if (!take(size, copy.scene)) return std::nullopt;
    for (usize i = 0; i < sizes.size(); ++i)
        if (!take(sizes[i], copy.code[i].text)) return std::nullopt;
    if (from != all.size()) return std::nullopt;
    return copy;
}

} // namespace

Recovery::Recovery() = default;
Recovery::~Recovery() { close(false); }

fs::path Recovery::file(const char* extension) const { return m_folder / (m_session + extension); }

void Recovery::open(const fs::path& root) {
    close(false);
    m_folder = root / "Library" / "Recovery";
    // Unique across sessions: when it started and which process it is (plus a count, for two in one process).
    static int s_count = 0;
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
    m_session = std::format("session-{}-{}-{}", now, currentProcessId(), ++s_count);
}

void Recovery::close(bool finished) {
    if (finished) clear();
    const bool held = m_lock != nullptr;
    m_lock.reset();
    if (held && !m_written) {
        std::error_code ec;
        fs::remove(file(".lock"), ec);
    }
    m_folder.clear();
    m_session.clear();
    m_written = false;
    m_unsavedFor = 0.0f;
}

bool Recovery::write(const Copy& copy, std::string* error) {
    const auto fail = [error](std::string why) {
        if (error) *error = std::move(why);
        return false;
    };
    if (!isOpen()) return fail("no project is open");
    std::error_code ec;
    fs::create_directories(m_folder, ec);
    if (ec) return fail(std::format("can't create {}: {}", m_folder.string(), ec.message()));
    if (!m_lock) m_lock = Lock::take(file(".lock"));
    if (!m_lock) return fail("can't lock the recovery folder");
    // Written aside, then moved over the old copy: a crash while writing leaves the previous one whole.
    const fs::path temp = file(".tmp");
    {
        std::ofstream f(temp, std::ios::binary | std::ios::trunc);
        f << kHeader << '\n'
          << "scene " << copy.scenePath << '\n'
          << "name " << copy.sceneName << '\n'
          << "time " << copy.savedAt << '\n'
          << "bytes " << copy.scene.size() << '\n';
        for (const Copy::Code& c : copy.code) f << "code " << c.text.size() << ' ' << c.path << '\n';
        f << "---\n" << copy.scene;
        for (const Copy::Code& c : copy.code) f << c.text;
        f.flush();
        if (!f) return fail(std::format("can't write {}", temp.string()));
    }
    fs::rename(temp, file(".recovery"), ec);
    if (ec) return fail(std::format("can't replace the recovery copy: {}", ec.message()));
    m_written = true;
    m_unsavedFor = 0.0f;
    return true;
}

void Recovery::clear() {
    m_unsavedFor = 0.0f;
    if (!m_written) return;
    std::error_code ec;
    fs::remove(file(".recovery"), ec);
    m_written = false;
}

Recovery::Action Recovery::update(float dt, bool unsaved, bool playing) {
    if (!isOpen()) return Action::Nothing;
    // During Play the scene is the running game's: the copy made when Play started is the one to keep.
    if (playing) return Action::Nothing;
    if (!unsaved) {
        m_unsavedFor = 0.0f;
        return m_written ? Action::Clear : Action::Nothing;
    }
    m_unsavedFor += dt;
    if (m_unsavedFor < kIntervalSeconds) return Action::Nothing;
    m_unsavedFor = 0.0f;
    return Action::Write;
}

std::vector<Recovery::Found> Recovery::orphans() const {
    std::vector<Found> out;
    std::error_code ec;
    if (!isOpen() || !fs::is_directory(m_folder, ec)) return out;
    std::vector<fs::path> copies, locks;
    for (const auto& entry : fs::directory_iterator(m_folder, ec)) {
        if (entry.path().stem().string() == m_session) continue;
        if (entry.path().extension() == ".recovery") copies.push_back(entry.path());
        else if (entry.path().extension() == ".lock") locks.push_back(entry.path());
    }
    for (const fs::path& path : copies) {
        fs::path lockPath = path;
        lockPath.replace_extension(".lock");
        if (fs::exists(lockPath, ec) && !Lock::take(lockPath)) continue; // an editor that's still running
        if (std::optional<Copy> copy = read(path)) {
            out.push_back({path, std::move(*copy)});
        } else {
            fs::path kept = path;
            kept += ".unreadable";
            fs::rename(path, kept, ec);
        }
    }
    // Locks left by dead sessions with no copy are litter.
    for (const fs::path& lockPath : locks) {
        fs::path copy = lockPath;
        copy.replace_extension(".recovery");
        if (!fs::exists(copy, ec) && Lock::take(lockPath)) fs::remove(lockPath, ec);
    }
    std::sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return a.copy.savedAt > b.copy.savedAt; });
    return out;
}

void Recovery::discard(const Found& found) const {
    std::error_code ec;
    fs::remove(found.file, ec);
    fs::path lockPath = found.file;
    lockPath.replace_extension(".lock");
    fs::remove(lockPath, ec);
}

} // namespace ayana::editor
