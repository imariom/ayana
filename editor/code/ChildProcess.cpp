#include "ChildProcess.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
extern char** environ;
#endif

namespace ayana::editor {

void ChildProcess::stop() {
    closeInput();
    end(0);
#if defined(_WIN32)
    if (m_out) CloseHandle(m_out);
    m_out = nullptr;
#else
    if (m_out >= 0) close(m_out);
    m_out = -1;
#endif
}

#if defined(_WIN32)

namespace {

std::wstring wide(std::string_view s) {
    std::wstring w(static_cast<usize>(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    return w;
}

// As CommandLineToArgvW reads it: backslashes count only before a quote.
std::wstring quoted(const std::string& arg) {
    std::wstring out = L"\"";
    usize slashes = 0;
    for (const wchar_t c : wide(arg)) {
        if (c == L'\\') ++slashes;
        else {
            if (c == L'"') out.append(slashes + 1, L'\\');
            slashes = 0;
        }
        out += c;
    }
    out.append(slashes, L'\\');
    return out + L"\"";
}

} // namespace

bool ChildProcess::start(const std::vector<std::string>& command, const std::filesystem::path& folder) {
    stop();
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE childIn = nullptr, childOut = nullptr;
    if (!CreatePipe(&childIn, &m_in, &inherit, 0)) return false;
    if (!CreatePipe(&m_out, &childOut, &inherit, 0)) {
        CloseHandle(childIn);
        closeInput();
        return false;
    }
    SetHandleInformation(m_in, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(m_out, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);

    // Only these three go to the program, not whatever else is open.
    HANDLE given[] = {childIn, childOut, nul};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> room(size);
    STARTUPINFOEXW info{};
    info.StartupInfo.cb = sizeof info;
    info.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    info.StartupInfo.hStdInput = childIn;
    info.StartupInfo.hStdOutput = childOut;
    info.StartupInfo.hStdError = nul;
    info.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
    bool ok = InitializeProcThreadAttributeList(info.lpAttributeList, 1, 0, &size) != 0;
    PROCESS_INFORMATION made{};
    if (ok) {
        std::wstring line;
        for (const std::string& a : command) line += (line.empty() ? L"" : L" ") + quoted(a);
        ok = UpdateProcThreadAttribute(info.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, given, sizeof given, nullptr, nullptr) &&
             CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | EXTENDED_STARTUPINFO_PRESENT, nullptr, folder.empty() ? nullptr : folder.c_str(), &info.StartupInfo, &made);
        DeleteProcThreadAttributeList(info.lpAttributeList);
    }
    CloseHandle(childIn);
    CloseHandle(childOut);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        stop();
        return false;
    }
    CloseHandle(made.hThread);
    m_process = made.hProcess;
    return true;
}

bool ChildProcess::write(std::string_view text) {
    while (!text.empty()) {
        DWORD n = 0;
        if (!m_in || !WriteFile(m_in, text.data(), static_cast<DWORD>(text.size()), &n, nullptr) || n == 0) return false;
        text.remove_prefix(n);
    }
    return true;
}

int ChildProcess::read(char* to, int most) {
    DWORD n = 0;
    return m_out && ReadFile(m_out, to, static_cast<DWORD>(most), &n, nullptr) ? static_cast<int>(n) : 0;
}

void ChildProcess::closeInput() {
    if (m_in) CloseHandle(m_in);
    m_in = nullptr;
}

void ChildProcess::end(int milliseconds) {
    if (!m_process) return;
    if (WaitForSingleObject(m_process, static_cast<DWORD>(milliseconds)) != WAIT_OBJECT_0) {
        TerminateProcess(m_process, 1);
        WaitForSingleObject(m_process, 2000);
    }
    CloseHandle(m_process);
    m_process = nullptr;
}

#else

bool ChildProcess::start(const std::vector<std::string>& command, const std::filesystem::path& folder) {
    stop();
    int in[2], out[2];
    if (pipe(in) != 0) return false;
    if (pipe(out) != 0) {
        close(in[0]);
        close(in[1]);
        return false;
    }
    // Nothing else that the editor starts may hold these open: the program would never see its input close.
    for (const int fd : {in[0], in[1], out[0], out[1]}) fcntl(fd, F_SETFD, FD_CLOEXEC);
    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_adddup2(&files, in[0], 0);
    posix_spawn_file_actions_adddup2(&files, out[1], 1);
    posix_spawn_file_actions_addopen(&files, 2, "/dev/null", O_WRONLY, 0);
    if (!folder.empty()) posix_spawn_file_actions_addchdir_np(&files, folder.c_str());
    std::vector<char*> args;
    for (const std::string& a : command) args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    pid_t pid = -1;
    const int failed = posix_spawnp(&pid, args[0], &files, nullptr, args.data(), environ);
    posix_spawn_file_actions_destroy(&files);
    close(in[0]);
    close(out[1]);
    m_in = in[1];
    m_out = out[0];
    if (failed != 0) {
        stop();
        return false;
    }
    m_pid = pid;
    return true;
}

bool ChildProcess::write(std::string_view text) {
    // Writing to a program that's gone gives an error here, and not a signal that ends the editor.
    sigset_t pipe, before;
    sigemptyset(&pipe);
    sigaddset(&pipe, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe, &before);
    bool ok = m_in >= 0;
    while (ok && !text.empty()) {
        const ssize_t n = ::write(m_in, text.data(), text.size());
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) ok = false;
        else text.remove_prefix(static_cast<usize>(n));
    }
    if (!ok && !sigismember(&before, SIGPIPE)) { // the one that waits is taken away before the mask is
        sigset_t waiting;
        sigpending(&waiting);
        int which = 0;
        if (sigismember(&waiting, SIGPIPE)) sigwait(&pipe, &which);
    }
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
    return ok;
}

int ChildProcess::read(char* to, int most) {
    for (;;) {
        const ssize_t n = m_out < 0 ? 0 : ::read(m_out, to, static_cast<usize>(most));
        if (n < 0 && errno == EINTR) continue;
        return n > 0 ? static_cast<int>(n) : 0;
    }
}

void ChildProcess::closeInput() {
    if (m_in >= 0) close(m_in);
    m_in = -1;
}

void ChildProcess::end(int milliseconds) {
    if (m_pid < 0) return;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    int status = 0;
    while (waitpid(m_pid, &status, WNOHANG) == 0) {
        if (std::chrono::steady_clock::now() >= until) {
            kill(m_pid, SIGKILL);
            waitpid(m_pid, &status, 0);
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    m_pid = -1;
}

#endif

} // namespace ayana::editor
