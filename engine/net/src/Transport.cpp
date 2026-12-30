#include "Transport.h"

#include "ayana/core/Log.h"

#include <steam/isteamnetworkingutils.h>
#include <steam/steamnetworkingsockets.h>

#include <utility>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

#include <algorithm>
#include <chrono>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <thread>
#include <utility>
#include <vector>

// GameNetworkingSockets (D-398): connections over UDP, encrypted, with messages that arrive and ones that may not. It has a thread of its own,
// from the first Transport to the last; what's here runs in poll().

namespace ayana::net {

namespace {

ISteamNetworkingSockets* sockets() { return SteamNetworkingSockets(); }

template <class T>
void setGlobal(ESteamNetworkingConfigValue what, ESteamNetworkingConfigDataType type, T value) {
    SteamNetworkingUtils()->SetConfigValue(what, k_ESteamNetworkingConfig_Global, 0, type, &value);
}

Conditions g_conditions; // simulate(), kept for when the library starts

void applyConditions() {
    setGlobal<int32>(k_ESteamNetworkingConfig_FakePacketLag_Send, k_ESteamNetworkingConfig_Int32, std::clamp(g_conditions.lagMs, 0, 2000));
    setGlobal<float>(k_ESteamNetworkingConfig_FakePacketLoss_Send, k_ESteamNetworkingConfig_Float, std::clamp(g_conditions.lossPercent, 0.0f, 100.0f));
    const float jitter = std::clamp(g_conditions.jitterMs, 0.0f, 500.0f);
    setGlobal<float>(k_ESteamNetworkingConfig_FakePacketJitter_Send_Avg, k_ESteamNetworkingConfig_Float, jitter);
    setGlobal<float>(k_ESteamNetworkingConfig_FakePacketJitter_Send_Max, k_ESteamNetworkingConfig_Float, jitter * 4.0f);
    setGlobal<float>(k_ESteamNetworkingConfig_FakePacketJitter_Send_Pct, k_ESteamNetworkingConfig_Float, jitter > 0.0f ? 100.0f : 0.0f);
    const bool in = g_conditions.received;
    setGlobal<int32>(k_ESteamNetworkingConfig_FakePacketLag_Recv, k_ESteamNetworkingConfig_Int32, in ? std::clamp(g_conditions.lagMs, 0, 2000) : 0);
    setGlobal<float>(k_ESteamNetworkingConfig_FakePacketLoss_Recv, k_ESteamNetworkingConfig_Float, in ? std::clamp(g_conditions.lossPercent, 0.0f, 100.0f) : 0.0f);
}

int g_users = 0;

bool startLibrary(std::string& error) {
    if (g_users++ > 0) return true;
    SteamNetworkingErrMsg message;
    if (!GameNetworkingSockets_Init(nullptr, message)) {
        --g_users;
        error = std::string("Multiplayer can't start: ") + message;
        return false;
    }
    applyConditions();
    return true;
}

void stopLibrary() {
    if (--g_users == 0) GameNetworkingSockets_Kill();
}

SteamNetworkingConfigValue_t option(ESteamNetworkingConfigValue what, int32 value) {
    SteamNetworkingConfigValue_t v;
    v.SetInt32(what, value);
    return v;
}

// A name's first address. It can take seconds, so it has a thread that may outlive who asked.
struct Lookup {
    std::mutex mutex;
    bool finished = false, found = false;
    SteamNetworkingIPAddr address{};
};

std::shared_ptr<Lookup> lookUp(const Address& where) {
    auto lookup = std::make_shared<Lookup>();
    std::thread([lookup, where] {
        addrinfo wanted{};
        wanted.ai_family = AF_UNSPEC;
        wanted.ai_socktype = SOCK_DGRAM;
        addrinfo* list = nullptr;
        SteamNetworkingIPAddr address;
        address.Clear();
        bool found = false;
        if (getaddrinfo(where.name.c_str(), nullptr, &wanted, &list) == 0) {
            // IPv4 first: few home networks can be reached over IPv6 from outside.
            for (const int family : {AF_INET, AF_INET6})
                for (const addrinfo* a = list; a && !found; a = a->ai_next) {
                    if (a->ai_family != family) continue;
                    if (family == AF_INET) address.SetIPv4(ntohl(reinterpret_cast<const sockaddr_in*>(a->ai_addr)->sin_addr.s_addr), where.port);
                    else address.SetIPv6(reinterpret_cast<const uint8*>(&reinterpret_cast<const sockaddr_in6*>(a->ai_addr)->sin6_addr), where.port);
                    found = true;
                }
            freeaddrinfo(list);
        }
        const std::scoped_lock lock(lookup->mutex);
        lookup->address = address;
        lookup->found = found;
        lookup->finished = true;
    }).detach();
    return lookup;
}

// Windows: when [::] is taken, the library takes 0.0.0.0, which Windows lets it have beside the other: a second game would host with nobody
// able to reach it. Elsewhere that fails, as it should.
#if defined(_WIN32)
bool taken(u16 port) {
    const SOCKET s = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false; // no IPv6 here: then there's no other to take
    const DWORD off = 0;
    setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&off), sizeof(off));
    sockaddr_in6 any{};
    any.sin6_family = AF_INET6;
    any.sin6_port = htons(port);
    const bool used = bind(s, reinterpret_cast<const sockaddr*>(&any), sizeof(any)) != 0 && WSAGetLastError() == WSAEADDRINUSE;
    closesocket(s);
    return used;
}
#else
bool taken(u16) { return false; }
#endif

