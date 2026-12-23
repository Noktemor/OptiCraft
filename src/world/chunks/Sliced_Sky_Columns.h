#pragma once
#include "utils/configs/Config_World.h"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

// Incrementally refresh direct skylight for a streaming X/Z column. A single
// vertical chunk is a complete commit unit (including mesh invalidation).
// Never caches Chunk* across frames. Evicted layers are skipped; re-arrival
// schedules the column again through the normal streaming pipeline.
class Sliced_Sky_Columns {
public:
    bool active() const noexcept { return m_key.has_value(); }
    std::optional<uint64_t> active_key()const noexcept{return m_key;}
    void clear() noexcept { m_key.reset(); m_next_y = Config::world_min_chunk_y; m_first = true; }
    void start(uint64_t key) noexcept { m_key = key; m_next_y = Config::world_min_chunk_y; m_first = true; }

    template<class Loaded, class Apply>
    size_t advance(size_t max_layers, std::chrono::steady_clock::time_point deadline,
                   Loaded&& loaded, Apply&& apply) {
        if (!m_key || max_layers == 0) return 0;
        size_t completed = 0;
        while (m_next_y <= Config::world_max_chunk_y) {
            const int cy = m_next_y++;
            if (!loaded(*m_key,cy)) continue;
            apply(*m_key,cy,m_first);
            m_first = false;
            ++completed;
            if (completed >= max_layers || std::chrono::steady_clock::now() >= deadline) break;
        }
        if (m_next_y > Config::world_max_chunk_y) clear();
        return completed;
    }
private:
    std::optional<uint64_t> m_key;
    int m_next_y = Config::world_min_chunk_y;
    bool m_first = true;
};
