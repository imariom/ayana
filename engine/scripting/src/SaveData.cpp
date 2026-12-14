#include "ayana/scripting/SaveData.h"

#include "Json.h"

#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>

namespace ayana::scripting {

namespace fs = std::filesystem;
using Kind = api::CallbackValue::Kind;

namespace {
constexpr const char* kValuesFile = "values.json";
constexpr const char* kFilesFolder = "files";

std::optional<std::string> readText(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(f), {});
}
} // namespace

bool SaveData::open(fs::path folder, std::string& error) {
    m_folder = std::move(folder);
    m_values.clear();
    m_dirty = false;
    m_broken = false;
    if (m_folder.empty()) return true;
    const std::optional<std::string> text = readText(m_folder / kValuesFile);
    if (!text) return true; // nothing saved yet
    std::string why;
    const std::optional<json::Value> root = json::parse(*text, why);
    if (!root || root->kind != json::Value::Kind::Object) {
        m_broken = true;
        error = std::format("save data: {} can't be read ({}); it is left as it is and nothing is saved over it",
                            (m_folder / kValuesFile).generic_string(), root ? "not an object" : why);
        return false;
    }
    for (const auto& [key, v] : root->fields) {
        api::CallbackValue out;
        switch (v.kind) {
        case json::Value::Kind::Bool:
            out.kind = Kind::Bool;
            out.number = v.boolean ? 1.0 : 0.0;
            break;
        case json::Value::Kind::Number:
            out.kind = Kind::Number;
            out.number = v.number;
            break;
        case json::Value::Kind::String:
            out.kind = Kind::String;
            out.text = v.text;
            break;
        case json::Value::Kind::Object: { // {"vector": [x, y, z]}
            const json::Value* xyz = v.field("vector");
            if (!xyz || xyz->kind != json::Value::Kind::Array || xyz->items.size() != 3) continue;
            out.kind = Kind::Vector;
            out.vector = {static_cast<float>(xyz->items[0].number), static_cast<float>(xyz->items[1].number),
                          static_cast<float>(xyz->items[2].number)};
            break;
        }
        default: continue;
        }
        m_values[key] = std::move(out);
    }
    return true;
}

bool SaveData::set(std::string_view key, const api::CallbackValue& value, std::string& error) {
    if (key.empty()) {
        error = "save.set: the key is empty";
        return false;
    }
    switch (value.kind) {
    case Kind::Nil: remove(key); return true;
    case Kind::Entity: error = "save.set: an object can't be saved (save its name or what you need of it)"; return false;
    case Kind::Number:
        if (!std::isfinite(value.number)) {
            error = "save.set: the number isn't finite (NaN or infinity)";
            return false;
        }
        break;
    default: break;
    }
    auto it = m_values.find(key);
    if (it == m_values.end()) it = m_values.emplace(std::string(key), api::CallbackValue{}).first;
    it->second = value;
    m_dirty = true;
    return true;
}

const api::CallbackValue* SaveData::get(std::string_view key) const {
    const auto it = m_values.find(key);
    return it != m_values.end() ? &it->second : nullptr;
}

bool SaveData::remove(std::string_view key) {
    const auto it = m_values.find(key);
    if (it == m_values.end()) return false;
    m_values.erase(it);
    m_dirty = true;
    return true;
}

bool SaveData::flush(std::string& error) {
    if (!m_dirty || m_folder.empty()) return true;
    if (m_broken) {
        error = std::format("save data: not saved, {} couldn't be read when the game started",
                            (m_folder / kValuesFile).generic_string());
        return false;
    }
    json::Value root;
    root.kind = json::Value::Kind::Object;
    for (const auto& [key, v] : m_values) {
        json::Value out;
        switch (v.kind) {
        case Kind::Bool:
            out.kind = json::Value::Kind::Bool;
            out.boolean = v.number != 0.0;
            break;
        case Kind::Number:
            out.kind = json::Value::Kind::Number;
            out.number = v.number;
            break;
        case Kind::String:
            out.kind = json::Value::Kind::String;
            out.text = v.text;
            break;
        case Kind::Vector: {
            out.kind = json::Value::Kind::Object;
            json::Value xyz;
            xyz.kind = json::Value::Kind::Array;
            for (const float c : {v.vector.x, v.vector.y, v.vector.z}) {
                json::Value n;
                n.kind = json::Value::Kind::Number;
                n.number = static_cast<double>(c);
                xyz.items.push_back(n);
            }
            out.fields.emplace_back("vector", std::move(xyz));
            break;
        }
        default: continue;
        }
        root.fields.emplace_back(key, std::move(out));
    }
    if (!writeAtomically(m_folder / kValuesFile, json::write(root, true) + "\n", error)) return false;
    m_dirty = false;
    return true;
}

