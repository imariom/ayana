#include "CodeHelp.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif

namespace ayana::editor {

using Ask = CodeQuestion::Ask;

namespace {

usize at(int i) { return static_cast<usize>(i); }

// A thread with room: Luau's analysis goes deep into a script, and a thread gets only 512 KB on macOS.
class DeepThread {
public:
    explicit DeepThread(std::function<void()> work) : m_work(std::move(work)) {
        constexpr usize kStack = 16 * 1024 * 1024;
#if defined(_WIN32)
        m_thread = CreateThread(nullptr, kStack, [](void* self) -> DWORD {
            static_cast<DeepThread*>(self)->m_work();
            return 0;
        }, this, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
        m_runs = m_thread != nullptr;
#else
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, kStack);
        m_runs = pthread_create(&m_thread, &attr, [](void* self) -> void* {
            static_cast<DeepThread*>(self)->m_work();
            return nullptr;
        }, this) == 0;
        pthread_attr_destroy(&attr);
#endif
    }
    void join() {
        if (!m_runs) return;
        m_runs = false;
#if defined(_WIN32)
        WaitForSingleObject(m_thread, INFINITE);
        CloseHandle(m_thread);
#else
        pthread_join(m_thread, nullptr);
#endif
    }

private:
    std::function<void()> m_work;
    bool m_runs = false;
#if defined(_WIN32)
    HANDLE m_thread = nullptr;
#else
    pthread_t m_thread{};
#endif
};

} // namespace

// --- The threads ---

class CodeHelp::Worker {
public:
    Worker(CodeLanguage language, CodeHelpSetup setup) : m_language(language), m_setup(std::move(setup)), m_thread([this] { run(); }) {}
    ~Worker() {
        {
            const std::scoped_lock lock(m_mutex);
            m_ending = true;
        }
        m_wake.notify_all();
        m_thread.join();
    }

    void ask(CodeQuestion q) {
        {
            const std::scoped_lock lock(m_mutex);
            auto& place = m_asked[static_cast<usize>(q.ask)];
            place = std::move(q);
        }
        m_wake.notify_all();
    }
    void take(std::vector<CodeAnswer>& to) {
        const std::scoped_lock lock(m_mutex);
        std::ranges::move(m_answers, std::back_inserter(to));
        m_answers.clear();
    }
    std::string notice() const {
        const std::scoped_lock lock(m_mutex);
        return m_notice;
    }
    bool busy() const {
        const std::scoped_lock lock(m_mutex);
        return m_working || std::ranges::any_of(m_asked, [](const auto& q) { return q.has_value(); });
    }

private:
    void run() {
        std::unique_ptr<CodeHelper> helper;
        const std::function<bool()> hurry = [this] {
            const std::scoped_lock lock(m_mutex);
            return m_ending || std::ranges::any_of(m_asked, [](const auto& q) { return q.has_value(); });
        };
        for (;;) {
            CodeQuestion q;
            {
                std::unique_lock lock(m_mutex);
                m_working = false;
                m_wake.wait(lock, [this] { return m_ending || std::ranges::any_of(m_asked, [](const auto& a) { return a.has_value(); }); });
                if (m_ending) return;
                auto& next = *std::ranges::find_if(m_asked, [](const auto& a) { return a.has_value(); }); // what one waits for comes first
                q = std::move(*next);
                next.reset();
                m_working = true;
            }
            std::optional<CodeAnswer> a;
            std::string notice;
            try {
                if (!helper) helper = m_language == CodeLanguage::Lua ? makeLuaHelper(m_setup) : m_language == CodeLanguage::CSharp ? makeCSharpHelper(m_setup) : makeCppHelper(m_setup);
                a = helper->answer(q, hurry);
                notice = helper->notice();
            } catch (const std::exception& e) { // never the editor's end
                notice = std::string("The help stopped: ") + e.what();
                helper.reset();
                a = CodeAnswer{};
            }
            const std::scoped_lock lock(m_mutex);
            m_notice = std::move(notice);
            auto& place = m_asked[static_cast<usize>(q.ask)];
            if (!a) {
                if (!place) place = std::move(q);
                continue;
            }
            a->ask = q.ask;
            a->file = q.file;
            a->at = q.at;
            a->state = q.state;
            m_answers.push_back(std::move(*a));
        }
    }

