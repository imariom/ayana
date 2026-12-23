#include "SourceControl.h"

#include <ayana/platform/Platform.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

namespace ayana::editor {
namespace fs = std::filesystem;
namespace {

std::vector<std::string> split(std::string_view text, char by) {
    std::vector<std::string> out;
    while (!text.empty()) {
        const size_t at = text.find(by);
        out.emplace_back(text.substr(0, at));
        if (at == std::string_view::npos) break;
        text.remove_prefix(at + 1);
    }
    return out;
}

std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

// A file that Git reads what it's told from: names and messages with anything in them.
struct Told {
    fs::path file;
    explicit Told(std::string_view text) {
        static std::atomic<int> count = 0;
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        file = fs::temp_directory_path() / ("ayana-git-" + std::to_string(now) + "-" + std::to_string(count++));
        std::ofstream(file, std::ios::binary) << text;
    }
    ~Told() {
        std::error_code ec;
        fs::remove(file, ec);
    }
    Told(const Told&) = delete;
    Told& operator=(const Told&) = delete;
};

std::string listed(const std::vector<SourceControl::File>& files) {
    std::string out;
    for (const SourceControl::File& f : files) (out += f.path) += '\0';
    return out;
}

constexpr usize kMostText = 200'000; // of a difference

} // namespace

SourceControl::SourceControl(platform::Platform& platform) : m_platform(platform) {
    // Git must not wait for a password in a terminal nobody looks at: it fails, and says so.
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "GIT_TERMINAL_PROMPT", "0", true);
    m_thread = std::jthread([this](std::stop_token stop) {
        while (!stop.stop_requested()) {
            Work work{};
            Difference wanted;
            bool looks = false;
            {
                std::unique_lock lock(m_mutex);
                const bool woken = m_wake.wait_for(lock, stop, std::chrono::seconds(5), [this] { return m_again || !m_work.empty() || m_difference.wanted; });
                if (stop.stop_requested()) return;
                if (!m_work.empty()) {
                    work = std::move(m_work.front());
                    m_work.pop_front();
                    m_running = work.what;
                    m_error.clear();
                } else if (m_difference.wanted) {
                    m_difference.wanted = false;
                    wanted = m_difference;
                    wanted.wanted = true;
                }
                looks = !work.run && (m_again || !woken);
                if (looks) m_again = false;
            }
            if (work.run) {
                std::string error = work.run();
                Info info = look();
                std::scoped_lock lock(m_mutex);
                m_error = std::move(error);
                m_info = std::make_shared<Info>(std::move(info));
                m_running.clear();
                m_difference = {};
                ++m_done;
                continue;
            }
            if (wanted.wanted) {
                std::string text = look(wanted.path, wanted.commit);
                std::scoped_lock lock(m_mutex);
                if (m_difference.path == wanted.path && m_difference.commit == wanted.commit) {
                    m_difference.text = std::move(text);
                    m_difference.known = true;
                }
            }
            if (looks) {
                Info info = look();
                std::scoped_lock lock(m_mutex);
                if (!m_again) { // else another project was opened meanwhile
                    if (info.files != m_info->files) m_difference.known = m_difference.wanted = false;
                    m_info = std::make_shared<Info>(std::move(info));
                }
            }
        }
    });
}

SourceControl::~SourceControl() {
    m_thread.request_stop();
    m_wake.notify_all();
}

void SourceControl::open(const fs::path& folder) {
    std::scoped_lock lock(m_mutex);
    if (folder == m_folder) return;
    m_folder = folder;
    m_info = std::make_shared<Info>();
    m_error.clear();
    m_difference = {};
    m_again = true;
    m_wake.notify_all();
}

std::shared_ptr<const SourceControl::Info> SourceControl::info() const {
    std::scoped_lock lock(m_mutex);
    return m_info;
}

void SourceControl::refresh() {
    std::scoped_lock lock(m_mutex);
    m_again = true;
    m_wake.notify_all();
}

std::string SourceControl::running() const {
    std::scoped_lock lock(m_mutex);
    return !m_running.empty() ? m_running : m_work.empty() ? std::string() : m_work.front().what;
}

std::string SourceControl::error() const {
    std::scoped_lock lock(m_mutex);
    return m_error;
}