class GnsTransport final : public Transport {
public:
    GnsTransport() : m_id(++s_lastId) { s_all[m_id] = this; }

    ~GnsTransport() override {
        for (const HSteamNetConnection c : m_open) sockets()->CloseConnection(c, k_ESteamNetConnectionEnd_App_Generic, "", false);
        if (m_group != k_HSteamNetPollGroup_Invalid) sockets()->DestroyPollGroup(m_group);
        if (m_listener != k_HSteamListenSocket_Invalid) sockets()->CloseListenSocket(m_listener);
        s_all.erase(m_id);
        stopLibrary();
    }

    bool listen(u16 port, bool local, u16& actual, std::string& error) override {
        SteamNetworkingIPAddr any;
        any.Clear();
        if (local) any.SetIPv4(0x7f000001, port);
        else any.m_port = port;
        auto options = common();
        // Port 0 is "any free one", which the library doesn't have: it's looked for among the ones no program is known by.
        std::random_device random;
        for (int tries = port ? 1 : 32; tries > 0 && m_listener == k_HSteamListenSocket_Invalid; --tries) {
            if (port == 0) any.m_port = static_cast<uint16>(49152 + random() % 16384);
            if (!local && taken(any.m_port)) continue;
            m_listener = sockets()->CreateListenSocketIP(any, static_cast<int>(options.size()), options.data());
        }
        m_group = sockets()->CreatePollGroup();
        if (m_listener == k_HSteamListenSocket_Invalid) {
            error = "Port " + std::to_string(port) + " can't be used: another game may be hosting on it";
            return false;
        }
        actual = any.m_port;
        return true;
    }

    bool connect(const Address& address, std::string& error) override {
        m_group = sockets()->CreatePollGroup();
        SteamNetworkingIPAddr at;
        at.Clear();
        if (at.ParseString(address.name.c_str())) {
            at.m_port = address.port;
            return dial(at, error);
        }
        m_lookup = lookUp(address);
        m_lookingFor = address.name;
        return true;
    }

    void close(u32 link, const std::string& why) override {
        if (m_open.erase(link) == 0) return;
        // What was sent before still goes out.
        sockets()->CloseConnection(link, k_ESteamNetConnectionEnd_App_Generic, shortened(why).c_str(), true);
    }

    bool send(u32 link, std::span<const u8> bytes, Delivery delivery) override {
        if (!m_open.contains(link) || bytes.size() > kMostBytes) return false;
        const int flags = delivery == Delivery::Sure ? k_nSteamNetworkingSend_Reliable : k_nSteamNetworkingSend_UnreliableNoNagle;
        const EResult result = sockets()->SendMessageToConnection(link, bytes.data(), static_cast<uint32>(bytes.size()), flags, nullptr);
        if (result == k_EResultOK || (delivery == Delivery::Latest && result == k_EResultIgnored)) return true;
        // A sure message that can't be kept would leave a hole nobody knows of: too far behind to go on.
        if (delivery == Delivery::Sure && result == k_EResultLimitExceeded) m_ended.emplace_back(link, "The connection is too slow");
        return false;
    }

    Quality quality(u32 link) const override {
        SteamNetConnectionRealTimeStatus_t s;
        if (!m_open.contains(link) || sockets()->GetConnectionRealTimeStatus(link, &s, 0, nullptr) != k_EResultOK) return {};
        return {s.m_nPing, s.m_flConnectionQualityLocal < 0.0f ? 0.0f : 1.0f - s.m_flConnectionQualityLocal, s.m_flInBytesPerSec, s.m_flOutBytesPerSec};
    }

