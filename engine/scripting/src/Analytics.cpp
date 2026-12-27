// What players do, for the game's maker, with their consent (D-383). See Analytics.h.

#include "ayana/scripting/Analytics.h"

#include "Json.h"

#include "ayana/core/Log.h"

#include <ayana/http/Http.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <random>

namespace ayana::scripting {

namespace fs = std::filesystem;
using json::Value;

namespace {
#if defined(__APPLE__)
constexpr const char* kSystem = "macOS";
#elif defined(_WIN32)
constexpr const char* kSystem = "Windows";
#else
constexpr const char* kSystem = "Linux";
#endif

std::string randomNumber(int words) {
    std::random_device device;
    std::string out;
    for (int i = 0; i < words; ++i) out += std::format("{:08x}", static_cast<u32>(device()));
    return out;
}

// This run of the game: game.restart() goes on with it.
struct Session {
    std::string id = randomNumber(2);
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    u32 events = 0;
};
Session& session() {
    static Session s;
    return s;
}

Value text(std::string s) {
    Value v;
    v.kind = Value::Kind::String;
    v.text = std::move(s);
    return v;
}
Value number(double n) {
    Value v;
    v.kind = Value::Kind::Number;
    v.number = n;
    return v;
}
Value object(std::vector<json::Field> fields) {
    Value v;
    v.kind = Value::Kind::Object;
    v.fields = std::move(fields);
    return v;
}
Value list(const std::deque<Analytics::Event>& events, usize count) {
    Value v;
    v.kind = Value::Kind::Array;
    for (usize i = 0; i < count; ++i) {
        const Analytics::Event& e = events[i];
        std::vector<json::Field> f{{"session", text(e.session)}, {"number", number(e.number)}, {"version", text(e.version)}, {"time", number(static_cast<double>(e.time))},
                                   {"at", number(e.at)},         {"name", text(e.name)}};
        if (!e.label.empty()) f.emplace_back("label", text(e.label));
        if (e.value != 0.0) f.emplace_back("value", number(e.value));
        v.items.push_back(object(std::move(f)));
    }
    return v;
}
std::string textOf(const Value& v, std::string_view name) {
    const Value* f = v.field(name);
    return f && f->kind == Value::Kind::String ? f->text : std::string();
}
double numberOf(const Value& v, std::string_view name) {
    const Value* f = v.field(name);
    return f && f->kind == Value::Kind::Number ? f->number : 0.0;
}
} // namespace

Analytics::Analytics() = default;
Analytics::~Analytics() {
    m_request.reset(); // cancelled: what was on its way is still in the list
    save();
}

bool Analytics::allowedAddress(std::string_view url) {
    if (url.starts_with("https://")) return url.size() > 8;
    for (const std::string_view here : {"http://localhost", "http://127.0.0.1"}) // to try a server out
        if (url.starts_with(here) && (url.size() == here.size() || url[here.size()] == ':' || url[here.size()] == '/')) return true;
    return false;
}

void Analytics::open(Settings settings) {
    m_settings = std::move(settings);
    if (!m_settings.url.empty() && !allowedAddress(m_settings.url)) {
        log::error("analytics: '{}' isn't an https:// address, so nothing is sent", m_settings.url);
        m_settings.url.clear();
    }
    if (m_settings.folder.empty()) return;
    std::ifstream f(m_settings.folder / "analytics.json", std::ios::binary);
    if (!f) return;
    std::string error;
    const auto root = json::parse(std::string{std::istreambuf_iterator<char>(f), {}}, error);
    if (!root) return log::warn("analytics.json can't be read ({}); the player is asked again", error);
    const std::string answer = textOf(*root, "consent");
    m_consent = answer == "yes" ? Consent::Yes : answer == "no" ? Consent::No : Consent::Unknown;
    if (m_consent != Consent::Yes) return;
    m_player = textOf(*root, "player");
    if (m_player.empty()) m_player = randomNumber(4);
    if (const Value* w = root->field("waiting"))
        for (const Value& v : w->items) {
            Event e{textOf(v, "session"), textOf(v, "version"), textOf(v, "name"), textOf(v, "label"), numberOf(v, "value"), numberOf(v, "at"), static_cast<i64>(numberOf(v, "time")), static_cast<u32>(numberOf(v, "number"))};
            if (!e.name.empty() && m_waiting.size() < kMostWaiting) m_waiting.push_back(std::move(e));
        }
}

void Analytics::setConsent(bool yes) {
    const Consent now = yes ? Consent::Yes : Consent::No;
    if (now == m_consent) return;
    m_consent = now;
    if (yes) {
        m_player = randomNumber(4);
    } else {
        m_request.reset();
        m_sending = 0;
        m_waiting.clear();
        m_player.clear();
    }
    save();
}

bool Analytics::event(std::string_view name, std::string_view label, double value, std::string& error) {
    if (name.empty() || name.size() > 64) error = std::format("'{}' isn't an event's name: 1 to 64 characters", name);
    else if (label.size() > 256) error = "the label is longer than 256 characters";
    else if (!std::isfinite(value)) error = "the value isn't a number";
    if (!error.empty()) return false;
    if (m_consent != Consent::Yes) return true;
    Session& s = session();
    if (!m_settings.send) {
        log::info("analytics (not sent): {}{}{}", name, label.empty() ? "" : std::format(" '{}'", label), value != 0.0 ? std::format(" {}", value) : "");
        return true;
    }
    if (!available()) return true;
    if (m_waiting.size() >= kMostWaiting) { // the oldest goes, unless it's on its way
        if (m_sending > 0) return true;
        m_waiting.pop_front();
    }
    const double at = std::round(std::chrono::duration<double>(std::chrono::steady_clock::now() - s.start).count() * 10.0) / 10.0;
    m_waiting.push_back({s.id, m_settings.version, std::string(name), std::string(label), value, at,
                         std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(), ++s.events});
    return true;
}

std::string Analytics::body(usize count) const {
    return json::write(object({{"format", number(1)}, {"game", text(m_settings.game)}, {"system", text(kSystem)}, {"player", text(m_player)}, {"events", list(m_waiting, count)}}));
}

void Analytics::send() {
    m_sending = std::min(m_waiting.size(), kBatch);
    m_status = 0;
    http::HttpRequest r;
    r.url = m_settings.url;
    r.headers = {{"Content-Type", "application/json"}};
    r.body = body(m_sending);
    r.idleTimeoutSeconds = 30;
    m_request = std::make_unique<http::HttpStream>(std::move(r));
}

void Analytics::update(float dt) {
    if (!m_settings.send || !available() || m_consent != Consent::Yes) return;
    if (m_request) {
        for (const http::HttpEvent& e : m_request->poll()) {
            using Kind = http::HttpEvent::Kind;
            if (e.kind == Kind::Head) m_status = e.status;
            if (e.kind != Kind::Done && e.kind != Kind::Error) continue;
            const bool taken = e.kind == Kind::Done && m_status >= 200 && m_status < 300;
            const bool refused = e.kind == Kind::Done && m_status >= 400 && m_status < 500 && m_status != 408 && m_status != 429;
            if (refused) log::warn("analytics: the server refused {} events (status {})", m_sending, m_status); // it would again
            if (taken || refused) {
                m_waiting.erase(m_waiting.begin(), m_waiting.begin() + static_cast<std::ptrdiff_t>(m_sending));
                m_retry = refused ? kEvery : 0.0f; // the next ones wait too, however many
                m_wait = kEvery;
            } else {
                m_retry = std::clamp(m_retry * 2.0f, 60.0f, kLongestWait);
                m_wait = m_retry;
            }
            m_sending = 0;
            save();
        }
        if (m_sending == 0) m_request.reset();
        return;
    }
    m_wait -= dt;
    if (m_waiting.empty() || (m_wait > 0.0f && (m_waiting.size() < kEnough || m_retry > 0.0f))) return;
    send();
}

void Analytics::save() {
    if (m_settings.folder.empty() || m_consent == Consent::Unknown) return;
    std::vector<json::Field> fields{{"consent", text(m_consent == Consent::Yes ? "yes" : "no")}};
    if (m_consent == Consent::Yes) {
        fields.emplace_back("player", text(m_player));
        if (!m_waiting.empty()) fields.emplace_back("waiting", list(m_waiting, m_waiting.size()));
    }
    std::error_code ec;
    fs::create_directories(m_settings.folder, ec);
    const fs::path file = m_settings.folder / "analytics.json", fresh = m_settings.folder / "analytics.json.tmp";
    {
        std::ofstream f(fresh, std::ios::binary | std::ios::trunc);
        f << json::write(object(std::move(fields)), true) << '\n';
        if (!f.flush()) return log::warn("analytics.json can't be written");
    }
    fs::rename(fresh, file, ec);
    if (ec) log::warn("analytics.json can't be written: {}", ec.message());
}

} // namespace ayana::scripting