    CodeLanguage m_language;
    CodeHelpSetup m_setup;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::array<std::optional<CodeQuestion>, 5> m_asked; // by kind, the most urgent first
    std::vector<CodeAnswer> m_answers;
    std::string m_notice;
    bool m_ending = false, m_working = false;
    DeepThread m_thread; // last: it runs on what's above
};

CodeHelp::CodeHelp() = default;
CodeHelp::~CodeHelp() = default;

bool CodeHelp::knows(CodeLanguage l) { return l == CodeLanguage::Lua || l == CodeLanguage::CSharp || l == CodeLanguage::Cpp; }

void CodeHelp::setup(CodeHelpSetup setup) {
    if (setup == m_setup) return;
    for (auto& w : m_workers) w.reset();
    m_setup = std::move(setup);
}

CodeHelp::Worker* CodeHelp::worker(CodeLanguage l, bool make) {
    if (!knows(l)) return nullptr;
    auto& w = m_workers[l == CodeLanguage::Lua ? 0 : l == CodeLanguage::CSharp ? 1 : 2];
    if (!w && make) w = std::make_unique<Worker>(l, m_setup);
    return w.get();
}

void CodeHelp::ask(CodeQuestion q) {
    if (Worker* w = worker(q.language, true)) w->ask(std::move(q));
}

std::vector<CodeAnswer> CodeHelp::take() {
    std::vector<CodeAnswer> all;
    for (const auto& w : m_workers)
        if (w) w->take(all);
    return all;
}

std::string CodeHelp::notice(CodeLanguage l) const {
    Worker* w = const_cast<CodeHelp*>(this)->worker(l, false);
    return w ? w->notice() : std::string();
}

bool CodeHelp::busy() const {
    return std::ranges::any_of(m_workers, [](const auto& w) { return w && w->busy(); });
}

// --- Shared ---

std::vector<std::pair<int, int>> paramsIn(std::string_view s) {
    std::vector<std::pair<int, int>> all;
    const usize open = s.find('(');
    if (open == std::string_view::npos) return all;
    int depth = 0;
    usize from = open + 1;
    const auto add = [&](usize to) {
        while (from < to && s[from] == ' ') ++from;
        if (to > from) all.emplace_back(static_cast<int>(from), static_cast<int>(to));
    };
    for (usize i = open; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '(' || c == '[' || c == '{' || c == '<') ++depth;
        else if (c == '>' && i > 0 && s[i - 1] == '-') continue; // "->"
        else if (c == ')' || c == ']' || c == '}' || c == '>') {
            if (--depth == 0) {
                add(i);
                break;
            }
        } else if (c == ',' && depth == 1) {
            add(i);
            from = i + 1;
        }
    }
    return all;
}

std::optional<CodeTextPlace> textPlaceAt(const std::vector<std::string>& lines, CodeColors& colors, CodePos p) {
    if (at(p.line) >= lines.size()) return std::nullopt;
    const std::string& line = lines[at(p.line)];
    CodeTextPlace place;
    int open = -1; // the quote's place
    for (const CodeSpan& s : colors.of(lines, p.line)) {
        if (s.token != CodeToken::String || s.from >= p.column || s.to < p.column) continue;
        int q = s.from;
        while (q < s.to && line[at(q)] != '"' && line[at(q)] != '\'') ++q; // C#: $"..." and @"..."
        if (q >= s.to || q >= p.column) return std::nullopt;
        const bool closed = s.to > q + 1 && line[at(s.to - 1)] == line[at(q)];
        if (closed && p.column == s.to) return std::nullopt; // behind it
        open = q;
        place.inside = {{p.line, q + 1}, {p.line, closed ? s.to - 1 : p.column}};
        for (int k = q + 1; k < p.column; ++k) // a "/" in a path belongs to it; what no name has ends the part that's open
            if (line[at(k)] == '\\') return std::nullopt;
        place.function.clear();
        break;
    }
    if (open < 0) return std::nullopt;
    // Back to the "(" of the call.
    int depth = 0, i = open - 1;
    for (; i >= 0; --i) {
        const char c = line[at(i)];
        if (c == '"' || c == '\'') { // a text before this one
            const char quote = c;
            for (--i; i >= 0 && line[at(i)] != quote; --i) {}
            continue;
        }
        if (c == ')' || c == ']' || c == '}') ++depth;
        else if (c == '(' || c == '[' || c == '{') {
            if (depth == 0) break;
            --depth;
        } else if (c == ',' && depth == 0) ++place.param;
    }
    if (i < 0 || line[at(i)] != '(') return std::nullopt;
    int end = i;
    while (end > 0 && line[at(end - 1)] == ' ') --end;
    int from = end;
    while (from > 0 && (isWordByte(line[at(from - 1)]) || line[at(from - 1)] == '.' || line[at(from - 1)] == ':')) --from;
    place.function = line.substr(at(from), at(end - from));
    return place.function.empty() ? std::nullopt : std::optional(place);
}

