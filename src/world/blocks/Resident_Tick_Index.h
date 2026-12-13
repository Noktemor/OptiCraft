#pragma once

#include <array>
#include <cassert>
#include <cstddef>
#include <limits>
#include <map>
#include <vector>

// Single-writer spatial index for ticking block entities. The owning map keeps
// entity addresses stable across rehashes; erase the index entry BEFORE the
// owning entity, and clear the index before replacing the owning map.
// Visitor may change entity state but must not change index membership.
template<class Entity>
class Resident_Tick_Index {
public:
    using Key = std::array<int, 3>;
private:
    static constexpr auto inactive = std::numeric_limits<std::size_t>::max();
    struct Entry { Key position; Entity* entity; };
    struct Bucket { std::vector<Entry> entries; std::size_t active_slot = inactive; };
    std::map<Key, Bucket> m_buckets;
    std::vector<Bucket*> m_active;
    std::size_t m_active_count = 0;

    void activate(Bucket& bucket) {
        if (bucket.active_slot != inactive) return;
        m_active.push_back(&bucket);
        bucket.active_slot = m_active.size()-1;
        m_active_count += bucket.entries.size();
    }
    void deactivate(Bucket& bucket) {
        if (bucket.active_slot == inactive) return;
        m_active_count -= bucket.entries.size();
        const auto slot = bucket.active_slot;
        m_active[slot] = m_active.back();
        m_active[slot]->active_slot = slot;
        m_active.pop_back();
        bucket.active_slot = inactive;
    }
public:
    Resident_Tick_Index() = default;
    Resident_Tick_Index(const Resident_Tick_Index&) = delete;
    Resident_Tick_Index& operator=(const Resident_Tick_Index&) = delete;
    Resident_Tick_Index(Resident_Tick_Index&&) = delete;
    Resident_Tick_Index& operator=(Resident_Tick_Index&&) = delete;

    bool contains(const Key& chunk, const Key& position) const {
        const auto it=m_buckets.find(chunk);
        if (it==m_buckets.end()) return false;
        for (const auto& e:it->second.entries) if (e.position==position) return true;
        return false;
    }
    void insert(const Key& chunk, const Key& position, Entity& entity, bool resident) {
        auto [it,created]=m_buckets.try_emplace(chunk);
        auto& bucket=it->second;
        for (auto& entry : bucket.entries) {
            if (entry.position == position) {
                // Activation may allocate; keep the old pointer on failure.
                set_resident(chunk, resident);
                entry.entity = &entity;
                return;
            }
        }
        try {
            // Reserve the activation slot BEFORE publishing an entry. Otherwise
            // a failed activation leaves a registered but inactive entity.
            if (resident && bucket.active_slot==inactive && m_active.size()==m_active.capacity()) {
                const auto n=m_active.size();
                m_active.reserve(n==0 ? 1 : n<=m_active.max_size()/2 ? n*2 : n+1);
            }
            bucket.entries.push_back({position, &entity});
        } catch (...) {
            if (created) m_buckets.erase(it);
            throw;
        }
        if (bucket.active_slot != inactive) ++m_active_count;
        if (resident) activate(bucket); else deactivate(bucket);
    }
    void erase(const Key& chunk, const Key& position) {
        const auto it = m_buckets.find(chunk);
        if (it == m_buckets.end()) return;
        auto& bucket = it->second;
        for (std::size_t i = 0; i < bucket.entries.size(); ++i) {
            if (bucket.entries[i].position != position) continue;
            if (bucket.active_slot != inactive) --m_active_count;
            bucket.entries[i] = bucket.entries.back();
            bucket.entries.pop_back();
            if (bucket.entries.empty()) {
                deactivate(bucket);
                m_buckets.erase(it);
            }
            return;
        }
    }
    void set_resident(const Key& chunk, bool resident) {
        const auto it = m_buckets.find(chunk);
        if (it == m_buckets.end()) return;
        if (resident) activate(it->second); else deactivate(it->second);
    }
    void deactivate_all() {
        for (auto* bucket : m_active) bucket->active_slot = inactive;
        m_active.clear();
        m_active_count = 0;
    }
    void clear() { deactivate_all(); m_buckets.clear(); }
    std::size_t active_count() const noexcept { return m_active_count; }
    template<class Visitor> void visit_chunk(const Key& chunk,Visitor&& visitor) const {
        auto it=m_buckets.find(chunk);
        if(it==m_buckets.end()||it->second.active_slot==inactive)return;
        for(const auto& entry:it->second.entries)visitor(entry.position,*entry.entity);
    }
    template<class Visitor> void visit(Visitor&& visitor) {
        for (auto* bucket : m_active)
            for (const auto& entry : bucket->entries)
                visitor(entry.position, *entry.entity);
    }
};