    void settle(int mostMs) override {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(mostMs);
        const auto waiting = [this] {
            return std::ranges::any_of(m_open, [](HSteamNetConnection c) {
                SteamNetConnectionRealTimeStatus_t s;
                return sockets()->FlushMessagesOnConnection(c) == k_EResultOK && sockets()->GetConnectionRealTimeStatus(c, &s, 0, nullptr) == k_EResultOK &&
                       s.m_cbPendingReliable + s.m_cbSentUnackedReliable > 0;
            });
        };
        while (waiting() && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    void poll() override {
        if (m_lookup) finishLookup();
        sockets()->RunCallbacks(); // this one's changes, and every other's: each has a list
        std::vector<Change> changes;
        changes.swap(m_changes);
        for (const Change& c : changes) change(c);
        // What had arrived before a connection ended is read first: a message that came with the goodbye isn't lost.
        SteamNetworkingMessage_t* batch[64];
        if (m_group != k_HSteamNetPollGroup_Invalid)
            for (int rounds = 0; rounds < 64; ++rounds) { // a flood waits for the next frame
                const int n = sockets()->ReceiveMessagesOnPollGroup(m_group, batch, 64);
                for (int i = 0; i < n; ++i) {
                    if (m_open.contains(batch[i]->m_conn))
                        heard(batch[i]->m_conn, {static_cast<const u8*>(batch[i]->m_pData), static_cast<usize>(batch[i]->m_cbSize)});
                    batch[i]->Release();
                }
                if (n < 64) break;
            }
        std::vector<std::pair<u32, std::string>> ended;
        ended.swap(m_ended);
        for (const auto& [link, why] : ended) {
            if (m_open.erase(link) == 0) continue; // closed here meanwhile
            sockets()->CloseConnection(link, k_ESteamNetConnectionEnd_App_Generic, shortened(why).c_str(), true);
            closed(link, why);
        }
        if (!m_failed.empty()) closed(0, std::exchange(m_failed, {}));
    }

private:
    struct Change {
        HSteamNetConnection connection;
        ESteamNetworkingConnectionState state;
        int reason;
        std::string text;
        bool incoming;
    };

    static std::string shortened(const std::string& s) { return s.substr(0, k_cchSteamNetworkingMaxConnectionCloseReason - 1); }

    std::vector<SteamNetworkingConfigValue_t> common() const {
        std::vector<SteamNetworkingConfigValue_t> v{
            option(k_ESteamNetworkingConfig_RecvMaxMessageSize, static_cast<int32>(kMostBytes)),
            option(k_ESteamNetworkingConfig_RecvBufferSize, 2 * 1024 * 1024),
            option(k_ESteamNetworkingConfig_SendBufferSize, 2 * 1024 * 1024),
            option(k_ESteamNetworkingConfig_SendRateMin, 1024 * 1024),
            option(k_ESteamNetworkingConfig_SendRateMax, 1024 * 1024),
        };
        SteamNetworkingConfigValue_t user;
        user.SetInt64(k_ESteamNetworkingConfig_ConnectionUserData, m_id);
        v.push_back(user);
        SteamNetworkingConfigValue_t callback;
        callback.SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, reinterpret_cast<void*>(&GnsTransport::statusChanged));
        v.push_back(callback);
        return v;
    }

    bool dial(const SteamNetworkingIPAddr& at, std::string& error) {
        auto options = common();
        const HSteamNetConnection c = sockets()->ConnectByIPAddress(at, static_cast<int>(options.size()), options.data());
        if (c == k_HSteamNetConnection_Invalid) {
            error = "That address can't be reached";
            return false;
        }
        sockets()->SetConnectionPollGroup(c, m_group);
        m_open.insert(c);
        return true;
    }

    void finishLookup() {
        SteamNetworkingIPAddr at;
        {
            const std::scoped_lock lock(m_lookup->mutex);
            if (!m_lookup->finished) return;
            at = m_lookup->address;
            if (!m_lookup->found) m_failed = "There's no computer named " + m_lookingFor;
        }
        m_lookup.reset();
        if (m_failed.empty() && !dial(at, m_failed) && m_failed.empty()) m_failed = "That address can't be reached";
    }

    static void statusChanged(SteamNetConnectionStatusChangedCallback_t* s) {
        // The callback's own copy of the number can be from before it was set.
        const auto at = s_all.find(sockets()->GetConnectionUserData(s->m_hConn));
        const int64 user = s->m_info.m_nUserData; // a copy: the library packs these, so it isn't where a reference may point
        const auto from = at != s_all.end() ? at : s_all.find(user);
        if (from == s_all.end()) return;
        from->second->m_changes.push_back({s->m_hConn, s->m_info.m_eState, s->m_info.m_eEndReason, s->m_info.m_szEndDebug,
                                           s->m_info.m_hListenSocket != k_HSteamListenSocket_Invalid});
    }

    void change(const Change& c) {
        switch (c.state) {
        case k_ESteamNetworkingConnectionState_Connecting:
            if (!c.incoming) return;
            if (!accept || !accept() || sockets()->AcceptConnection(c.connection) != k_EResultOK) {
                sockets()->CloseConnection(c.connection, k_ESteamNetConnectionEnd_App_Generic, "The host is busy", false);
                return;
            }
            sockets()->SetConnectionPollGroup(c.connection, m_group);
            m_open.insert(c.connection);
            opened(c.connection);
            return;
        case k_ESteamNetworkingConnectionState_Connected:
            if (!c.incoming && m_open.contains(c.connection)) opened(c.connection);
            return;
        case k_ESteamNetworkingConnectionState_ClosedByPeer:
        case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
            if (!m_open.contains(c.connection)) {
                sockets()->CloseConnection(c.connection, 0, nullptr, false);
                return;
            }
            m_ended.emplace_back(c.connection, reason(c));
            return;
        default: return;
        }
    }

    static std::string reason(const Change& c) {
        // Our own words arrive as they were given to close(). The library's are for programmers.
        if (c.state == k_ESteamNetworkingConnectionState_ClosedByPeer && c.reason >= k_ESteamNetConnectionEnd_App_Min &&
            c.reason <= k_ESteamNetConnectionEnd_App_Max && !c.text.empty())
            return c.text;
        if (c.reason == k_ESteamNetConnectionEnd_Misc_Timeout) return c.incoming ? "The connection was lost" : "No answer from the host";
        log::debug("Connection ended: {} ({})", c.text, c.reason);
        return "The connection was lost";
    }

    static inline int64 s_lastId = 0;
    static inline std::map<int64, GnsTransport*> s_all;

    int64 m_id;
    HSteamListenSocket m_listener = k_HSteamListenSocket_Invalid;
    HSteamNetPollGroup m_group = k_HSteamNetPollGroup_Invalid;
    std::set<u32> m_open;
    std::vector<Change> m_changes;
    std::vector<std::pair<u32, std::string>> m_ended;
    std::shared_ptr<Lookup> m_lookup;
    std::string m_lookingFor, m_failed;
};

} // namespace

