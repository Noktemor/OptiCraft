#pragma once

#include "mobs/navigation/Navigation_AStar.h"
#include "utils/configs/Config_World.h"
#include <glm/glm.hpp>
#include <cmath>
#include <optional>

namespace Mob_Nav {
// Leave room for integer cell offsets, body clearance and search neighbours.
// Beyond this range float coordinates no longer resolve individual blocks.
inline constexpr float navigation_coordinate_limit = 8'000'000.f;
inline constexpr float navigation_max_body = 16.f;
inline constexpr float navigation_corridor = 18.f;
inline constexpr size_t navigation_max_snapshot_cells = 35u * 35u * 46u;
inline bool valid_navigation_point(const glm::vec3& p) noexcept {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
           std::abs(p.x) <= navigation_coordinate_limit && std::abs(p.z) <= navigation_coordinate_limit &&
           p.y >= Config::world_min_y - navigation_max_body && p.y <= Config::world_max_y + navigation_max_body;
}
inline bool valid_navigation_settings(Search_Settings s) noexcept {
    return std::isfinite(s.radius) && std::isfinite(s.height) && s.radius > 0.f &&
           s.radius <= navigation_max_body * .5f && s.height > 0.f && s.height <= navigation_max_body &&
           (s.travel == Travel::Ground || s.travel == Travel::Flying);
}
inline Cell navigation_cell(const glm::vec3& p) noexcept {
    return {static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y + .13f)),
            static_cast<int>(std::floor(p.z))};
}
struct Snapshot_Bounds { Grid grid; Cell from, goal; };
inline std::optional<Snapshot_Bounds> navigation_bounds(const glm::vec3& from, const glm::vec3& to,
                                                         Search_Settings settings) noexcept {
    if (!valid_navigation_point(from) || !valid_navigation_point(to) || !valid_navigation_settings(settings)) return {};
    const glm::vec3 delta = to - from;
    // A flying route must bound vertical displacement too. Horizontal-only
    // distance allowed a vertical target to snapshot an entire world column.
    const float dist = settings.travel == Travel::Flying ? glm::length(delta) : glm::length(glm::vec2(delta.x,delta.z));
    glm::vec3 goal = from + delta * (dist > navigation_corridor ? navigation_corridor / dist : 1.f);
    if (settings.travel == Travel::Ground) goal.y = std::clamp(goal.y,from.y-4.f,from.y+4.f);
    Snapshot_Bounds bounds;
    bounds.from = navigation_cell(from); bounds.goal = navigation_cell(goal);
    auto& g = bounds.grid;
    constexpr int xz = 8, y = 5;
    g.ox = std::min(bounds.from.x,bounds.goal.x)-xz;
    g.oz = std::min(bounds.from.z,bounds.goal.z)-xz;
    g.oy = std::max(Config::world_min_y,std::min(bounds.from.y,bounds.goal.y)-y);
    g.sx = std::max(bounds.from.x,bounds.goal.x)+xz-g.ox+1;
    g.sz = std::max(bounds.from.z,bounds.goal.z)+xz-g.oz+1;
    g.sy = std::min(Config::world_max_y,std::max(bounds.from.y,bounds.goal.y)+y+
                   static_cast<int>(std::ceil(settings.height))+1)-g.oy+1;
    // Validate signed extents before converting to size_t (e.g. outside world Y).
    if (g.sx <= 0 || g.sy <= 0 || g.sz <= 0 ||
        static_cast<size_t>(g.sx)*g.sy*g.sz > navigation_max_snapshot_cells) return {};
    return bounds;
}
} // namespace Mob_Nav
