#pragma once

#include "ayana/core/Types.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ayana {

// Typed publish / subscribe (M3-B readiness item f; D-051). Events are plain structs; handlers run
// synchronously on the thread that owns the bus (the editor's main thread):
//
//     EventBus bus;
//     EventBus::Subscription s = bus.subscribe<ScriptReloadEvent>([](const ScriptReloadEvent& e) { ... });
//     bus.publish(ScriptReloadEvent{...});         // owner thread: handlers run now
//     bus.post(ScriptReloadEvent{...});            // any thread: queued...
//     bus.dispatchQueued();                        // ...and delivered here, once per frame
//
// A Subscription unsubscribes when destroyed (it may outlive the bus). Handlers may subscribe or
// unsubscribe while an event is being delivered; the change applies from the next publish.
class EventBus {
    struct Handler {
        u64 id = 0;
        std::function<void(const void*)> fn;
    };
    struct State {
        std::unordered_map<const void*, std::vector<Handler>> handlers; // by event type
        u64 nextId = 1;
    };

public:
    class Subscription {
    public:
        Subscription() = default;
        Subscription(const Subscription&) = delete;
        Subscription& operator=(const Subscription&) = delete;
        Subscription(Subscription&& o) noexcept { *this = std::move(o); }
        Subscription& operator=(Subscription&& o) noexcept {
            if (this != &o) {
                reset();
                m_state = std::move(o.m_state);
                m_type = o.m_type;
                m_id = std::exchange(o.m_id, 0);
            }
            return *this;
        }
        ~Subscription() { reset(); }

        void reset() {
            if (const std::shared_ptr<State> s = m_state.lock(); s && m_id) {
                const auto it = s->handlers.find(m_type);
                if (it != s->handlers.end())
                    std::erase_if(it->second, [this](const Handler& h) { return h.id == m_id; });
            }
            m_state.reset();
            m_id = 0;
        }
        bool active() const { return m_id != 0 && !m_state.expired(); }

    private:
        friend class EventBus;
        Subscription(const std::shared_ptr<State>& state, const void* type, u64 id) : m_state(state), m_type(type), m_id(id) {}
        std::weak_ptr<State> m_state;
        const void* m_type = nullptr;
        u64 m_id = 0;
    };

    EventBus() = default;
    EventBus(const EventBus&) = delete;
    EventBus& operator=(const EventBus&) = delete;

    template <typename E>
    [[nodiscard]] Subscription subscribe(std::function<void(const E&)> handler) {
        const u64 id = m_state->nextId++;
        m_state->handlers[typeKey<E>()].push_back(
            {id, [h = std::move(handler)](const void* e) { h(*static_cast<const E*>(e)); }});
        return Subscription(m_state, typeKey<E>(), id);
    }

    // Delivers `event` to every current subscriber of E, in subscription order. Owner thread only.
    template <typename E>
    void publish(const E& event) {
        const auto it = m_state->handlers.find(typeKey<E>());
        if (it == m_state->handlers.end() || it->second.empty()) return;
        const std::vector<Handler> handlers = it->second; // handlers may (un)subscribe while we deliver
        for (const Handler& h : handlers) h.fn(&event);
    }

    // Queues `event` for the next dispatchQueued(). Safe from any thread (background builds).
    template <typename E>
    void post(E event) {
        std::scoped_lock lock(m_queueMutex);
        m_queue.push_back([this, e = std::move(event)] { publish(e); });
    }

    // Publishes the queued events in the order they were posted; returns how many. Owner thread only.
    usize dispatchQueued() {
        std::vector<std::function<void()>> queued;
        {
            std::scoped_lock lock(m_queueMutex);
            queued.swap(m_queue);
        }
        for (const auto& deliver : queued) deliver();
        return queued.size();
    }

    template <typename E>
    usize subscriberCount() const {
        const auto it = m_state->handlers.find(typeKey<E>());
        return it == m_state->handlers.end() ? 0 : it->second.size();
    }

private:
    template <typename E>
    static const void* typeKey() {
        static const char key = 0;
        return &key;
    }

    std::shared_ptr<State> m_state = std::make_shared<State>();
    std::mutex m_queueMutex;
    std::vector<std::function<void()>> m_queue;
};

} // namespace ayana
