#pragma once

#include <ayana/core/Types.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ayana::platform {
class Platform;
}

namespace ayana::editor {

// The open project's Git repository, for the Source Control panel and the status bar (D-337). Git runs on a thread of its
// own, one command at a time, so the editor never waits for it; it's looked at every few seconds and after each command.
class SourceControl {
public:
    enum class State : u8 { Changed, New, Deleted, Conflict };
    struct File {
        std::string path; // in the project folder
        State state = State::Changed;
        bool committed = false; // the last commit has it: discarding brings that back, else the file goes
        bool operator==(const File&) const = default;
    };
    struct Commit {
        std::string id, title, author;
        i64 time = 0;
    };
    struct Info {
        std::string branch;      // empty: no repository, or no Git
        bool looked = false;     // the rest is known
        bool installed = true;   // Git is
        bool remote = false;     // there's one to push to
        bool upstream = false;   // the branch follows one there
        int ahead = 0, behind = 0;
        std::vector<File> files; // changed ones
        std::vector<std::string> branches;
        std::vector<Commit> commits; // the newest first
    };

    explicit SourceControl(platform::Platform& platform);
    ~SourceControl();
    SourceControl(const SourceControl&) = delete;
    SourceControl& operator=(const SourceControl&) = delete;

    void open(const std::filesystem::path& projectFolder); // empty: none
    std::shared_ptr<const Info> info() const;
    void refresh();

    // Each is done by the thread, in turn. `running` says which one now.
    void start(); // a repository in the project folder
    void commit(std::vector<File> files, std::string message);
    void discard(std::vector<File> files);
    void switchTo(std::string branch);
    void branchOff(std::string name); // a new branch from here, and onto it
    void pull();
    void push();
    std::string running() const; // "Committing", or empty
    std::string error() const;   // what the last one said when it failed
    void clearError();
    u64 done() const { return m_done; } // how many have ended; files may have changed when it grows

    // What changed in a file since the last commit, or in a whole commit, as `git diff` writes it. Empty while it's looked up.
    std::string difference(const std::string& path, const std::string& commit = {});

private:
    void add(const char* what, std::function<std::string()> run);
    std::string git(std::vector<std::string> args, int* code = nullptr, bool errors = false) const;
    std::string change(std::vector<std::string> args) const; // the error, or empty
    Info look() const;
    std::string look(const std::string& path, const std::string& commit) const;

    platform::Platform& m_platform;
    mutable std::mutex m_mutex;
    std::condition_variable_any m_wake;
    std::shared_ptr<const Info> m_info = std::make_shared<Info>();
    std::filesystem::path m_folder;
    struct Work {
        const char* what;
        std::function<std::string()> run;
    };
    std::deque<Work> m_work;
    std::string m_running, m_error;
    bool m_again = true; // look now
    struct Difference {
        std::string path, commit, text;
        bool wanted = false;
        bool known = false;
    } m_difference;
    std::atomic<u64> m_done = 0;
    std::jthread m_thread;
};

} // namespace ayana::editor
