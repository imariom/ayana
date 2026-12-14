#pragma once

// Save data for scripts (M3-G step 8, D-172, D-180): a key-value store of values (save.set / save.get) and whole
// save files (save.write / save.read), in one folder per game:
//
//   <folder>/values.json      the key-value store, written by flush() (and when the game stops)
//   <folder>/files/<name>     save.write's files (slots), any text
//
// Every write goes to a temporary file first, then replaces the old one, so a crash never leaves half a save.
// Without a folder (the Console, tests) values live in memory only and files are an error.

#include "ayana/scripting/Api.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace ayana::scripting {

class SaveData {
public:
    // Reads the folder's store (a missing one is empty). "" keeps everything in memory. False (with `error`) if the
    // store is there but can't be read: it's left alone, and nothing is saved over it.
    bool open(std::filesystem::path folder, std::string& error);
    const std::filesystem::path& folder() const { return m_folder; }

    // A bool, number, string or vector; nil removes the key. False (with `error`) for an empty key or an entity.
    bool set(std::string_view key, const api::CallbackValue& value, std::string& error);
    const api::CallbackValue* get(std::string_view key) const;
    bool has(std::string_view key) const { return get(key) != nullptr; }
    bool remove(std::string_view key);
    bool dirty() const { return m_dirty; }
    // Writes the store if it changed. True if there was nothing to do, or no folder.
    bool flush(std::string& error);

    // Save files, by a plain name ("slot1", "options.json"): letters, digits, '-', '_' and '.', up to 64.
    bool writeFile(std::string_view name, std::string_view text, std::string& error);
    std::optional<std::string> readFile(std::string_view name, std::string& error) const; // nullopt: none (no error)
    bool removeFile(std::string_view name, std::string& error); // false: there was none (or `error`)

    // Where a shipped game saves: %APPDATA%\<game>, ~/Library/Application Support/<game>, $XDG_DATA_HOME/<game>
    // (or ~/.local/share/<game>). The name is made safe for a folder.
    static std::filesystem::path userFolder(std::string_view game);
    // Where the editor's Play mode and headless playtests save: <project>/Library/SaveData.
    static std::filesystem::path projectFolder(const std::filesystem::path& projectRoot);
    // Deletes a save folder and everything in it (Run > Clear Save Data). How many files went; -1 on an error.
    static int clear(const std::filesystem::path& folder, std::string& error);

private:
    static bool validName(std::string_view name, std::string& error);
    static bool writeAtomically(const std::filesystem::path& path, std::string_view text, std::string& error);

    std::filesystem::path m_folder;
    std::map<std::string, api::CallbackValue, std::less<>> m_values;
    bool m_dirty = false;
    bool m_broken = false; // the store couldn't be read: never written over
};

} // namespace ayana::scripting
