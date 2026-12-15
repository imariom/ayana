#include "ayana/scene/Localization.h"

#include "ayana/assets/AssetDatabase.h"
#include "ayana/core/Log.h"

#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>

namespace ayana::scene {

Localization& strings() {
    static Localization instance;
    return instance;
}

void Localization::set(std::map<std::string, std::map<std::string, std::string>> tables, std::string defaultLanguage) {
    m_tables = std::move(tables);
    m_default = std::move(defaultLanguage);
    m_language = m_default;
}

void Localization::clear() {
    m_tables.clear();
    m_language.clear();
    m_default.clear();
}

std::string Localization::get(std::string_view key) const {
    for (const std::string* lang : {&m_language, &m_default})
        if (const auto t = m_tables.find(*lang); t != m_tables.end())
            if (const auto s = t->second.find(std::string(key)); s != t->second.end()) return s->second;
    return std::string(key);
}

bool Localization::has(std::string_view key) const {
    for (const std::string* lang : {&m_language, &m_default})
        if (const auto t = m_tables.find(*lang); t != m_tables.end() && t->second.contains(std::string(key))) return true;
    return false;
}

bool Localization::setLanguage(std::string_view code) {
    if (!m_tables.contains(std::string(code))) return false;
    m_language = code;
    return true;
}

std::vector<std::string> Localization::languages() const {
    std::vector<std::string> out;
    for (const auto& [code, table] : m_tables) out.push_back(code);
    return out;
}

std::map<std::string, std::string> parseStrings(std::string_view text, std::vector<std::string>& errors) {
    std::map<std::string, std::string> out;
    int n = 0;
    usize at = 0;
    const auto trim = [](std::string_view s) {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
        return s;
    };
    while (at <= text.size()) {
        const usize end = std::min(text.find('\n', at), text.size());
        const std::string_view line = trim(text.substr(at, end - at));
        ++n;
        at = end + 1;
        if (!line.empty() && line[0] != '#') {
            const usize eq = line.find('=');
            const std::string_view key = eq == std::string_view::npos ? std::string_view() : trim(line.substr(0, eq));
            if (key.empty()) errors.push_back(std::format("line {}: expected key = string", n));
            else {
                std::string value;
                const std::string_view raw = trim(line.substr(eq + 1));
                for (usize i = 0; i < raw.size(); ++i) {
                    if (raw[i] == '\\' && i + 1 < raw.size() && (raw[i + 1] == 'n' || raw[i + 1] == '\\')) {
                        value += raw[i + 1] == 'n' ? '\n' : '\\';
                        ++i;
                    } else {
                        value += raw[i];
                    }
                }
                if (out.contains(std::string(key))) errors.push_back(std::format("line {}: '{}' is there twice", n, key));
                out[std::string(key)] = std::move(value);
            }
        }
        if (end == text.size()) break;
    }
    return out;
}

usize loadStrings(const assets::AssetDatabase& assets, std::string_view defaultLanguage) {
    std::map<std::string, std::map<std::string, std::string>> tables;
    for (const assets::AssetInfo* a : assets.all()) {
        if (a->type != assets::AssetType::Strings) continue;
        const std::string code = std::filesystem::path(a->path).stem().string();
        std::ifstream f(assets.absolutePath(a->path), std::ios::binary);
        std::vector<std::string> errors;
        auto table = parseStrings(std::string(std::istreambuf_iterator<char>(f), {}), errors);
        for (const std::string& e : errors) log::warn("Strings '{}': {}", a->path, e);
        if (tables.contains(code)) log::warn("Strings: two files for the language '{}'; {} is used", code, a->path);
        tables[code] = std::move(table);
    }
    std::string def(defaultLanguage);
    if (!tables.contains(def)) def = tables.contains("en") ? "en" : tables.empty() ? std::string() : tables.begin()->first;
    if (!defaultLanguage.empty() && def != defaultLanguage && !tables.empty())
        log::warn("Strings: no '{}' strings for the default language; '{}' is used", defaultLanguage, def);
    const usize n = tables.size();
    strings().set(std::move(tables), def);
    return n;
}

} // namespace ayana::scene
