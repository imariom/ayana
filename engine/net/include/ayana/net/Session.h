#pragma once

#include "ayana/core/Types.h"

#include <chrono>
#include <deque>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

// Playing together (TODO 7.1, D-398): one computer hosts a game, others join it, and messages go between them. Everyone talks to the host and
// nobody else. Encrypted, over UDP. A game that neither hosts nor joins opens nothing.
//
// All of it runs on the thread that calls poll().

namespace ayana::net {

class Transport;

using PlayerId = u32;
inline constexpr PlayerId kNobody = 0, kHost = 1; // the host's own player; a server without one leaves the number unused
inline constexpr u16 kDefaultPort = 7777;
inline constexpr usize kMostBytes = 256 * 1024; // of one message
inline constexpr u32 kMostPlayers = 64;

// False in a build without multiplayer (AYANA_NETWORK).
bool available();

// A place to join: "192.168.1.20", "192.168.1.20:7777", "[fe80::1]:7777", "play.example.com". False if it can't be one.
struct Address {
    std::string name;
    u16 port = kDefaultPort;
};
bool parseAddress(std::string_view text, Address& out);

// This computer's address on the network it's in ("192.168.1.20"), for others there to join. "" without a network. It asks nobody.
std::string addressHere();

// What everyone in a game has to have the same: joining another game, or another version of it, is refused.
struct Game {
    std::string name, version;
};

struct HostOptions {
    Game game;
    u16 port = kDefaultPort;
    u32 players = 8;           // at most, with the host's own
    std::string password;      // empty: none
    std::string playerName;    // the host's
    bool server = false;       // nobody plays on this computer
    bool local = false;        // only programs on this computer can join
};

struct JoinOptions {
    Game game;
    std::string address;
    std::string password;
    std::string playerName;
};

struct Player {
    PlayerId id = kNobody;
    std::string name;
};

enum class State : u8 { Offline, Joining, Joined, Hosting };

enum class Delivery : u8 {
    Sure,   // arrives, and in order with the others sent so
    Latest, // may be lost, or overtaken by a later one: for what's sent again soon, such as where something is
};

struct Event {
    enum class Kind : u8 {
        Ready,        // hosting, or joined: `player` is this computer's own
        PlayerJoined, // another one
        PlayerLeft,
        Ended, // the game is over for this computer, or it couldn't join: `text` says why, for the player to read
    };
    Kind kind = Kind::Ended;
    PlayerId player = kNobody;
    std::string text;
};

struct Message {
    PlayerId from = kNobody;
    std::vector<u8> bytes;
};

// How a connection is doing. On the host: that of a player.
struct Quality {
    int pingMs = -1; // there and back; -1: not known
    float lost = 0.0f; // of what's sent here, 0 to 1
    float inPerSecond = 0.0f, outPerSecond = 0.0f; // bytes
};

// A bad connection, to try a game with. It's the whole program's: what it sends and, with `received`, what comes in too. So 50 ms make a ping
// of 100, between two sessions in one program or for `received`.
struct Conditions {
    int lagMs = 0;
    float jitterMs = 0.0f;
    float lossPercent = 0.0f;
    bool received = false;
};
void simulate(const Conditions& conditions);

class Session {
public:
    Session();
    ~Session(); // leaves
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Both leave the game before, and are followed by Ready or Ended, from poll(). False, with why in `error`, if it can't even be tried.
    bool host(const HostOptions& options, std::string& error);
    bool join(const JoinOptions& options, std::string& error);
    // The others hear of it at once. No event follows.
    void leave();

    State state() const { return m_state; }
    bool online() const { return m_state == State::Hosting || m_state == State::Joined; }
    bool hosting() const { return m_state == State::Hosting; }
    PlayerId self() const { return m_self; } // kNobody on a server, and while offline
    const std::vector<Player>& players() const { return m_players; } // everyone, this computer's too, by id
    const Player* player(PlayerId id) const;
    std::string nameOf(PlayerId id) const; // of someone who left this game too
    u16 port() const { return m_port; } // the one it hosts on
    Quality quality(PlayerId player) const;

    // Once a frame: what has happened and arrived since is then in nextEvent() and nextMessage().
    void poll();
    bool nextEvent(Event& out);
    bool nextMessage(Message& out);

    // To one player. Someone who joined can only send to the host. False if it can't be sent: too long, or that player isn't there.
    bool send(PlayerId to, std::span<const u8> bytes, Delivery delivery);
    // To every other player (from the host), but `except`.
    void sendAll(std::span<const u8> bytes, Delivery delivery, PlayerId except = kNobody);
    // The host shows a player the door. They read why.
    void kick(PlayerId player, const std::string& why);

private:
    using Clock = std::chrono::steady_clock;
    struct Link { // the host's: someone who connected
        PlayerId player = kNobody; // kNobody until their hello was right
        Clock::time_point since;
    };
    void end(const std::string& why);
    void hear(u32 link, std::span<const u8> bytes);
    void hearHello(u32 link, std::span<const u8> bytes);
    void hearHost(std::span<const u8> bytes);
    void lost(u32 link, const std::string& why);
    bool forget(PlayerId id);
    void transmit(u32 link, u8 kind, std::span<const u8> bytes, Delivery delivery);
    u32 linkOf(PlayerId player) const;

    std::unique_ptr<Transport> m_transport;
    State m_state = State::Offline;
    PlayerId m_self = kNobody;
    PlayerId m_nextId = kHost + 1;
    u16 m_port = 0;
    HostOptions m_hosting;
    JoinOptions m_joining;
    std::vector<Player> m_players;
    std::map<PlayerId, std::string> m_gone; // the names of who left
    std::map<u32, Link> m_links;
    u32 m_hostLink = 0;
    std::deque<Event> m_events;
    std::deque<Message> m_messages;
};

} // namespace ayana::net
