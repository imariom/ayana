#pragma once

// What players do, for the game's maker (TODO 6.9, D-383). Nothing is sent unless the project has an address of its maker's own server and the
// player said yes; only what the game's scripts report is, with a random number for the player that says nothing about who they are. Saying no
// later forgets the number and what wasn't sent yet. The editor and playtests never send.
//
//   <save folder>/analytics.json      the player's answer, their number, and events that wait for a connection
//
// Events go out in batches, as a POST of JSON:
//   {"format": 1, "game": "Coin Hop", "system": "macOS", "player": "9f..", "events": [
//     {"session": "c1..", "number": 4, "version": "1.0", "time": 1798412345, "at": 61.2, "name": "level_done", "label": "3", "value": 42.5}]}
// `time` is in seconds since 1970, `at` since the game started. A batch whose reply got lost comes again: `session` and `number` tell.

#include "ayana/core/Types.h"

#include <deque>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace ayana::http {
class HttpStream;
}

namespace ayana::scripting {

class Analytics {
public:
    enum class Consent : u8 { Unknown, No, Yes };
    struct Settings {
        std::string url; // https://, or http:// on this computer; empty: the game has none
        std::string game, version;
        std::filesystem::path folder; // empty: nothing is kept
        bool send = false;            // off: events are only logged, to see them while developing
    };
    struct Event {
        std::string session, version, name, label;
        double value = 0.0, at = 0.0;
        i64 time = 0;
        u32 number = 0;
    };

    Analytics();
    ~Analytics(); // keeps what wasn't sent for the next time
    Analytics(const Analytics&) = delete;
    Analytics& operator=(const Analytics&) = delete;

    void open(Settings settings);
    bool available() const { return !m_settings.url.empty(); }
    Consent consent() const { return m_consent; }
    void setConsent(bool yes);
    // Kept only with consent. False with `error` when it isn't an event.
    bool event(std::string_view name, std::string_view label, double value, std::string& error);
    void update(float dt); // real seconds: sends when it's time, and reads replies

    const std::deque<Event>& waiting() const { return m_waiting; }
    static bool allowedAddress(std::string_view url);

    static constexpr usize kMostWaiting = 1000, kBatch = 100, kEnough = 50;
    static constexpr float kEvery = 30.0f, kLongestWait = 1800.0f;

private:
    void save();
    void send();
    std::string body(usize count) const;

    Settings m_settings;
    Consent m_consent = Consent::Unknown;
    std::string m_player;
    std::deque<Event> m_waiting;
    std::unique_ptr<http::HttpStream> m_request;
    usize m_sending = 0;  // how many of the first ones are on their way
    int m_status = 0;
    float m_wait = 5.0f;  // until the next batch
    float m_retry = 0.0f; // after a failure: longer each time
};

} // namespace ayana::scripting
