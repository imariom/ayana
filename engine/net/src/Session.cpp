#include "ayana/net/Session.h"

#include "Transport.h"
#include "ayana/core/Log.h"
#include "ayana/net/Bytes.h"

#include <algorithm>
#include <charconv>

namespace ayana::net {

namespace {

// The first byte of every message. What's under Game is between Sessions.
enum Kind : u8 { kHello = 1, kWelcome, kCame, kWent, kBye, kGame = 16 };

constexpr u32 kMagic = 0x414e5941; // "AYNA"
constexpr u32 kProtocol = 1;       // goes up when the messages change
constexpr usize kLongestName = 32, kLongestText = 128, kLongestHello = 1024;
constexpr auto kHelloWithin = std::chrono::seconds(5);
constexpr usize kMostWaiting = 16; // connected, but not greeted yet: strangers can't fill the host

// A name for others to read: no control characters, not too long, and cut between two characters.
std::string tidyName(std::string_view name, PlayerId id) {
    std::string out;
    for (const char c : name)
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) out += c;
    if (out.size() > kLongestName) {
        usize n = kLongestName;
        while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xc0) == 0x80) --n;
        out.resize(n);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    out.erase(0, std::min(out.find_first_not_of(' '), out.size()));
    return out.empty() ? "Player " + std::to_string(id) : out;
}

} // namespace

bool parseAddress(std::string_view text, Address& out) {
    while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
    out = {};
    std::string_view port;
    if (!text.empty() && text.front() == '[') { // [IPv6]:port
        const usize end = text.find(']');
        if (end == std::string_view::npos) return false;
        out.name = text.substr(1, end - 1);
        const std::string_view rest = text.substr(end + 1);
        if (!rest.empty() && rest.front() != ':') return false;
        if (!rest.empty()) port = rest.substr(1);
        if (!rest.empty() && port.empty()) return false;
    } else if (const usize colon = text.find(':'); colon != std::string_view::npos && text.find(':', colon + 1) == std::string_view::npos) {
        out.name = text.substr(0, colon);
        port = text.substr(colon + 1);
        if (port.empty()) return false;
    } else {
        out.name = text; // a name, an IPv4 address, or an IPv6 one without a port
    }
    if (!port.empty()) {
        u32 value = 0;
        const auto [end, wrong] = std::from_chars(port.data(), port.data() + port.size(), value);
        if (wrong != std::errc{} || end != port.data() + port.size() || value == 0 || value > 65535) return false;
        out.port = static_cast<u16>(value);
    }
    return !out.name.empty() && out.name.size() <= 253 &&
           std::ranges::none_of(out.name, [](char c) { return static_cast<unsigned char>(c) <= ' ' || c == '/'; });
}

Session::Session() = default;
Session::~Session() { leave(); }

const Player* Session::player(PlayerId id) const {
    const auto at = std::ranges::find(m_players, id, &Player::id);
    return at == m_players.end() ? nullptr : &*at;
}

bool Session::host(const HostOptions& options, std::string& error) {
    leave();
    m_transport = makeTransport(error);
    if (!m_transport) return false;
    m_hosting = options;
    m_hosting.players = std::clamp(options.players, 1u, kMostPlayers);
    m_transport->accept = [this] {
        return static_cast<usize>(std::ranges::count(m_links, kNobody, [](const auto& l) { return l.second.player; })) < kMostWaiting;
    };
    m_transport->opened = [this](u32 link) { m_links[link] = {kNobody, Clock::now()}; };
    m_transport->closed = [this](u32 link, const std::string& why) { lost(link, why); };
    m_transport->heard = [this](u32 link, std::span<const u8> bytes) { hear(link, bytes); };
    if (!m_transport->listen(options.port, options.local, m_port, error)) {
        m_transport.reset();
        return false;
    }
    m_state = State::Hosting;
    m_nextId = kHost + 1;
    if (!options.server) {
        m_self = kHost;
        m_players.push_back({kHost, tidyName(options.playerName, kHost)});
    }
    m_events.push_back({Event::Kind::Ready, m_self, {}});
    return true;
}

bool Session::join(const JoinOptions& options, std::string& error) {
    leave();
    Address address;
    if (!parseAddress(options.address, address)) {
        error = "\"" + options.address + "\" isn't an address";
        return false;
    }
    m_transport = makeTransport(error);
    if (!m_transport) return false;
    m_joining = options;
    m_transport->opened = [this](u32 link) {
        m_hostLink = link;
        Writer hello;
        hello.number(kMagic);
        hello.number(kProtocol);
        hello.text(std::string_view(m_joining.game.name).substr(0, kLongestText));
        hello.text(std::string_view(m_joining.game.version).substr(0, kLongestText));
        hello.text(std::string_view(m_joining.password).substr(0, kLongestText));
        hello.text(tidyName(m_joining.playerName, 0) == "Player 0" ? std::string() : tidyName(m_joining.playerName, 0));
        transmit(link, kHello, hello.data(), Delivery::Sure);
    };
    m_transport->closed = [this](u32, const std::string& why) { end(why); };
    m_transport->heard = [this](u32, std::span<const u8> bytes) { hearHost(bytes); };
    if (!m_transport->connect(address, error)) {
        m_transport.reset();
        return false;
    }
    m_state = State::Joining;
    return true;
}