const std::vector<std::string>* namesFor(const CodeNames& n, const CodeTextPlace& place) {
    // "Scene.FindTag", "scene.find_tag" and "scene::findTag" are one: "scene" and "findtag".
    std::string group, name;
    for (const char c : place.function) {
        if (c == '.' || c == ':') {
            if (!name.empty()) group = std::exchange(name, {});
        } else if (c != '_') {
            name += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    const auto is = [&](std::initializer_list<std::string_view> all) { return std::ranges::find(all, name) != all.end(); };
    const int p = place.param;
    if (group == "ui" && p == 0 && is({"find", "show", "hide", "play", "stop", "reverse", "settext", "text", "setvalue", "value", "setframe"})) return &n.objects;
    if (group == "scene" && p == 0 && is({"load", "loadadditive", "unload", "isloaded"})) return &n.scenes;
    if (p == 0 && is({"instantiate"})) return &n.prefabs;
    if ((group == "scene" && p == 0 && name == "find") || (p == 0 && name == "findchild")) return &n.objects;
    if (p == 0 && is({"findtag", "findall", "settag"})) return &n.tags;
    if (p == 0 && (is({"add", "remove", "has", "findwith"})) && group != "save" && group != "texture" && group != "text") return &n.components;
    if ((group == "audio" || group == "music") && ((name == "play" && p == 0) || (name == "playin" && p == 1))) return &n.sounds;
    if (p == 0 && name == "setmaterial") return &n.materials;
    if (group == "assets" && p == 0) return &n.assets;
    if (group == "input" && p == 0 && (name.starts_with("action") || is({"hasaction", "binding", "bindingcount", "rebind"}))) return &n.actions;
    if (group == "physics" && p == 0 && name == "layer") return &n.layers;
    return nullptr;
}

int offerScore(std::string_view name, std::string_view typed) {
    if (typed.empty()) return 1;
    const auto low = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    if (name.starts_with(typed)) return 1000 - static_cast<int>(std::min<usize>(name.size(), 200));
    usize i = 0;
    while (i < typed.size() && i < name.size() && low(name[i]) == low(typed[i])) ++i;
    if (i == typed.size()) return 800 - static_cast<int>(std::min<usize>(name.size(), 200));
    // The letters in order; better where words begin, and when they're together.
    int score = 300;
    usize n = 0;
    bool together = false;
    for (usize k = 0; k < name.size() && n < typed.size(); ++k) {
        const bool begins = k == 0 || name[k - 1] == '_' || name[k - 1] == ' ' || name[k - 1] == '/' || (std::isupper(static_cast<unsigned char>(name[k])) && !std::isupper(static_cast<unsigned char>(name[k - 1])));
        if (low(name[k]) == low(typed[n])) {
            if (n == 0 && !begins && typed.size() < 3) continue; // two letters anywhere inside a name find too much
            score += begins ? 20 : together ? 10 : 0;
            ++n;
            together = true;
        } else {
            score -= together ? 4 : 1;
            together = false;
        }
    }
    return n == typed.size() ? std::max(score, 2) : 0;
}

} // namespace ayana::editor
