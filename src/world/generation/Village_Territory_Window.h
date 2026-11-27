#pragma once

#include "utils/configs/Config_World.h"
#include "world/generation/Structure_Placement.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

// Lazy, chunk-local village site cache for decoration and native GPU tree
// candidates. The 48x48 decoration window intersects at most two 320-block
// placement cells per axis; the union of their 3x3 lookup neighbourhoods is
// therefore at most 4x4 sites. A site is fetched only when a tree candidate
// actually needs the exclusion test. No global mutex for repeated candidates.
//
// This tests BOOLEAN village membership, not the nearest F1 village identity.
// Ownership/tie-breaking must continue to use Structure_Placement.
class Village_Territory_Window {
public:
    static constexpr int margin = Config::decoration_overhang;
    static constexpr int side = Config::chunk_size + 2 * margin;
    static constexpr int cell_size = Structure_Placement::kCellSize;
    static_assert(side > 0 && side < cell_size);

    bool reset(int chunk_x, int chunk_z) noexcept {
        ready_ = false;
        fetched_.fill(false);
        sites_.fill(std::nullopt);
        const int64_t x0 = int64_t(chunk_x) * Config::chunk_size - margin;
        const int64_t z0 = int64_t(chunk_z) * Config::chunk_size - margin;
        constexpr int64_t min = std::numeric_limits<int>::min();
        constexpr int64_t max = std::numeric_limits<int>::max();
        if (x0 < min || z0 < min || x0 + side - 1 > max || z0 + side - 1 > max)
            return false;
        origin_x_ = int(x0);
        origin_z_ = int(z0);
        first_cx_ = floor_cell(x0) - 1;
        first_cz_ = floor_cell(z0) - 1;
        last_cx_ = floor_cell(x0 + side - 1) + 1;
        last_cz_ = floor_cell(z0 + side - 1) + 1;
        columns_ = int(last_cx_ - first_cx_ + 1);
        rows_ = int(last_cz_ - first_cz_ + 1);
        if (columns_ > 4 || rows_ > 4 || columns_ <= 0 || rows_ <= 0 ||
            first_cx_ < min || last_cx_ > max || first_cz_ < min || last_cz_ > max)
            return false;
        ready_ = true;
        return true;
    }

    template<class SiteLookup>
    std::optional<bool> at(int world_x, int world_z, SiteLookup&& site_at) {
        if (!ready_) return std::nullopt;
        const int64_t dx = int64_t(world_x) - origin_x_;
        const int64_t dz = int64_t(world_z) - origin_z_;
        if (dx < 0 || dz < 0 || dx >= side || dz >= side) return std::nullopt;
        const int64_t cx0 = floor_cell(world_x), cz0 = floor_cell(world_z);
        // Same loop and tie-independent membership as village_territory_at:
        // no centre outside the 3x3 neighbourhood can own this column.
        for (int oz = -1; oz <= 1; ++oz)
            for (int ox = -1; ox <= 1; ++ox) {
                const int64_t cx = cx0 + ox, cz = cz0 + oz;
                const int ix = int(cx - first_cx_), iz = int(cz - first_cz_);
                if (ix < 0 || ix >= columns_ || iz < 0 || iz >= rows_)
                    return std::nullopt; // Safe fallback, never guess.
                const std::size_t slot = std::size_t(iz) * 4u + std::size_t(ix);
                if (!fetched_[slot]) {
                    sites_[slot] = site_at(int(cx), int(cz));
                    fetched_[slot] = true;
                }
                const auto& site = sites_[slot];
                if (!site) continue;
                const int64_t ex = int64_t(site->x) - world_x;
                const int64_t ez = int64_t(site->z) - world_z;
                const int64_t radius = site->radius;
                if (radius >= 0 && ex >= -radius && ex <= radius &&
                    ez >= -radius && ez <= radius && ex * ex + ez * ez <= radius * radius)
                    return true;
            }
        return false;
    }

    bool ready() const noexcept { return ready_; }

private:
    static constexpr int64_t floor_cell(int64_t x) noexcept {
        return x >= 0 ? x / cell_size : -((-x - 1) / cell_size) - 1;
    }
    int origin_x_ = 0, origin_z_ = 0;
    int columns_ = 0, rows_ = 0;
    int64_t first_cx_ = 0, first_cz_ = 0, last_cx_ = 0, last_cz_ = 0;
    bool ready_ = false;
    std::array<bool, 16> fetched_{};
    std::array<std::optional<Village_Site>, 16> sites_{};
};
