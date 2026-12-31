// C#'s and C++'s help (TODO 8.2, D-420): programs that know the language, talked to in the Language Server Protocol. For C# that's
// Ayana's own, on the compiler in the .NET SDK (managed/Ayana.CodeHelp); for C++ it's clangd, when the computer has it. Without clangd,
// the engine's own functions are still known, from the headers a module is built with.

#include "ChildProcess.h"
#include "CodeHelp.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

namespace ayana::editor {

namespace fs = std::filesystem;
using nlohmann::json;
using Ask = CodeQuestion::Ask;

namespace {

std::string utf8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return {s.begin(), s.end()};
}

std::string uriOf(const fs::path& file) {
    const std::string s = utf8(file);
    std::string out = s.starts_with('/') ? "file://" : "file:///"; // "file:///C:/..."
    for (const char c : s) {
        if (std::isalnum(static_cast<unsigned char>(c)) || std::string_view("/-_.~:").find(c) != std::string_view::npos) out += c;
        else out += std::format("%{:02X}", static_cast<unsigned>(static_cast<unsigned char>(c)));
    }
    return out;
}

fs::path pathOf(std::string_view uri) {
    if (!uri.starts_with("file://")) return {};
    uri.remove_prefix(7);
    std::u8string s;
    for (usize i = 0; i < uri.size(); ++i) {
        if (uri[i] == '%' && i + 2 < uri.size() && std::isxdigit(static_cast<unsigned char>(uri[i + 1])) && std::isxdigit(static_cast<unsigned char>(uri[i + 2]))) {
            s += static_cast<char8_t>(std::stoi(std::string(uri.substr(i + 1, 2)), nullptr, 16));
            i += 2;
        } else {
            s += static_cast<char8_t>(uri[i]);
        }
    }
    if (s.size() > 2 && s[0] == u8'/' && s[2] == u8':') s.erase(0, 1); // "/C:/..."
    return fs::path(s).lexically_normal();
}

std::string textOf(const json& j, const char* key) {
    if (!j.is_object()) return {};
    const auto it = j.find(key);
    if (it == j.end()) return {};
    if (it->is_string()) return it->get<std::string>();
    return it->is_object() ? textOf(*it, "value") : std::string(); // a text with its kind
}
int numberOf(const json& j, const char* key, int without = 0) {
    if (!j.is_object()) return without;
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<int>() : without;
}
CodePos posOf(const json& j) { return {numberOf(j, "line"), numberOf(j, "character")}; }
CodeRange rangeOf(const json& j) { return j.is_object() ? CodeRange{posOf(j.value("start", json())), posOf(j.value("end", json()))} : CodeRange{}; }

std::string trimmed(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    usize n = 0;
    while (n < s.size() && std::isspace(static_cast<unsigned char>(s[n]))) ++n;
    return s.substr(n);
}

// The conversation: questions with numbers, whose answers may come in any order, and what the program says by itself.
class Server {
public:
    bool start(const std::vector<std::string>& command, const fs::path& folder) {
        if (!m_program.start(command, folder)) return false;
        m_alive = true;
        m_reader = std::thread([this] { read(); });
        json client = json::parse(R"({"processId": null, "capabilities": {
            "general": {"positionEncodings": ["utf-8"]},
            "offsetEncoding": ["utf-8"],
            "textDocument": {
                "publishDiagnostics": {"versionSupport": true},
                "completion": {"completionItem": {"snippetSupport": false, "documentationFormat": ["plaintext"]}},
                "hover": {"contentFormat": ["plaintext"]},
                "signatureHelp": {"signatureInformation": {"documentationFormat": ["plaintext"], "parameterInformation": {"labelOffsetSupport": true}}}
            }}})"); // offsetEncoding: as clangd named it before the protocol did
        client["rootUri"] = uriOf(folder);
        if (!ask("initialize", client, 20000)) return false; // the first start reads much from disk
        tell("initialized", json::object());
        return true;
    }
    ~Server() {
        if (m_alive) tell("exit", nullptr);
        m_program.closeInput();
        m_program.end(300);
        if (m_reader.joinable()) m_reader.join();
    }
    bool alive() const { return m_alive; }

    void tell(const char* method, json params) {
        json m = {{"jsonrpc", "2.0"}, {"method", method}};
        if (!params.is_null()) m["params"] = std::move(params);
        send(m);
    }
    std::optional<json> ask(const char* method, json params, int milliseconds = 4000) {
        const int id = ++m_id;
        send({{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", std::move(params)}});
        std::unique_lock lock(m_mutex);
        m_wake.wait_for(lock, std::chrono::milliseconds(milliseconds), [&] { return !m_alive || m_answers.contains(id); });
        const auto it = m_answers.find(id);
        if (it == m_answers.end()) return std::nullopt;
        json result = std::move(it->second);
        m_answers.erase(m_answers.begin(), std::next(it)); // and those that came too late
        return result;
    }

    // What's wrong with this version of the file. Nothing yet: another question is waiting, or it takes too long.
    std::optional<json> problems(const fs::path& file, int version, const std::function<bool()>& hurry) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        std::unique_lock lock(m_mutex);
        for (;;) {
            if (const auto it = m_problems.find(file); it != m_problems.end() && numberOf(it->second, "version", version) >= version) return it->second.value("diagnostics", json::array());
            if (!m_alive || std::chrono::steady_clock::now() > until) return json::array();
            m_wake.wait_for(lock, std::chrono::milliseconds(20));
            lock.unlock();
            const bool other = hurry();
            lock.lock();
            if (other) return std::nullopt;
        }
    }
    void forgetProblems(const fs::path& file) { // it has another text now
        const std::scoped_lock lock(m_mutex);
        m_problems.erase(file);
    }

private:
    void send(const json& m) {
        const std::string body = m.dump(-1, ' ', false, json::error_handler_t::replace);
        const std::scoped_lock lock(m_writing);
        if (!m_program.write(std::format("Content-Length: {}\r\n\r\n", body.size()) + body)) m_alive = false;
    }

    void read() {
        std::string got;
        char some[16384];
        while (const int n = m_program.read(some, sizeof some)) {
            got.append(some, static_cast<usize>(n));
            for (;;) {
                const usize head = got.find("\r\n\r\n");
                if (head == std::string::npos) break;
                usize size = 0;
                std::istringstream lines(got.substr(0, head));
                for (std::string line; std::getline(lines, line);)
                    if (line.starts_with("Content-Length:")) size = static_cast<usize>(std::strtoull(line.c_str() + 15, nullptr, 10));
                if (got.size() < head + 4 + size) break;
                const json m = json::parse(got.begin() + static_cast<std::ptrdiff_t>(head) + 4, got.begin() + static_cast<std::ptrdiff_t>(head + 4 + size), nullptr, false);
                got.erase(0, head + 4 + size);
                if (m.is_object()) message(m);
            }
        }
        m_alive = false;
        m_wake.notify_all();
    }

    void message(const json& m) {
        const std::string method = textOf(m, "method");
        if (method.empty()) {
            const std::scoped_lock lock(m_mutex);
            if (const int id = numberOf(m, "id", -1); id >= 0) m_answers[id] = m.value("result", json());
        } else if (method == "textDocument/publishDiagnostics") {
            const std::scoped_lock lock(m_mutex);
            const json p = m.value("params", json::object());
            m_problems[pathOf(textOf(p, "uri"))] = p;
        } else if (m.contains("id")) { // it asks something: nothing here has an answer
            send({{"jsonrpc", "2.0"}, {"id", m["id"]}, {"result", nullptr}});
        }
        m_wake.notify_all();
    }

    ChildProcess m_program;
    std::thread m_reader;
    std::mutex m_mutex, m_writing;
    std::condition_variable m_wake;
    std::map<int, json> m_answers;
    std::map<fs::path, json> m_problems;
    std::atomic<bool> m_alive = false;
    int m_id = 0;
};

CodeToken tokenOf(int kind) { // the protocol's kinds of names
    switch (kind) {
    case 2: case 3: case 4: return CodeToken::Function;
    case 7: case 8: case 9: case 13: case 22: case 25: return CodeToken::Type;
    case 14: return CodeToken::Keyword;
    case 20: case 21: return CodeToken::Constant;
    default: return CodeToken::Plain;
    }
}

class ServerHelper : public CodeHelper {
public:
    ServerHelper(std::vector<std::string> command, fs::path folder, const char* language) : m_command(std::move(command)), m_folder(std::move(folder)), m_language(language) {}

    std::string notice() const override { return m_notice; }

    std::optional<CodeAnswer> answer(const CodeQuestion& q, const std::function<bool()>& hurry) override {
        CodeAnswer a;
        if (!begin()) return a;
        if (show(q) && q.ask != Ask::Check) prepare(q, *m_server);
        if (q.ask == Ask::Check) {
            const std::optional<json> found = m_server->problems(q.file, m_open[q.file].version, hurry);
            if (!found) return std::nullopt;
            for (const json& d : *found) {
                CodeProblem p{rangeOf(d.value("range", json())), textOf(d, "message"), numberOf(d, "severity", 1) == 1};
                if (numberOf(d, "severity", 1) > 2) continue;
                tidyProblem(p);
                if (!p.message.empty()) a.problems.push_back(std::move(p));
            }
            return a;
        }
        const json where = {{"textDocument", {{"uri", uriOf(q.file)}}}, {"position", {{"line", q.at.line}, {"character", q.at.column}}}};
        if (q.ask == Ask::Offers) {
            const json r = m_server->ask("textDocument/completion", where).value_or(json());
            const json items = r.is_array() ? r : r.value("items", json::array());
            for (const json& i : items) {
                CodeOffer o;
                o.name = trimmed(textOf(i, "label"));
                o.insert = i.contains("textEdit") ? textOf(i["textEdit"], "newText") : textOf(i, "insertText");
                o.detail = textOf(i, "detail");
                o.doc = textOf(i, "documentation");
                o.kind = tokenOf(numberOf(i, "kind"));
                o.call = o.kind == CodeToken::Function;
                tidyOffer(o, i);
                if (!o.name.empty()) a.offers.push_back(std::move(o));
            }
        } else if (q.ask == Ask::Hover) {
            const json r = m_server->ask("textDocument/hover", where).value_or(json());
            tidyHover(r, a);
        } else if (q.ask == Ask::Call) {
            const json r = m_server->ask("textDocument/signatureHelp", where).value_or(json());
            const json all = r.is_object() ? r.value("signatures", json::array()) : json::array();
            const usize which = static_cast<usize>(std::max(numberOf(r, "activeSignature"), 0));
            if (!all.is_array() || which >= all.size()) return a;
            a.title = textOf(all[which], "label");
            a.doc = textOf(all[which], "documentation");
            a.params = paramsIn(a.title);
            a.param = numberOf(all[which], "activeParameter", numberOf(r, "activeParameter"));
        } else {
            const json r = m_server->ask("textDocument/definition", where).value_or(json());
            const json first = r.is_array() ? (r.empty() ? json() : r[0]) : r;
            a.place = pathOf(textOf(first, "uri"));
            if (a.place.empty()) a.doc = elsewhere();
            else a.placeAt = rangeOf(first.value("range", json())).from;
        }
        return a;
    }

protected:
    virtual void tidyProblem(CodeProblem&) const {}
    virtual void tidyOffer(CodeOffer&, const json&) const {}
    virtual void tidyHover(const json& r, CodeAnswer& a) const {
        a.title = textOf(r, "title");
        a.doc = textOf(r, "doc");
    }
    virtual const char* elsewhere() const { return ""; }
    virtual void prepare(const CodeQuestion&, Server&) const {} // a file that's asked about for the first time

    std::string m_notice;

private:
    struct Open {
        std::string text;
        int version = 0;
    };

    bool begin() {
        if (m_server && m_server->alive()) return true;
        m_server.reset();
        m_open.clear();
        if (m_starts == 3) return false; // it ends again and again
        ++m_starts;
        m_server = std::make_unique<Server>();
        if (m_server->start(m_command, m_folder)) return true;
        m_server.reset();
        m_notice = std::format("The help for {} couldn't start", m_language);
        return false;
    }

    bool show(const CodeQuestion& q) { // the file as it's in the panel now; true: for the first time
        Open& o = m_open[q.file];
        if (o.version > 0 && o.text == q.text) return false;
        m_server->forgetProblems(q.file);
        o.text = q.text;
        if (++o.version == 1)
            m_server->tell("textDocument/didOpen", {{"textDocument", {{"uri", uriOf(q.file)}, {"languageId", m_language == std::string_view("C#") ? "csharp" : "cpp"}, {"version", 1}, {"text", q.text}}}});
        else
            m_server->tell("textDocument/didChange", {{"textDocument", {{"uri", uriOf(q.file)}, {"version", o.version}}}, {"contentChanges", json::array({{{"text", q.text}}})}});
        // Others that were asked about: closed again, so that the disk counts for them.
        while (m_open.size() > 8) {
            auto old = m_open.begin();
            if (old->first == q.file) ++old;
            m_server->tell("textDocument/didClose", {{"textDocument", {{"uri", uriOf(old->first)}}}});
            m_open.erase(old);
        }
        return m_open[q.file].version == 1;
    }

    std::vector<std::string> m_command;
    fs::path m_folder;
    const char* m_language;
    std::unique_ptr<Server> m_server;
    std::map<fs::path, Open> m_open;
    int m_starts = 0;
};

// --- C# ---

class CSharpHelper final : public ServerHelper {
public:
    using ServerHelper::ServerHelper;

private:
    const char* elsewhere() const override { return "This is part of Ayana or .NET"; }
};

// --- C++ with clangd ---

class ClangdHelper final : public ServerHelper {
public:
    using ServerHelper::ServerHelper;

private:
    // clangd offers little before it has read a file's headers, which is when it says what's wrong for the first time, and listed the names
    // in them, a moment later.
    void prepare(const CodeQuestion& q, Server& server) const override {
        (void)server.problems(q.file, 1, [] { return false; });
        if (q.text.find("ayana/module") == std::string::npos) return;
        for (int i = 0; i < 60 && server.alive(); ++i) {
            const json found = server.ask("workspace/symbol", {{"query", "ayana::module::scene::find"}}).value_or(json());
            if (found.is_array() && !found.empty()) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }

    void tidyProblem(CodeProblem& p) const override {
        p.message = p.message.substr(0, p.message.find("\n\n")); // then come notes about other places
        if (p.message.starts_with("Unused parameter")) p.message.clear(); // onUpdate(float dt), just begun
        if (p.message.find("STL1000") != std::string::npos) p.message.clear(); // Visual Studio's library wants a newer clangd: not the script's fault
        if (const usize fix = p.message.find(" (fix available)"); fix != std::string::npos) p.message.erase(fix);
    }

    void tidyOffer(CodeOffer& o, const json& i) const override {
        if (o.doc.starts_with("From \"")) o.doc.erase(0, std::min(o.doc.find('\n'), o.doc.size() - 1) + 1); // which header
        std::ranges::replace(o.doc, '\n', ' ');
        const std::string filter = textOf(i, "filterText");
        const std::string label = o.name;
        if (!filter.empty()) o.name = filter;
        if (o.name.starts_with("_") || o.name.starts_with("operator") || o.name.starts_with("~")) { // the library's own insides
            o.name.clear();
            return;
        }
        if (o.insert.ends_with(" override")) { // a function of the base class: whole, with the names of what it gets
            static constexpr std::pair<std::string_view, std::string_view> kNames[] = {{"onUpdate(float", " dt"}, {"onLateUpdate(float", " dt"}, {"onFixedUpdate(float", " step"}, {"onTriggerEnter(Entity", " other"}, {"onTriggerExit(Entity", " other"},
                                                                                       {"onCollisionEnter(Entity", " other"}, {"onCollisionExit(Entity", " other"}, {"onSceneLoaded(std::string_view", " path"}, {"onAnimationEvent(std::string_view", " name"}};
            for (const auto& [function, name] : kNames)
                if (const usize at = o.insert.find(function); at != std::string::npos && o.insert[at + function.size()] == ')') o.insert.insert(at + function.size(), name);
            o.detail = o.insert;
            o.insert += " {\n\t$0\n}";
            if (const usize open = o.name.find('('); open != std::string::npos) o.name.erase(open);
            if (const usize space = o.name.rfind(' '); space != std::string::npos) o.name.erase(0, space + 1);
            return;
        }
        // "float" and "find(std::string_view name)" -> "Entity find(std::string_view name)"
        if (o.call && label.size() > o.name.size()) o.detail = o.detail.empty() ? label : o.detail + " " + label;
        if (const usize open = o.insert.find('('); o.call && open != std::string::npos) o.insert.erase(open);
    }

    // clangd writes a page: "field entity", where it's from, its type, the comment, and the declaration last.
    void tidyHover(const json& r, CodeAnswer& a) const override {
        const std::string text = r.is_object() ? textOf(r, "contents") : std::string();
        if (text.empty()) return;
        std::vector<std::string> parts;
        for (usize from = 0; from < text.size();) {
            const usize to = std::min(text.find("\n\n", from), text.size());
            parts.push_back(trimmed(text.substr(from, to - from)));
            from = to + 2;
        }
        std::istringstream last(parts.back());
        for (std::string line; std::getline(last, line);)
            if (!line.starts_with("//")) a.title += (a.title.empty() ? "" : " ") + trimmed(line);
        for (const char* access : {"public: ", "protected: ", "private: "})
            if (a.title.starts_with(access)) a.title.erase(0, std::string_view(access).size());
        if (const usize body = a.title.find(" {"); body != std::string::npos) a.title.erase(body);
        for (usize i = 1; i + 1 < parts.size(); ++i) {
            std::istringstream lines(parts[i]);
            for (std::string line; std::getline(lines, line);) {
                const bool about = std::ranges::any_of(std::initializer_list<std::string_view>{"Type:", "Parameters:", "- ", "Value =", "provided by", "Offset:", "Size:", "\xE2\x86\x92", "Passed"}, [&](std::string_view s) { return line.starts_with(s); });
                if (!about) a.doc += (a.doc.empty() ? "" : " ") + line;
            }
        }
    }
};

// How the project's C++ is compiled, for clangd: as CMake wrote it when it built the module; before that, as AyanaModuleConfig.cmake says.
fs::path compileCommands(const CodeHelpSetup& setup) {
    std::error_code ec;
    if (const fs::path built = setup.project / "Library" / "Build" / "Native"; fs::exists(built / "compile_commands.json", ec)) return built;
    const fs::path source = setup.project / "Source", folder = setup.project / "Library" / "CodeHelp";
    json all = json::array();
    std::vector<fs::path> files{source / "Module.cpp"}; // one at least: clangd takes the nearest for a file that isn't there
    if (fs::is_directory(source, ec))
        for (const auto& e : fs::recursive_directory_iterator(source, ec))
            if (e.path().extension() == ".cpp") files.push_back(e.path());
    for (const fs::path& f : files) {
#if defined(_WIN32)
        const json command = {"cl.exe", "/nologo", "/std:c++20", "/EHsc", "/utf-8", "/W4", "/I" + utf8(setup.moduleSdk / "include"), "/c", utf8(f)};
#else
        const json command = {"clang++", "-std=c++20", "-Wall", "-Wextra", "-I" + utf8(setup.moduleSdk / "include"), "-c", utf8(f)};
#endif
        all.push_back({{"directory", utf8(setup.project)}, {"file", utf8(f)}, {"arguments", command}});
    }
    fs::create_directories(folder, ec);
    if (!fs::exists(setup.project / "Library" / ".gitignore", ec)) std::ofstream(setup.project / "Library" / ".gitignore") << "# Ayana editor cache (per machine)\n*\n";
    std::ofstream(folder / "compile_commands.json", std::ios::binary) << all.dump(1);
    return folder;
}

// --- C++ without clangd: the engine's functions, read from the headers of a module ---

class HeaderHelper final : public CodeHelper {
public:
    explicit HeaderHelper(const CodeHelpSetup& setup) : m_header(setup.moduleSdk / "include" / "ayana" / "module" / "Api.g.h") {
        read(m_header);
        read(setup.moduleSdk / "include" / "ayana" / "module" / "Module.h");
        // The base class says what each function is in a comment behind it, and names what it gets in one inside.
        for (Member& m : m_in["Behaviour"]) {
            std::erase_if(m.signature, [](char c) { return c == '*' || c == '/'; });
            if (!m.name.starts_with("on")) continue;
            m.insert = "void " + m.signature.substr(m.signature.find(m.name)) + " override {\n\t$0\n}";
        }
    }

    std::string notice() const override { return "Install clangd (it comes with LLVM) to see what's wrong while you write C++. Until then, building says it"; }

    std::optional<CodeAnswer> answer(const CodeQuestion& q, const std::function<bool()>&) override {
        CodeAnswer a;
        if (q.ask == Ask::Check) return a;
        usize start = 0;
        for (int i = 0; i < q.at.line && start != std::string::npos; ++i) start = q.text.find('\n', start) + 1;
        const std::string line = q.text.substr(start, q.text.find('\n', start) - start);
        usize at = std::min(static_cast<usize>(q.at.column), line.size());
        if (q.ask == Ask::Offers) {
            while (at > 0 && isWordByte(line[at - 1])) --at;
            const std::string scope = scopeBefore(q.text, line, at);
            if (scope.empty() && at > 0 && (line[at - 1] == '.' || line[at - 1] == ':' || line[at - 1] == '>')) return a;
            if (scope.empty()) {
                for (const auto& [name, members] : m_in)
                    if (!name.empty() && name != "detail") a.offers.push_back({.name = name, .detail = m_types.contains(name) ? "struct" : "namespace", .kind = CodeToken::Type});
                for (const Member& m : m_in["Behaviour"]) a.offers.push_back(offer(m));
                std::set<std::string> words; // and what's written in the file already
                for (usize i = 0; i < q.text.size();) {
                    if (!isWordByte(q.text[i])) {
                        ++i;
                        continue;
                    }
                    const usize from = i;
                    while (i < q.text.size() && isWordByte(q.text[i])) ++i;
                    if (i - from > 2 && !std::isdigit(static_cast<unsigned char>(q.text[from])) && !m_in.contains(q.text.substr(from, i - from)) && !(from <= start + at && i >= start + at)) words.insert(q.text.substr(from, i - from));
                }
                for (const std::string& w : words) a.offers.push_back({.name = w});
            }
            for (const Member& m : m_in[scope]) a.offers.push_back(offer(m));
            return a;
        }
        if (q.ask == Ask::Call) {
            int depth = 0;
            a.param = 0;
            for (; at > 0; --at) {
                const char c = line[at - 1];
                if (c == ')' || c == '}' || c == ']') ++depth;
                else if (c == '{' || c == '[') --depth;
                else if (c == '(' && depth-- == 0) break;
                else if (c == ',' && depth == 0) ++a.param;
            }
            if (at == 0) return CodeAnswer{};
            --at;
        }
        usize from = at, to = at;
        while (from > 0 && isWordByte(line[from - 1])) --from;
        if (q.ask != Ask::Call)
            while (to < line.size() && isWordByte(line[to])) ++to;
        const std::string name = line.substr(from, to - from);
        std::string scope = scopeBefore(q.text, line, from);
        for (const std::string& in : {scope, std::string("Behaviour")})
            for (const Member& m : m_in[in]) {
                if (m.name != name || name.empty()) continue;
                a.title = m.signature;
                a.doc = m.doc;
                if (q.ask == Ask::Call) a.params = paramsIn(a.title);
                if (q.ask == Ask::Place) {
                    a.place = m.file;
                    a.placeAt = {m.line, 0};
                }
                return a;
            }
        return CodeAnswer{};
    }

private:
    struct Member {
        std::string name, signature, doc, insert;
        fs::path file;
        int line = 0;
    };

    static CodeOffer offer(const Member& m) {
        const bool call = m.signature.find('(') != std::string::npos;
        return {.name = m.name, .insert = m.insert, .detail = m.signature, .doc = m.doc, .kind = call ? CodeToken::Function : CodeToken::Plain, .call = call && m.insert.empty()};
    }

    void read(const fs::path& file) {
        std::ifstream in(file, std::ios::binary);
        std::string line, scope, doc;
        for (int number = 0; std::getline(in, line); ++number) {
            if (line.ends_with('\r')) line.pop_back();
            const auto after = [&](std::string_view with) -> std::string {
                if (!line.starts_with(with)) return {};
                usize n = with.size();
                while (n < line.size() && (isWordByte(line[n]) || line[n] == ':')) ++n;
                return line.ends_with("{") ? line.substr(with.size(), n - with.size()) : std::string();
            };
            const std::string text = trimmed(line);
            if (text.starts_with("///")) {
                doc += (doc.empty() ? "" : " ") + trimmed(text.substr(3));
                continue;
            }
            bool opened = false;
            for (const char* what : {"namespace ", "struct ", "class "})
                if (const std::string name = after(what); !name.empty() && name != "ayana::module") {
                    scope = name;
                    m_in[scope];
                    if (*what != 'n') m_types.insert(name);
                    opened = true;
                }
            if (!opened && (line.starts_with("};") || line.starts_with("} // namespace"))) scope.clear(); // a "}" alone ends a function
            else if (!opened && !scope.empty() && line.starts_with(' ') == m_types.contains(scope)) member(file, number, scope, text, line, doc);
            doc.clear();
        }
    }

    void member(const fs::path& file, int number, const std::string& scope, std::string text, const std::string& line, const std::string& doc) {
        const usize in = line.find_first_not_of(' ');
        if (in > 4 || text.starts_with("friend") || text.starts_with("//") || text.starts_with("return") || text.starts_with("template") || text.starts_with("virtual ~")) return;
        std::string said = doc;
        if (const usize note = text.find("  // "); note != std::string::npos) said = trimmed(text.substr(note + 5));
        for (const char* first : {"inline ", "virtual ", "static "})
            if (text.starts_with(first)) text.erase(0, std::string_view(first).size());
        const usize open = text.find('('), close = text.find(')');
        const usize end = open != std::string::npos ? close == std::string::npos ? close : close + 1 : std::min(text.find(" ="), text.find(';'));
        if (end == std::string::npos) return;
        std::string signature = text.substr(0, end);
        const std::string head = signature.substr(0, open);
        usize from = head.size();
        while (from > 0 && isWordByte(head[from - 1])) --from;
        const std::string name = head.substr(from);
        if (name.empty() || from == 0 || name == "bits") return;
        m_in[scope].push_back({name, signature, said, {}, file, number});
    }

    // What's before "." , "->" or "::" at a place on a line: a namespace, or the type of a name that the file says it has.
    std::string scopeBefore(const std::string& text, const std::string& line, usize at) {
        usize to = at;
        const bool names = to >= 2 && line[to - 1] == ':' && line[to - 2] == ':';
        if (names || (to >= 2 && line[to - 1] == '>' && line[to - 2] == '-')) to -= 2;
        else if (to >= 1 && line[to - 1] == '.') to -= 1;
        else return {};
        usize from = to;
        while (from > 0 && isWordByte(line[from - 1])) --from;
        const std::string name = line.substr(from, to - from);
        if (names) return m_in.contains(name) ? name : std::string();
        if (name.empty()) return {};
        // "Entity other", "Light& light", "std::optional<Light> light"
        for (usize p = text.find(name); p != std::string::npos; p = text.find(name, p + 1)) {
            if (p < 2 || isWordByte(text[p - 1]) || (p + name.size() < text.size() && isWordByte(text[p + name.size()]))) continue;
            usize e = p;
            while (e > 0 && (text[e - 1] == ' ' || text[e - 1] == '&' || text[e - 1] == '*' || text[e - 1] == '>')) --e;
            usize b = e;
            while (b > 0 && isWordByte(text[b - 1])) --b;
            if (const std::string type = text.substr(b, e - b); b < e && e < p && m_types.contains(type)) return type;
        }
        return name == "entity" ? "Entity" : std::string();
    }

    fs::path m_header;
    std::map<std::string, std::vector<Member>> m_in; // by namespace or type
    std::set<std::string> m_types;
};

} // namespace

std::unique_ptr<CodeHelper> makeCSharpHelper(const CodeHelpSetup& setup) {
    return std::make_unique<CSharpHelper>(std::vector<std::string>{setup.dotnet.empty() ? "dotnet" : setup.dotnet, "exec", utf8(setup.managed / "Ayana.CodeHelp.dll"), utf8(setup.project), utf8(setup.managed / "Ayana.Engine.dll")}, setup.project, "C#");
}

std::unique_ptr<CodeHelper> makeCppHelper(const CodeHelpSetup& setup) {
    if (setup.clangd.empty()) return std::make_unique<HeaderHelper>(setup);
    return std::make_unique<ClangdHelper>(std::vector<std::string>{setup.clangd, "--compile-commands-dir=" + utf8(compileCommands(setup)), "--background-index=false", "--clang-tidy=false", "--header-insertion=never", "--log=error", "--pch-storage=memory", "--limit-results=200", "-j=2"},
                                          setup.project, "C++");
}

} // namespace ayana::editor