void Session::leave() {
    if (m_transport) {
        // Said and confirmed before the port closes: with it goes everything that's still on its way.
        for (const auto& [link, who] : m_links)
            if (who.player != kNobody) transmit(link, kBye, {}, Delivery::Sure);
        if (m_state == State::Joined) transmit(m_hostLink, kBye, {}, Delivery::Sure);
        if (online()) m_transport->settle(250);
    }
    m_transport.reset();
    m_state = State::Offline;
    m_self = kNobody;
    m_port = 0;
    m_hostLink = 0;
    m_players.clear();
    m_gone.clear();
    m_links.clear();
    m_events.clear();
    m_messages.clear();
}

// Only from within a call of the transport's poll(): it goes once that is done.
void Session::end(const std::string& why) {
    if (m_state == State::Offline) return;
    const PlayerId self = m_self;
    m_state = State::Offline;
    m_self = kNobody;
    m_hostLink = 0;
    m_players.clear();
    m_gone.clear();
    m_messages.clear();
    m_events.push_back({Event::Kind::Ended, self, why.empty() ? "The connection was lost" : why});
}

void Session::poll() {
    if (!m_transport) return;
    m_transport->poll();
    if (m_state == State::Offline) {
        m_transport.reset();
        return;
    }
    if (m_state != State::Hosting) return;
    std::vector<u32> silent; // connected without saying who they are
    for (const auto& [link, who] : m_links)
        if (who.player == kNobody && Clock::now() - who.since > kHelloWithin) silent.push_back(link);
    for (const u32 link : silent) {
        m_transport->close(link, "No greeting came");
        m_links.erase(link);
    }
}

bool Session::nextEvent(Event& out) {
    if (m_events.empty()) return false;
    out = std::move(m_events.front());
    m_events.pop_front();
    return true;
}

bool Session::nextMessage(Message& out) {
    if (m_messages.empty()) return false;
    out = std::move(m_messages.front());
    m_messages.pop_front();
    return true;
}

void Session::transmit(u32 link, u8 kind, std::span<const u8> bytes, Delivery delivery) {
    std::vector<u8> all;
    all.reserve(bytes.size() + 1);
    all.push_back(kind);
    all.insert(all.end(), bytes.begin(), bytes.end());
    m_transport->send(link, all, delivery);
}

u32 Session::linkOf(PlayerId player) const {
    if (player == kNobody) return 0;
    if (m_state == State::Joined) return player == kHost ? m_hostLink : 0;
    for (const auto& [link, who] : m_links)
        if (who.player == player) return link;
    return 0;
}

bool Session::send(PlayerId to, std::span<const u8> bytes, Delivery delivery) {
    const u32 link = online() ? linkOf(to) : 0;
    if (!link || bytes.size() >= kMostBytes) return false;
    std::vector<u8> all;
    all.reserve(bytes.size() + 1);
    all.push_back(kGame);
    all.insert(all.end(), bytes.begin(), bytes.end());
    return m_transport->send(link, all, delivery);
}

void Session::sendAll(std::span<const u8> bytes, Delivery delivery, PlayerId except) {
    if (m_state != State::Hosting || bytes.size() >= kMostBytes) return;
    for (const auto& [link, who] : m_links)
        if (who.player != kNobody && who.player != except) transmit(link, kGame, bytes, delivery);
}

void Session::kick(PlayerId player, const std::string& why) {
    const u32 link = m_state == State::Hosting ? linkOf(player) : 0;
    if (!link) return;
    const std::string reason = why.empty() ? "The host removed you from the game" : why;
    m_transport->close(link, reason);
    lost(link, reason);
}

Quality Session::quality(PlayerId player) const {
    const u32 link = online() ? linkOf(player) : 0;
    return link ? m_transport->quality(link) : Quality{};
}

// Numbers aren't given twice in a game, so a name can stay.
bool Session::forget(PlayerId id) {
    const auto at = std::ranges::find(m_players, id, &Player::id);
    if (at == m_players.end()) return false;
    m_gone[id] = std::move(at->name);
    m_players.erase(at);
    return true;
}

std::string Session::nameOf(PlayerId id) const {
    if (const Player* p = player(id)) return p->name;
    const auto at = m_gone.find(id);
    return at == m_gone.end() ? std::string() : at->second;
}