void SourceControl::clearError() {
    std::scoped_lock lock(m_mutex);
    m_error.clear();
}

void SourceControl::add(const char* what, std::function<std::string()> run) {
    std::scoped_lock lock(m_mutex);
    m_work.push_back({what, std::move(run)});
    m_wake.notify_all();
}

std::string SourceControl::git(std::vector<std::string> args, int* code, bool errors) const {
    fs::path folder;
    {
        std::scoped_lock lock(m_mutex);
        folder = m_folder;
    }
    if (folder.empty()) {
        if (code) *code = -1;
        return {};
    }
    // Names are names, not patterns; and looking takes no lock that a Git in a terminal would trip over.
    args.insert(args.begin(), {"git", "-C", folder.string(), "--literal-pathspecs", "--no-optional-locks", "--no-pager"});
    std::string out;
    const int result = m_platform.runProcess(args, &out, errors);
    if (code) *code = result;
    return out;
}

std::string SourceControl::change(std::vector<std::string> args) const {
    int code = 0;
    std::string said = trimmed(git(std::move(args), &code, true));
    if (code == 0) return {};
    return said.empty() ? "Git couldn't do that." : said;
}

SourceControl::Info SourceControl::look() const {
    Info info;
    info.looked = true;
    int code = 0;
    const std::string status = git({"status", "--porcelain=v1", "--branch", "-z", "--untracked-files=all", "--no-renames", "--", "."}, &code);
    if (code != 0) {
        int has = 0;
        git({"--version"}, &has);
        info.installed = has == 0;
        return info;
    }
    const std::string prefix = trimmed(git({"rev-parse", "--show-prefix"})); // where the project is in a larger repository
    for (const std::string& line : split(status, '\0')) {
        if (line.starts_with("## ")) { // ## main...origin/main [ahead 1, behind 2]
            std::string head = line.substr(3);
            for (const std::string_view first : {"No commits yet on ", "Initial commit on "})
                if (head.starts_with(first)) head.erase(0, first.size());
            const auto number = [&](std::string_view word) {
                int n = 0;
                if (const size_t at = head.find(word); at != std::string::npos) std::from_chars(head.data() + at + word.size(), head.data() + head.size(), n);
                return n;
            };
            if (const size_t dots = head.find("..."); dots != std::string::npos) {
                info.upstream = head.find("[gone]") == std::string::npos;
                info.ahead = number("ahead ");
                info.behind = number("behind ");
                head.resize(dots);
            }
            info.branch = head.starts_with("HEAD (no branch)") ? "no branch" : head;
            continue;
        }
        if (line.size() < 4) continue;
        const char x = line[0], y = line[1];
        File f{line.substr(3), State::Changed, true};
        if (f.path.starts_with(prefix)) f.path.erase(0, prefix.size());
        if (x == 'U' || y == 'U' || (x == 'A' && y == 'A') || (x == 'D' && y == 'D')) f.state = State::Conflict;
        else if (x == '?' || x == 'A') f = {std::move(f.path), State::New, false};
        else if (x == 'D' || y == 'D') f.state = State::Deleted;
        info.files.push_back(std::move(f));
    }
    std::ranges::sort(info.files, {}, &File::path);
    info.branches = split(trimmed(git({"for-each-ref", "--format=%(refname:short)", "--sort=refname", "refs/heads"})), '\n');
    info.remote = !trimmed(git({"remote"})).empty();
    for (const std::string& line : split(git({"log", "-n", "100", "-z", "--format=%H%x1f%s%x1f%an%x1f%at", "--", "."}), '\0')) {
        std::vector<std::string> part = split(line, '\x1f');
        if (part.size() != 4) continue;
        Commit c{std::move(part[0]), std::move(part[1]), std::move(part[2])};
        std::from_chars(part[3].data(), part[3].data() + part[3].size(), c.time);
        info.commits.push_back(std::move(c));
    }
    return info;
}

