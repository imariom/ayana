#pragma once

// The recovery copy (polish phase 2.2, D-093): unsaved work, kept in <project>/Library/Recovery so a crash, a
// freeze that has to be force quit, or a power cut doesn't take it. It's a copy: the scene file is never touched.
//
// Each editor session holds a lock file for as long as it runs; the operating system releases it however the
// process ends. A copy whose lock can be taken belongs to a session that's gone, and is offered for restoring.
// A process id wouldn't do: they're reused.

#include <ayana/core/Types.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace ayana::editor {

class Recovery {
public:
    // What's saved.
    struct Copy {
        std::string scenePath; // relative to Assets; empty: a scene never saved
        std::string sceneName;
        i64 savedAt = 0;   // Unix seconds
        std::string scene; // the scene file's text; empty: it had no changes
        // Files of the Code panel with changes (D-418).
        struct Code {
            std::string path; // relative to the project's folder
            std::string text;
            bool operator==(const Code&) const = default;
        };
        std::vector<Code> code = {};
    };
    // A copy left behind by a session that didn't close properly.
    struct Found {
        std::filesystem::path file;
        Copy copy;
    };

    // How often unsaved edits are copied while editing (Play and other risky moments copy at once).
    static constexpr float kIntervalSeconds = 60.0f;

    Recovery();
    ~Recovery(); // like close(false): whatever was written stays
    Recovery(const Recovery&) = delete;
    Recovery& operator=(const Recovery&) = delete;

    // Starts a session for the project at `root` (nothing is written until there's something to keep).
    void open(const std::filesystem::path& root);
    // Ends it. `finished`: the editor is closing the project properly (saved, or the changes were discarded), so
    // this session's copy goes.
    void close(bool finished);
    bool isOpen() const { return !m_folder.empty(); }

    // Writes this session's copy, replacing the last one in one step. False (and why, in `error`) if it can't.
    bool write(const Copy& copy, std::string* error = nullptr);
    // Removes this session's copy: there's nothing unsaved any more.
    void clear();
    bool hasCopy() const { return m_written; }

    // What to do this frame while editing.
    enum class Action { Nothing, Write, Clear };
    Action update(float dt, bool unsaved, bool playing);

    // Copies from sessions that are gone, newest first. A file that can't be read is renamed to *.unreadable
    // (kept, never deleted) and left out.
    std::vector<Found> orphans() const;
    // Deletes an orphan (restored or discarded).
    void discard(const Found& found) const;

private:
    class Lock;
    std::filesystem::path file(const char* extension) const;

    std::filesystem::path m_folder;
    std::string m_session;
    std::unique_ptr<Lock> m_lock;
    bool m_written = false;
    float m_unsavedFor = 0.0f;
};

} // namespace ayana::editor