// The host's side.
void Session::lost(u32 link, const std::string& why) {
    const auto at = m_links.find(link);
    if (at == m_links.end()) return;
    const PlayerId id = at->second.player;
    m_links.erase(at);
    if (id == kNobody) return;
    forget(id);
    m_events.push_back({Event::Kind::PlayerLeft, id, why});
    Writer went;
    went.number(id);
    for (const auto& [other, who] : m_links)
        if (who.player != kNobody) transmit(other, kWent, went.data(), Delivery::Sure);
}

void Session::hear(u32 link, std::span<const u8> bytes) {
    const auto at = m_links.find(link);
    if (at == m_links.end() || bytes.empty()) return;
    if (at->second.player == kNobody) {
        hearHello(link, bytes);
    } else if (bytes[0] == kGame) {
        m_messages.push_back({at->second.player, {bytes.begin() + 1, bytes.end()}});
    } else if (bytes[0] == kBye) {
        m_transport->close(link, "Left");
        lost(link, "Left");
    } else { // nobody of ours sends that
        const PlayerId id = at->second.player;
        log::warn("Player {} sent something that isn't of this game", id);
        kick(id, "Something wrong was received");
    }
}

void Session::hearHello(u32 link, std::span<const u8> bytes) {
    const auto refuse = [&](const std::string& why) {
        m_transport->close(link, why);
        m_links.erase(link);
    };
    Reader r(bytes.subspan(1));
    const u32 magic = r.number<u32>(), protocol = r.number<u32>();
    if (bytes[0] != kHello || bytes.size() > kLongestHello || !r.ok() || magic != kMagic) return refuse("Not a game of Ayana");
    if (protocol != kProtocol) return refuse("The host has another version of the game");
    const std::string game = r.text(kLongestText), version = r.text(kLongestText), password = r.text(kLongestText);
    const std::string name = r.text(kLongestText);
    if (!r.done()) return refuse("Not a game of Ayana");
    if (game != m_hosting.game.name.substr(0, kLongestText)) return refuse("The host plays another game");
    if (version != m_hosting.game.version.substr(0, kLongestText)) return refuse("The host has another version of the game, or other mods");
    if (password != m_hosting.password.substr(0, kLongestText)) return refuse(password.empty() ? "The game needs a password" : "The password is wrong");
    if (m_players.size() >= m_hosting.players) return refuse("The game is full");

    const Player player{m_nextId++, tidyName(name, m_nextId - 1)};
    m_links[link].player = player.id;
    m_players.push_back(player); // ids only go up: it stays in order
    Writer welcome;
    welcome.number(player.id);
    welcome.count(m_players.size());
    for (const Player& p : m_players) {
        welcome.number(p.id);
        welcome.text(p.name);
    }
    transmit(link, kWelcome, welcome.data(), Delivery::Sure);
    Writer came;
    came.number(player.id);
    came.text(player.name);
    for (const auto& [other, who] : m_links)
        if (other != link && who.player != kNobody) transmit(other, kCame, came.data(), Delivery::Sure);
    m_events.push_back({Event::Kind::PlayerJoined, player.id, {}});
}

// The side of someone who joins.
void Session::hearHost(std::span<const u8> bytes) {
    if (bytes.empty() || m_state == State::Offline) return;
    Reader r(bytes.subspan(1));
    bool right = true;
    if (m_state == State::Joining) {
        right = bytes[0] == kWelcome;
        const PlayerId self = r.number<PlayerId>();
        const u64 n = r.count();
        std::vector<Player> players;
        for (u64 i = 0; right && r.ok() && i < n && i < kMostPlayers; ++i) {
            const PlayerId id = r.number<PlayerId>();
            players.push_back({id, tidyName(r.text(kLongestText), id)});
        }
        right = right && r.done() && std::ranges::find(players, self, &Player::id) != players.end();
        if (right) {
            m_self = self;
            m_players = std::move(players);
            m_state = State::Joined;
            m_events.push_back({Event::Kind::Ready, self, {}});
        }
    } else if (bytes[0] == kGame) {
        m_messages.push_back({kHost, {bytes.begin() + 1, bytes.end()}});
    } else if (bytes[0] == kBye) {
        m_transport->close(m_hostLink, "Left");
        return end("The host ended the game");
    } else if (bytes[0] == kCame) {
        const PlayerId id = r.number<PlayerId>();
        const std::string name = r.text(kLongestText);
        right = r.done() && !player(id) && m_players.size() < kMostPlayers;
        if (right) {
            m_players.push_back({id, tidyName(name, id)});
            m_events.push_back({Event::Kind::PlayerJoined, id, {}});
        }
    } else if (bytes[0] == kWent) {
        const PlayerId id = r.number<PlayerId>();
        right = r.done() && id != m_self;
        if (right && forget(id))
            m_events.push_back({Event::Kind::PlayerLeft, id, {}});
    } else {
        right = false;
    }
    if (!right) {
        m_transport->close(m_hostLink, "Something wrong was received");
        end("Something wrong was received from the host");
    }
}

} // namespace ayana::net