std::string SourceControl::look(const std::string& path, const std::string& commit) const {
    std::string text;
    int code = 0;
    if (!commit.empty()) {
        text = git({"show", "--no-color", "--no-ext-diff", "--no-textconv", "--format=%B", "--stat", "--patch", commit, "--", "."}, &code);
    } else {
        text = git({"diff", "--no-color", "--no-ext-diff", "--no-textconv", "HEAD", "--", path}, &code);
        if (code != 0 || text.empty()) { // a new file: all of it
            fs::path file;
            {
                std::scoped_lock lock(m_mutex);
                file = m_folder / fs::path(std::u8string(path.begin(), path.end()));
            }
            std::ifstream in(file, std::ios::binary);
            std::string all(kMostText, '\0');
            in.read(all.data(), static_cast<std::streamsize>(all.size()));
            all.resize(static_cast<usize>(in.gcount()));
            if (all.find('\0') != std::string::npos) return "A new file that isn't text.";
            for (const std::string& line : split(all, '\n')) text += "+" + line + "\n";
        }
    }
    if (text.size() > kMostText) {
        text.resize(kMostText);
        text += "\n... and more";
    }
    return text.empty() ? "Nothing to show." : text;
}

std::string SourceControl::difference(const std::string& path, const std::string& commit) {
    std::scoped_lock lock(m_mutex);
    if (m_difference.path != path || m_difference.commit != commit || (!m_difference.known && m_difference.text.empty() && !m_difference.wanted)) {
        m_difference = {path, commit, {}, true, false};
        m_wake.notify_all();
    } else if (!m_difference.known && !m_difference.wanted) { // it changed: the old one shows until the new one is there
        m_difference.wanted = true;
        m_wake.notify_all();
    }
    return m_difference.text;
}

void SourceControl::start() {
    add("Starting a repository", [this]() -> std::string {
        fs::path folder;
        {
            std::scoped_lock lock(m_mutex);
            folder = m_folder;
        }
        if (std::error_code ec; !fs::exists(folder / ".gitignore", ec)) // as for a new project (D-308)
            std::ofstream(folder / ".gitignore") << "# Made again by the editor\nLibrary/\nBuild/\n\n# System files\n.DS_Store\nThumbs.db\n";
        if (change({"init", "-b", "main"}).empty()) return {};
        return change({"init"}); // Git before 2.28 has no -b
    });
}

void SourceControl::commit(std::vector<File> files, std::string message) {
    add("Committing", [this, files = std::move(files), message = std::move(message)]() -> std::string {
        const Told names(listed(files)), text(message);
        const std::string from = "--pathspec-from-file=" + names.file.string();
        if (std::string error = change({"add", "--all", from, "--pathspec-file-nul"}); !error.empty()) return error;
        int merging = 0;
        git({"rev-parse", "--quiet", "--verify", "MERGE_HEAD"}, &merging);
        if (merging == 0) return change({"commit", "--file", text.file.string()}); // a merge is committed as a whole
        return change({"commit", "--file", text.file.string(), "--only", from, "--pathspec-file-nul"});
    });
}

void SourceControl::discard(std::vector<File> files) {
    add("Discarding", [this, files = std::move(files)]() -> std::string {
        std::vector<File> back, added;
        for (const File& f : files) (f.committed ? back : added).push_back(f);
        if (!added.empty()) { // the editor has moved the files away; a repository that knew of them forgets them
            const Told names(listed(added));
            change({"rm", "--cached", "--force", "--quiet", "--ignore-unmatch", "--pathspec-from-file=" + names.file.string(), "--pathspec-file-nul"});
        }
        if (back.empty()) return {};
        const Told names(listed(back));
        return change({"restore", "--source=HEAD", "--staged", "--worktree", "--pathspec-from-file=" + names.file.string(), "--pathspec-file-nul"});
    });
}

void SourceControl::switchTo(std::string branch) {
    add("Switching branches", [this, branch = std::move(branch)] { return change({"switch", branch}); });
}

void SourceControl::branchOff(std::string name) {
    add("Making a branch", [this, name = std::move(name)]() -> std::string {
        if (!change({"check-ref-format", "--branch", name}).empty()) return "\"" + name + "\" can't be a branch's name.";
        return change({"switch", "--create", name});
    });
}

void SourceControl::pull() {
    // Only when there's nothing to merge: that needs more than a button.
    add("Pulling", [this] { return change({"pull", "--ff-only"}); });
}

void SourceControl::push() {
    add("Pushing", [this, first = !info()->upstream] {
        return first ? change({"push", "--set-upstream", "origin", "HEAD"}) : change({"push"});
    });
}

} // namespace ayana::editor
