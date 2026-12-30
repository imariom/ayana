#pragma once

#include "ayana/net/Session.h"

#include <functional>

// The connections themselves, by number: what Session is built on, and all that knows of GameNetworkingSockets.

namespace ayana::net {

class Transport {
public:
    virtual ~Transport() = default; // closes everything
    virtual bool listen(u16 port, bool local, u16& actual, std::string& error) = 0;
    // Tries it: `opened` or `closed` follows. The name is looked up on a thread of its own.
    virtual bool connect(const Address& address, std::string& error) = 0;
    virtual void close(u32 link, const std::string& why) = 0; // without `closed`
    virtual bool send(u32 link, std::span<const u8> bytes, Delivery delivery) = 0;
    virtual Quality quality(u32 link) const = 0;
    // Waits until what was sent for sure has arrived, but not longer than this: for a goodbye.
    virtual void settle(int mostMs) = 0;
    virtual void poll() = 0;

    // From poll(). A listener is asked for each newcomer.
    std::function<bool()> accept;
    std::function<void(u32 link)> opened;
    std::function<void(u32 link, const std::string& why)> closed;
    std::function<void(u32 link, std::span<const u8> bytes)> heard;
};

// Null in a build without it.
std::unique_ptr<Transport> makeTransport(std::string& error);

} // namespace ayana::net
