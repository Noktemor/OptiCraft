// OptiCraft Copper Logic — hopper block-entity tick order.
// Registered hoppers tick once per game tick, in active registration order.
// Java's relative 7/8 rule becomes an absolute seven-tick deadline for
// receivers that participate in the current pass, regardless of order.
#pragma once
#include "world/logic/Hopper_Cooldown.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <list>
#include <iterator>
#include <map>
#include <utility>

namespace Hopper_Schedule {
using Key = std::array<int, 3>;

// Hash-based, deterministic *approximation* of the iteration order after a
// Java Edition chunk reload. Java uses a hash table whose capacity, collision
// history, and positions of OTHER block entities also matter; this is not
// claimed to reproduce its full internal iteration order.
inline std::uint32_t reload_bucket(const Key& key) noexcept {
    // Equivalent to the conventional Vec3i coordinate hash under uint32 wrap.
    const auto x = static_cast<std::uint32_t>(key[0]);
    const auto y = static_cast<std::uint32_t>(key[1]);
    const auto z = static_cast<std::uint32_t>(key[2]);
    const std::uint32_t hash = (y + z * 31u) * 31u + x;
    const std::uint32_t mixed = hash * 0x9e3779b9u;
    return mixed ^ (mixed >> 16);
}

// Linked order preserves placement/registration sequence even when positions
// have reverse coordinate order; std::map makes membership and erase O(log N).
// We don't rebuild or sort the entire resident population each game tick.
class Resident_Order {
    struct Node {
        Key position;
        std::uint64_t last_ticked = 0;
        std::uint64_t admitted_during_tick = 0;
    };
    using List = std::list<Node>;
    List m_order;
    std::map<Key, List::iterator> m_index;
    std::uint64_t m_active_tick = 0;
public:
    Resident_Order() = default;
    // m_index contains iterators into m_order. Never accidentally copy them.
    Resident_Order(const Resident_Order&) = delete;
    Resident_Order& operator=(const Resident_Order&) = delete;
    Resident_Order(Resident_Order&&) = delete;
    Resident_Order& operator=(Resident_Order&&) = delete;

    bool insert(const Key& position) {
        if (m_index.contains(position)) return false;
        m_order.push_back(Node{position, 0, m_active_tick});
        auto it = std::prev(m_order.end());
        try { m_index.emplace(position, it); }
        catch (...) { m_order.erase(it); throw; }
        return true;
    }
    bool erase(const Key& position) {
        auto it = m_index.find(position);
        if (it == m_index.end()) return false;
        m_order.erase(it->second);
        m_index.erase(it);
        return true;
    }
    void clear() { m_index.clear(); m_order.clear(); }
    bool empty() const noexcept { return m_order.empty(); }
    std::size_t size() const noexcept { return m_order.size(); }
    bool contains(const Key& position) const { return m_index.contains(position); }
    bool ticked_this_tick(const Key& position, std::uint64_t now) const {
        auto it = m_index.find(position);
        return it != m_index.end() && now != 0 && it->second->last_ticked == now;
    }
    // A registered receiver visited earlier already had its tick. A receiver
    // still pending in this pass gets its normal decrement later. A node
    // admitted mid-pass is not promised that visit; use the conservative
    // eight-tick deadline until it is actually visited.
    bool receives_tick(const Key& position, std::uint64_t now) const {
        auto it = m_index.find(position);
        if (it == m_index.end() || now == 0) return false;
        return it->second->last_ticked == now ||
            (m_active_tick == now && it->second->admitted_during_tick != now);
    }
    template<class Visitor>
    void tick(std::uint64_t now, Visitor&& visit) {
        struct Tick_Scope {
            std::uint64_t& active;
            std::uint64_t previous;
            ~Tick_Scope() { active = previous; }
        } scope{m_active_tick, std::exchange(m_active_tick, now)};
        // Newly registered hoppers must not receive an extra tick in the same
        // simulation step. Caller must not erase the next iterator mid-visit.
        const std::size_t starting_count = m_order.size();
        auto it = m_order.begin();
        for (std::size_t i = 0; i < starting_count && it != m_order.end(); ++i) {
            auto current = it++;
            current->last_ticked = now; // even a cooling/locked hopper was visited
            visit(current->position);
        }
    }
};

// Reserve the deadline node BEFORE transferring any items. An unsuccessful
// attempt must not leave behind a newly allocated idle entry.
class Deadline_Admission {
    using Map = std::map<Key, std::uint64_t>;
    Map& m_deadlines;
    Map::iterator m_entry;
    bool m_rollback;
public:
    Deadline_Admission(Map& deadlines, const Key& key) : m_deadlines(deadlines) {
        auto [it, inserted] = deadlines.try_emplace(key, 0);
        m_entry = it;
        m_rollback = inserted;
    }
    Deadline_Admission(const Deadline_Admission&) = delete;
    Deadline_Admission& operator=(const Deadline_Admission&) = delete;
    ~Deadline_Admission() { if (m_rollback) m_deadlines.erase(m_entry); }
    void commit(std::uint64_t deadline) noexcept {
        m_entry->second = deadline;
        m_rollback = false;
    }
};

inline std::uint8_t empty_receiver_delay(const Resident_Order& resident,
                                         const Key& receiver,
                                         std::uint64_t now) {
    // Java assigns eight relative ticks before a not-yet-visited receiver's
    // update, then that same game tick reduces the remainder to seven.
    // An already-visited receiver gets seven immediately. Our deadlines
    // are absolute; storing eight for the pending visit would add a fictitious tick.
    return resident.receives_tick(receiver, now) ?
        Hopper_Cooldown::incoming_empty_ticks : Hopper_Cooldown::transfer_ticks;
}

inline void reset_empty_receiver_deadline(const Resident_Order& resident,
                                          const Key& receiver,
                                          std::uint64_t now,
                                          std::uint64_t& deadline) {
    // Java Edition resets the receiving hopper's regular cooldown even if it
    // was already counting down; max(deadline, now + delay) is incorrect here.
    deadline = now + empty_receiver_delay(resident, receiver, now);
}
}
