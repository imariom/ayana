#pragma once

// Localization (M3-G step 19, D-191): string tables by language. Each language is a .strings asset named by its code
// (Localization/en.strings, Localization/pt.strings):
//   # Ayana strings
//   menu.start = Start
//   menu.quit = Quit\nthe game        (\n is a line break, \\ a backslash)
// A key the current language lacks reads from the project's default language, then is shown as the key itself, so
// a missing translation is visible but never blank. UI Text shows its Key's string when it has one.

#include "ayana/core/Types.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::assets {
class AssetDatabase;
}

namespace ayana::scene {

class Localization {
public:
    // Every language's table, and the one to fall back to. The current language starts as the default.
    void set(std::map<std::string, std::map<std::string, std::string>> tables, std::string defaultLanguage);
    void clear();

    // The string for `key`: the current language's, the default's, or the key itself.
    std::string get(std::string_view key) const;
    bool has(std::string_view key) const; // in the current or the default language
    bool setLanguage(std::string_view code); // false if there's no such language
    const std::string& language() const { return m_language; }
    const std::string& defaultLanguage() const { return m_default; }
    std::vector<std::string> languages() const; // their codes, sorted
    bool empty() const { return m_tables.empty(); }

private:
    std::map<std::string, std::map<std::string, std::string>> m_tables;
    std::string m_language, m_default;
};

// The game's strings (one set per process: the player, a playtest or the editor).
Localization& strings();

// A .strings file's key -> string. Lines that aren't `key = string` are errors (the rest is read).
std::map<std::string, std::string> parseStrings(std::string_view text, std::vector<std::string>& errors);
// Every .strings asset of the project into strings(), the default language first chosen as `defaultLanguage`, else
// "en", else the first. Logs bad lines. How many languages.
usize loadStrings(const assets::AssetDatabase& assets, std::string_view defaultLanguage);

} // namespace ayana::scene
