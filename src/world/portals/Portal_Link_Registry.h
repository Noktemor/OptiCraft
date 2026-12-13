#pragma once

// Per-world list of portal entrances. Coordinates are the bottom, first inner
// cell of a 4x5 Nether frame or the center of an End portal. The registry
// belongs to the save, not to a streaming Chunk_Manager instance.
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <istream>
#include <ostream>
#include <new>
#include <type_traits>
#include <utility>
#include <string>
#include <vector>

struct Portal_Site {
    std::string dimension;
    glm::ivec3 origin{0};
    bool along_z = false;
    bool end_portal = false;
};

class Portal_Link_Registry {
public:
    void clear() { m_sites.clear(); }
    static constexpr size_t max_sites = 16384;
    bool remember(const Portal_Site& entry) {
        bool inserted = false;
        return remember_with_edit(entry.dimension, entry.origin, entry.along_z,
                                  entry.end_portal, [&] { inserted = true; return true; }, true)
            && inserted;
    }
    // Owner-thread only: edit must not reenter or mutate this registry. Its
    // false result means no block commit. Stage all allocations before edit;
    // successful publication needs only a noexcept move into reserved storage.
    template<class Edit>
    bool remember_with_edit(const std::string& dimension, glm::ivec3 origin,
                            bool along_z, bool end_portal, Edit&& edit,
                            bool insert_only = false) {
        if (dimension.empty()) return false;
        for (auto& e : m_sites) {
            if (e.dimension != dimension || e.origin != origin || e.end_portal != end_portal)
                continue;
            if (insert_only) return false;
            if (!edit()) return false;
            e.along_z = along_z;
            return true;
        }
        if (m_sites.size() >= max_sites) return false;
        Portal_Site pending;
        try {
            pending = {dimension, origin, along_z, end_portal};
            if (m_sites.size() == m_sites.capacity())
                m_sites.reserve(std::min(max_sites, std::max(size_t{1}, m_sites.capacity()*2)));
        } catch (const std::bad_alloc&) { return false; }
        if (!edit()) return false;
        static_assert(std::is_nothrow_move_constructible_v<Portal_Site>);
        m_sites.push_back(std::move(pending));
        return true;
    }
    bool forget(const Portal_Site& site) {
        const size_t count = m_sites.size();
        m_sites.erase(std::remove_if(m_sites.begin(), m_sites.end(), [&](const Portal_Site& e) {
            return e.dimension == site.dimension && e.origin == site.origin &&
                   e.end_portal == site.end_portal;
        }), m_sites.end());
        return m_sites.size() != count;
    }
    const Portal_Site* nearest(const std::string& dimension, float x, float z,
                               bool end_portal, float radius) const {
        const Portal_Site* best = nullptr;
        float best_dist_sq = radius * radius;
        for (const auto& e : m_sites) {
            if (e.dimension != dimension || e.end_portal != end_portal) continue;
            const float dx = static_cast<float>(e.origin.x) - x;
            const float dz = static_cast<float>(e.origin.z) - z;
            const float distance_sq = dx * dx + dz * dz;
            if (distance_sq <= best_dist_sq) { best = &e; best_dist_sq = distance_sq; }
        }
        return best;
    }
    // Inside the portal so players see the expected exit; the exit lock keeps
    // them from being immediately teleported back until they leave the plane.
    static glm::vec3 entry_position(const Portal_Site& e) {
        return {static_cast<float>(e.origin.x) + 0.5f,
                static_cast<float>(e.origin.y) + (e.end_portal ? 1.2f : 1.0f),
                static_cast<float>(e.origin.z) + 0.5f};
    }
    void save(std::ostream& out) const {
        for (const auto& e : m_sites)
            out << std::quoted(e.dimension) << ' ' << e.origin.x << ' ' << e.origin.y << ' '
                << e.origin.z << ' ' << e.along_z << ' ' << e.end_portal << '\n';
    }
    bool load(std::istream& in) {
        // Do not discard the live registry or publish a partially parsed file.
        Portal_Link_Registry staged;
        try {
            for (;;) {
                in >> std::ws;
                if (in.bad()) return false;
                if (in.eof()) break;
                if (!in) return false;
                Portal_Site e;
                if (!(in >> std::quoted(e.dimension) >> e.origin.x >> e.origin.y >> e.origin.z
                         >> e.along_z >> e.end_portal) || e.dimension.empty()) return false;
                // Duplicate legacy entries are harmless, but an oversized file
                // must not silently replace the index with a truncated subset.
                const auto duplicate = std::find_if(staged.m_sites.begin(), staged.m_sites.end(),
                    [&](const Portal_Site& old) {
                        return old.dimension == e.dimension && old.origin == e.origin &&
                               old.end_portal == e.end_portal;
                    });
                if (duplicate != staged.m_sites.end()) continue;
                if (staged.m_sites.size() >= max_sites) return false;
                staged.m_sites.push_back(std::move(e));
            }
        } catch (const std::bad_alloc&) { return false; }
          catch (const std::ios_base::failure&) { return false; }
        m_sites.swap(staged.m_sites);
        return true;
    }
private:
    std::vector<Portal_Site> m_sites;
};
