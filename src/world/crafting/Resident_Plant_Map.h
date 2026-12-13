#pragma once

#include "math/Hash_Utils.h"
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <utility>

// Owner-thread spatial index. Values remain in the original map for serialization.
// Select the smaller of occupied plant chunks and resident world chunks; never
// walk every saved plant when most of the world is asleep.
template<class Value>
class Resident_Plant_Map {
    using Map = std::unordered_map<glm::ivec3, Value, Chunk_Key_Hash>;
    using Bucket = std::unordered_set<glm::ivec3, Chunk_Key_Hash>;
    Map m_values;
    std::unordered_map<glm::ivec3, Bucket, Chunk_Key_Hash> m_buckets;
    static int floor_div(int v, int n) noexcept { return v / n - (v % n < 0); }
    static glm::ivec3 chunk_of(glm::ivec3 p) noexcept {
        return {floor_div(p.x, Config::chunk_size), floor_div(p.y, Config::chunk_height),
                floor_div(p.z, Config::chunk_size)};
    }
public:
    auto begin() const { return m_values.begin(); }
    auto end() const { return m_values.end(); }
    auto begin() { return m_values.begin(); }
    auto end() { return m_values.end(); }
    auto find(const glm::ivec3& p) { return m_values.find(p); }
    auto find(const glm::ivec3& p) const { return m_values.find(p); }
    bool contains(const glm::ivec3& p) const { return m_values.contains(p); }
    size_t size() const { return m_values.size(); }
    Value& at(const glm::ivec3& p) { return m_values.at(p); }
    template<class... Args>
    auto try_emplace(const glm::ivec3& p, Args&&... args) {
        auto result = m_values.try_emplace(p, std::forward<Args>(args)...);
        if (result.second) {
            try {
                auto [bucket, created] = m_buckets.try_emplace(chunk_of(p));
                try { bucket->second.insert(p); }
                catch (...) {
                    if (created) m_buckets.erase(bucket);
                    throw;
                }
            } catch (...) {
                m_values.erase(result.first);
                throw;
            }
        }
        return result;
    }
    Value& operator[](const glm::ivec3& p) { return try_emplace(p).first->second; }
    void erase(const glm::ivec3& p) {
        if (!m_values.erase(p)) return;
        const auto b = m_buckets.find(chunk_of(p));
        b->second.erase(p);
        if (b->second.empty()) m_buckets.erase(b);
    }
    void clear() { m_values.clear(); m_buckets.clear(); }
    template<class World>
    void resident_positions(const World& world, std::vector<glm::ivec3>& out) const {
        out.clear();
        if (m_buckets.empty()) return;
        auto append = [&](const Bucket& b) { out.insert(out.end(), b.begin(), b.end()); };
        if (m_buckets.size() <= world.get_loaded_count()) {
            for (const auto& [c, b] : m_buckets)
                if (world.is_chunk_loaded(c.x,c.y,c.z)) append(b);
        } else {
            world.for_each_loaded_chunk_position([&](const glm::ivec3& c) {
                const auto it = m_buckets.find(c);
                if (it != m_buckets.end()) append(it->second);
            });
        }
    }
};