bool available() { return true; }

void simulate(const Conditions& conditions) {
    g_conditions = conditions;
    if (g_users > 0) applyConditions();
}

std::unique_ptr<Transport> makeTransport(std::string& error) {
    if (!startLibrary(error)) return nullptr;
    return std::make_unique<GnsTransport>();
}

std::string addressHere() {
    // A home's or an office's addresses first; tunnels are left out: others in the room can't get in through one.
    std::string best;
    int bestRank = 0;
    const auto offer = [&](const sockaddr* at) {
        if (!at || at->sa_family != AF_INET) return;
        const in_addr& ip = reinterpret_cast<const sockaddr_in*>(at)->sin_addr;
        const u32 n = ntohl(ip.s_addr);
        const int rank = (n >> 16) == 0xC0A8 ? 5 : (n >> 24) == 10 ? 4 : (n >> 20) == 0xAC1 ? 3 : (n >> 16) == 0xA9FE ? 1 : 2; // 192.168, 10, 172.16 to 31, and 169.254 last
        char text[INET_ADDRSTRLEN] = {};
        if (rank <= bestRank || !inet_ntop(AF_INET, &ip, text, sizeof(text))) return;
        best = text;
        bestRank = rank;
    };
#if defined(_WIN32)
    ULONG size = 32 * 1024;
    std::vector<u64> room(size / sizeof(u64));
    const auto adapters = [&] { return reinterpret_cast<IP_ADAPTER_ADDRESSES*>(room.data()); };
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG got = GetAdaptersAddresses(AF_INET, flags, nullptr, adapters(), &size);
    if (got == ERROR_BUFFER_OVERFLOW) {
        room.resize(size / sizeof(u64) + 1);
        got = GetAdaptersAddresses(AF_INET, flags, nullptr, adapters(), &size);
    }
    if (got != NO_ERROR) return {};
    for (const IP_ADAPTER_ADDRESSES* a = adapters(); a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->IfType == IF_TYPE_TUNNEL || a->IfType == IF_TYPE_PPP) continue;
        for (const IP_ADAPTER_UNICAST_ADDRESS* u = a->FirstUnicastAddress; u; u = u->Next) offer(u->Address.lpSockaddr);
    }
#else
    ifaddrs* all = nullptr;
    if (getifaddrs(&all) != 0) return {};
    for (const ifaddrs* a = all; a; a = a->ifa_next) {
        if ((a->ifa_flags & IFF_UP) && (a->ifa_flags & IFF_RUNNING) && !(a->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT))) offer(a->ifa_addr);
    }
    freeifaddrs(all);
#endif
    return best;
}

} // namespace ayana::net