bool SaveData::validName(std::string_view name, std::string& error) {
    bool ok = !name.empty() && name.size() <= 64 && name != "." && name != "..";
    for (const char c : name)
        ok = ok && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                    c == '_' || c == '.');
    if (!ok)
        error = std::format("'{}' isn't a save file name: use letters, digits, '-', '_' and '.' (up to 64)", name);
    return ok;
}

bool SaveData::writeFile(std::string_view name, std::string_view text, std::string& error) {
    if (!validName(name, error)) return false;
    if (m_folder.empty()) {
        error = "save.write: there's no save folder here";
        return false;
    }
    return writeAtomically(m_folder / kFilesFolder / std::string(name), text, error);
}

std::optional<std::string> SaveData::readFile(std::string_view name, std::string& error) const {
    if (!validName(name, error) || m_folder.empty()) return std::nullopt;
    return readText(m_folder / kFilesFolder / std::string(name));
}

bool SaveData::removeFile(std::string_view name, std::string& error) {
    if (!validName(name, error) || m_folder.empty()) return false;
    std::error_code ec;
    const bool removed = fs::remove(m_folder / kFilesFolder / std::string(name), ec);
    if (ec) error = std::format("save.remove_file('{}'): {}", name, ec.message());
    return removed;
}

bool SaveData::writeAtomically(const fs::path& path, std::string_view text, std::string& error) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) {
        error = std::format("save data: can't make {}: {}", path.parent_path().generic_string(), ec.message());
        return false;
    }
    fs::path temp = path;
    temp += ".tmp";
    {
        std::ofstream f(temp, std::ios::binary | std::ios::trunc);
        f.write(text.data(), static_cast<std::streamsize>(text.size()));
        f.flush();
        if (!f) {
            error = std::format("save data: can't write {}", temp.generic_string());
            return false;
        }
    }
    fs::rename(temp, path, ec); // replaces the old file in one step
    if (ec) {
        fs::remove(temp, ec);
        error = std::format("save data: can't replace {}", path.generic_string());
        return false;
    }
    return true;
}

fs::path SaveData::userFolder(std::string_view game) {
    std::string name;
    for (const char c : game)
        name += (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
                 c == '|' || static_cast<unsigned char>(c) < 0x20)
                    ? '_'
                    : c;
    if (name.empty() || name == "." || name == "..") name = "Ayana Game";
    const auto env = [](const char* var) -> fs::path {
        const char* v = std::getenv(var);
        return v && *v ? fs::path(v) : fs::path();
    };
#if defined(_WIN32)
    fs::path base = env("APPDATA");
    if (base.empty()) base = env("USERPROFILE") / "AppData" / "Roaming";
#elif defined(__APPLE__)
    fs::path base = env("HOME") / "Library" / "Application Support";
#else
    fs::path base = env("XDG_DATA_HOME");
    if (base.empty()) base = env("HOME") / ".local" / "share";
#endif
    return base / fs::path(std::u8string(reinterpret_cast<const char8_t*>(name.data()), name.size())); // UTF-8
}

fs::path SaveData::projectFolder(const fs::path& projectRoot) { return projectRoot / "Library" / "SaveData"; }

int SaveData::clear(const fs::path& folder, std::string& error) {
    std::error_code ec;
    if (!fs::exists(folder, ec)) return 0;
    int files = 0;
    for (auto it = fs::recursive_directory_iterator(folder, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
        files += it->is_regular_file(ec) ? 1 : 0;
    fs::remove_all(folder, ec);
    if (ec) {
        error = std::format("can't delete {}: {}", folder.generic_string(), ec.message());
        return -1;
    }
    return files;
}

} // namespace ayana::scripting
