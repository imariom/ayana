// API keys on Linux: the Secret Service (GNOME Keyring, KWallet and others) over D-Bus (D-197). libdbus is loaded at
// run time, as SDL does, and used under its AFL-2.1 license; its headers only give the types. No libdbus or no
// Secret Service: available() is false and keys come from the environment.
//
// The protocol: open a "plain" session (the secret travels over the local bus, as with libsecret's default), find
// items by attributes {application: ayana-editor, service, provider}, and unlock or create them in the default
// collection. When the keyring is locked, the service shows its own unlock prompt and the call waits for it.

#include "Keys.h"

#if AYANA_HAS_DBUS_HEADERS

#include <dbus/dbus.h>
#include <dlfcn.h>

#include <chrono>
#include <utility>
#include <vector>

namespace ayana::editor::assist::keystore {

namespace {

// The libdbus functions used, loaded once.
struct DBus {
    bool ok = false;
#define AYANA_DBUS_FN(name) decltype(&::name) name = nullptr;
#define AYANA_DBUS_FNS                                                                                                 \
    AYANA_DBUS_FN(dbus_error_init)                                                                                     \
    AYANA_DBUS_FN(dbus_error_free)                                                                                     \
    AYANA_DBUS_FN(dbus_error_is_set)                                                                                   \
    AYANA_DBUS_FN(dbus_bus_get_private)                                                                                \
    AYANA_DBUS_FN(dbus_connection_close)                                                                               \
    AYANA_DBUS_FN(dbus_connection_unref)                                                                               \
    AYANA_DBUS_FN(dbus_connection_set_exit_on_disconnect)                                                              \
    AYANA_DBUS_FN(dbus_connection_send_with_reply_and_block)                                                           \
    AYANA_DBUS_FN(dbus_connection_read_write)                                                                          \
    AYANA_DBUS_FN(dbus_connection_pop_message)                                                                         \
    AYANA_DBUS_FN(dbus_bus_add_match)                                                                                  \
    AYANA_DBUS_FN(dbus_bus_remove_match)                                                                               \
    AYANA_DBUS_FN(dbus_message_new_method_call)                                                                        \
    AYANA_DBUS_FN(dbus_message_unref)                                                                                  \
    AYANA_DBUS_FN(dbus_message_is_signal)                                                                              \
    AYANA_DBUS_FN(dbus_message_get_path)                                                                               \
    AYANA_DBUS_FN(dbus_message_iter_init)                                                                              \
    AYANA_DBUS_FN(dbus_message_iter_init_append)                                                                       \
    AYANA_DBUS_FN(dbus_message_iter_append_basic)                                                                      \
    AYANA_DBUS_FN(dbus_message_iter_append_fixed_array)                                                                \
    AYANA_DBUS_FN(dbus_message_iter_open_container)                                                                    \
    AYANA_DBUS_FN(dbus_message_iter_close_container)                                                                   \
    AYANA_DBUS_FN(dbus_message_iter_get_arg_type)                                                                      \
    AYANA_DBUS_FN(dbus_message_iter_get_basic)                                                                         \
    AYANA_DBUS_FN(dbus_message_iter_get_fixed_array)                                                                   \
    AYANA_DBUS_FN(dbus_message_iter_recurse)                                                                           \
    AYANA_DBUS_FN(dbus_message_iter_next)
    AYANA_DBUS_FNS
#undef AYANA_DBUS_FN

    DBus() {
        void* lib = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return;
        ok = true;
#define AYANA_DBUS_FN(name)                                                                                            \
    name = reinterpret_cast<decltype(&::name)>(dlsym(lib, #name));                                                     \
    ok = ok && name != nullptr;
        AYANA_DBUS_FNS
#undef AYANA_DBUS_FN
    }
};

const DBus& dbus() {
    static const DBus d;
    return d;
}

constexpr const char* kService = "org.freedesktop.secrets";
constexpr const char* kServicePath = "/org/freedesktop/secrets";
constexpr const char* kDefaultCollection = "/org/freedesktop/secrets/aliases/default";
constexpr int kCallMs = 10000;
constexpr int kPromptSeconds = 120;

struct Message {
    DBusMessage* m = nullptr;
    Message() = default;
    explicit Message(DBusMessage* msg) : m(msg) {}
    Message(Message&& o) noexcept : m(std::exchange(o.m, nullptr)) {}
    Message& operator=(Message&& o) noexcept {
        std::swap(m, o.m);
        return *this;
    }
    ~Message() {
        if (m) dbus().dbus_message_unref(m);
    }
};

// One private connection to the session bus and a plain session with the Secret Service, for one operation.
class Client {
public:
    Client() {
        const DBus& d = dbus();
        if (!d.ok) {
            m_error = "libdbus isn't installed.";
            return;
        }
        DBusError err;
        d.dbus_error_init(&err);
        m_conn = d.dbus_bus_get_private(DBUS_BUS_SESSION, &err);
        if (!m_conn) {
            m_error = take(err, "There's no D-Bus session.");
            return;
        }
        d.dbus_connection_set_exit_on_disconnect(m_conn, false);
        // OpenSession("plain", <"">) -> (v output, o session)
        Message call(d.dbus_message_new_method_call(kService, kServicePath, "org.freedesktop.Secret.Service", "OpenSession"));
        DBusMessageIter it, variant;
        d.dbus_message_iter_init_append(call.m, &it);
        const char* algorithm = "plain";
        const char* empty = "";
        d.dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &algorithm);
        d.dbus_message_iter_open_container(&it, DBUS_TYPE_VARIANT, "s", &variant);
        d.dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &empty);
        d.dbus_message_iter_close_container(&it, &variant);
        Message reply = send(call);
        if (!reply.m) return;
        DBusMessageIter r;
        d.dbus_message_iter_init(reply.m, &r);
        d.dbus_message_iter_next(&r); // past the output variant
        m_session = path(r);
        if (m_session.empty()) m_error = "The Secret Service didn't open a session.";
    }
    ~Client() {
        if (m_conn) {
            dbus().dbus_connection_close(m_conn);
            dbus().dbus_connection_unref(m_conn);
        }
    }
    bool ok() const { return m_error.empty(); }
    const std::string& error() const { return m_error; }

    // Items with this provider's attributes, unlocking them if they're locked.
    std::vector<std::string> find(std::string_view provider) {
        const DBus& d = dbus();
        Message call(d.dbus_message_new_method_call(kService, kServicePath, "org.freedesktop.Secret.Service", "SearchItems"));
        DBusMessageIter it;
        d.dbus_message_iter_init_append(call.m, &it);
        appendAttributes(it, provider);
        Message reply = send(call);
        if (!reply.m) return {};
        DBusMessageIter r;
        d.dbus_message_iter_init(reply.m, &r);
        std::vector<std::string> items = paths(r);
        d.dbus_message_iter_next(&r);
        std::vector<std::string> locked = paths(r);
        if (!locked.empty() && unlock(locked)) items.insert(items.end(), locked.begin(), locked.end());
        return items;
    }

    std::optional<std::string> secret(const std::string& item) {
        const DBus& d = dbus();
        Message call(d.dbus_message_new_method_call(kService, item.c_str(), "org.freedesktop.Secret.Item", "GetSecret"));
        DBusMessageIter it;
        d.dbus_message_iter_init_append(call.m, &it);
        const char* session = m_session.c_str();
        d.dbus_message_iter_append_basic(&it, DBUS_TYPE_OBJECT_PATH, &session);
        Message reply = send(call);
        if (!reply.m) return std::nullopt;
        // (oayays): session, parameters, value, content type
        DBusMessageIter r, s, bytes;
        d.dbus_message_iter_init(reply.m, &r);
        if (d.dbus_message_iter_get_arg_type(&r) != DBUS_TYPE_STRUCT) return std::nullopt;
        d.dbus_message_iter_recurse(&r, &s);
        d.dbus_message_iter_next(&s);
        d.dbus_message_iter_next(&s);
        if (d.dbus_message_iter_get_arg_type(&s) != DBUS_TYPE_ARRAY) return std::nullopt;
        d.dbus_message_iter_recurse(&s, &bytes);
        const char* data = nullptr;
        int n = 0;
        d.dbus_message_iter_get_fixed_array(&bytes, &data, &n);
        return std::string(data ? data : "", static_cast<size_t>(n));
    }

    bool create(std::string_view provider, std::string_view key) {
        if (!unlock({kDefaultCollection})) return false;
        const DBus& d = dbus();
        Message call(d.dbus_message_new_method_call(kService, kDefaultCollection, "org.freedesktop.Secret.Collection",
                                                    "CreateItem"));
        DBusMessageIter it, props, entry, variant, secret, bytes;
        d.dbus_message_iter_init_append(call.m, &it);
        // a{sv}: the label and the attributes
        d.dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &props);
        const std::string labelText = service() + ": " + std::string(provider) + " API key";
        const char* labelKey = "org.freedesktop.Secret.Item.Label";
        const char* label = labelText.c_str();
        d.dbus_message_iter_open_container(&props, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        d.dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &labelKey);
        d.dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &variant);
        d.dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &label);
        d.dbus_message_iter_close_container(&entry, &variant);
        d.dbus_message_iter_close_container(&props, &entry);
        const char* attrsKey = "org.freedesktop.Secret.Item.Attributes";
        d.dbus_message_iter_open_container(&props, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        d.dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &attrsKey);
        d.dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "a{ss}", &variant);
        appendAttributes(variant, provider);
        d.dbus_message_iter_close_container(&entry, &variant);
        d.dbus_message_iter_close_container(&props, &entry);
        d.dbus_message_iter_close_container(&it, &props);
        // (oayays): the secret
        d.dbus_message_iter_open_container(&it, DBUS_TYPE_STRUCT, nullptr, &secret);
        const char* session = m_session.c_str();
        d.dbus_message_iter_append_basic(&secret, DBUS_TYPE_OBJECT_PATH, &session);
        d.dbus_message_iter_open_container(&secret, DBUS_TYPE_ARRAY, "y", &bytes);
        d.dbus_message_iter_close_container(&secret, &bytes); // no parameters with "plain"
        d.dbus_message_iter_open_container(&secret, DBUS_TYPE_ARRAY, "y", &bytes);
        const char* value = key.data();
        d.dbus_message_iter_append_fixed_array(&bytes, DBUS_TYPE_BYTE, &value, static_cast<int>(key.size()));
        d.dbus_message_iter_close_container(&secret, &bytes);
        const char* contentType = "text/plain";
        d.dbus_message_iter_append_basic(&secret, DBUS_TYPE_STRING, &contentType);
        d.dbus_message_iter_close_container(&it, &secret);
        dbus_bool_t replace = true;
        d.dbus_message_iter_append_basic(&it, DBUS_TYPE_BOOLEAN, &replace);
        Message reply = send(call);
        if (!reply.m) return false;
        DBusMessageIter r;
        d.dbus_message_iter_init(reply.m, &r);
        const std::string item = path(r);
        d.dbus_message_iter_next(&r);
        const std::string prompt = path(r);
        return item != "/" || prompt == "/" || runPrompt(prompt);
    }

    bool erase(const std::string& item) {
        const DBus& d = dbus();
        Message call(d.dbus_message_new_method_call(kService, item.c_str(), "org.freedesktop.Secret.Item", "Delete"));
        Message reply = send(call);
        if (!reply.m) return false;
        DBusMessageIter r;
        d.dbus_message_iter_init(reply.m, &r);
        const std::string prompt = path(r);
        return prompt == "/" || prompt.empty() || runPrompt(prompt);
    }

private:
    static std::string take(DBusError& err, const char* fallback) {
        std::string text = dbus().dbus_error_is_set(&err) && err.message ? err.message : fallback;
        dbus().dbus_error_free(&err);
        return text;
    }

    Message send(const Message& call) {
        const DBus& d = dbus();
        if (!call.m) {
            m_error = "Out of memory.";
            return {};
        }
        DBusError err;
        d.dbus_error_init(&err);
        DBusMessage* reply = d.dbus_connection_send_with_reply_and_block(m_conn, call.m, kCallMs, &err);
        if (!reply) m_error = take(err, "The Secret Service didn't answer.");
        return Message(reply);
    }

    static std::string path(DBusMessageIter& it) {
        const int type = dbus().dbus_message_iter_get_arg_type(&it);
        if (type != DBUS_TYPE_OBJECT_PATH && type != DBUS_TYPE_STRING) return {};
        const char* p = nullptr;
        dbus().dbus_message_iter_get_basic(&it, &p);
        return p ? p : "";
    }

    static std::vector<std::string> paths(DBusMessageIter& it) {
        std::vector<std::string> out;
        if (dbus().dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_ARRAY) return out;
        DBusMessageIter a;
        dbus().dbus_message_iter_recurse(&it, &a);
        while (dbus().dbus_message_iter_get_arg_type(&a) == DBUS_TYPE_OBJECT_PATH) {
            out.push_back(path(a));
            dbus().dbus_message_iter_next(&a);
        }
        return out;
    }

    static void appendAttributes(DBusMessageIter& it, std::string_view provider) {
        const DBus& d = dbus();
        const std::string providerText(provider);
        const std::pair<const char*, const char*> attrs[] = {
            {"application", "ayana-editor"}, {"service", service().c_str()}, {"provider", providerText.c_str()}};
        DBusMessageIter dict, entry;
        d.dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{ss}", &dict);
        for (const auto& [k, v] : attrs) {
            d.dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
            d.dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &k);
            d.dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &v);
            d.dbus_message_iter_close_container(&dict, &entry);
        }
        d.dbus_message_iter_close_container(&it, &dict);
    }

    // Unlock(ao) -> (ao unlocked, o prompt). True when they're unlocked.
    bool unlock(const std::vector<std::string>& objects) {
        const DBus& d = dbus();
        Message call(d.dbus_message_new_method_call(kService, kServicePath, "org.freedesktop.Secret.Service", "Unlock"));
        DBusMessageIter it, array;
        d.dbus_message_iter_init_append(call.m, &it);
        d.dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "o", &array);
        for (const std::string& o : objects) {
            const char* p = o.c_str();
            d.dbus_message_iter_append_basic(&array, DBUS_TYPE_OBJECT_PATH, &p);
        }
        d.dbus_message_iter_close_container(&it, &array);
        Message reply = send(call);
        if (!reply.m) return false;
        DBusMessageIter r;
        d.dbus_message_iter_init(reply.m, &r);
        d.dbus_message_iter_next(&r);
        const std::string prompt = path(r);
        return prompt == "/" || prompt.empty() || runPrompt(prompt);
    }

    // Shows the service's prompt (an unlock dialog) and waits for its Completed signal.
    bool runPrompt(const std::string& prompt) {
        const DBus& d = dbus();
        const std::string rule = "type='signal',interface='org.freedesktop.Secret.Prompt',member='Completed',path='" + prompt + "'";
        DBusError err;
        d.dbus_error_init(&err);
        d.dbus_bus_add_match(m_conn, rule.c_str(), &err);
        if (d.dbus_error_is_set(&err)) {
            m_error = take(err, "Couldn't wait for the keyring.");
            return false;
        }
        Message call(d.dbus_message_new_method_call(kService, prompt.c_str(), "org.freedesktop.Secret.Prompt", "Prompt"));
        DBusMessageIter it;
        d.dbus_message_iter_init_append(call.m, &it);
        const char* window = "";
        d.dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &window);
        bool done = false, dismissed = true;
        if (send(call).m) {
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(kPromptSeconds);
            while (!done && std::chrono::steady_clock::now() < until && d.dbus_connection_read_write(m_conn, 200)) {
                while (DBusMessage* raw = d.dbus_connection_pop_message(m_conn)) {
                    Message msg(raw);
                    const char* p = d.dbus_message_get_path(raw);
                    if (!d.dbus_message_is_signal(raw, "org.freedesktop.Secret.Prompt", "Completed") || !p || prompt != p)
                        continue;
                    DBusMessageIter r;
                    dbus_bool_t value = true;
                    if (d.dbus_message_iter_init(raw, &r) && d.dbus_message_iter_get_arg_type(&r) == DBUS_TYPE_BOOLEAN)
                        d.dbus_message_iter_get_basic(&r, &value);
                    dismissed = value;
                    done = true;
                }
            }
            if (!done) m_error = "The keyring didn't answer.";
            else if (dismissed) m_error = "The keyring wasn't unlocked.";
        }
        d.dbus_error_init(&err);
        d.dbus_bus_remove_match(m_conn, rule.c_str(), &err);
        d.dbus_error_free(&err);
        return done && !dismissed;
    }

    DBusConnection* m_conn = nullptr;
    std::string m_session;
    std::string m_error;
};

} // namespace

const char* backend() { return "Secret Service"; }

bool available() {
    // Asked once: whether a Secret Service answers on this session bus.
    static const bool yes = Client().ok();
    return yes;
}

std::string save(std::string_view provider, std::string_view key) {
    Client c;
    if (!c.ok()) return "No keyring is available: " + c.error();
    if (!c.create(provider, key)) return "The keyring couldn't save the key: " + c.error();
    return {};
}

std::optional<std::string> load(std::string_view provider, std::string* error) {
    Client c;
    if (c.ok())
        for (const std::string& item : c.find(provider))
            if (std::optional<std::string> key = c.secret(item)) return key;
    if (error && !c.ok()) *error = c.error();
    return std::nullopt;
}

std::string remove(std::string_view provider) {
    Client c;
    if (!c.ok()) return "No keyring is available: " + c.error();
    for (const std::string& item : c.find(provider))
        if (!c.erase(item)) return "The keyring couldn't remove the key: " + c.error();
    return {};
}

} // namespace ayana::editor::assist::keystore

#else // built without libdbus's headers: no keyring, keys from the environment only

namespace ayana::editor::assist::keystore {
const char* backend() { return "Secret Service"; }
bool available() { return false; }
std::string save(std::string_view, std::string_view) { return "This build has no keyring support."; }
std::optional<std::string> load(std::string_view, std::string*) { return std::nullopt; }
std::string remove(std::string_view) { return {}; }
} // namespace ayana::editor::assist::keystore

#endif
