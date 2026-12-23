#pragma once
#include "utils/configs/Config_World.h"
#include "utils/configs/Config_Camera.h"
#include <algorithm>

// One user-facing render radius in 32^3 chunks. Vulkan automatically uses
// a bounded CPU interaction ring and GPU-accelerated streaming outside it.
// OpenGL continues using the full selected radius for CPU world loading.
namespace Visual_Render_Distance {
// The exact player-visible ring is capped independently of the internal stress
// window and the separate distant LOD horizon.
inline constexpr int player_max = 16;
static_assert(player_max <= Config::render_distance_max);
constexpr int clamp(int chunks) noexcept {
    return std::clamp(chunks, Config::render_distance_min, player_max);
}
// The public setting is the total visible square. Keep game/physics and
// authoritative storage within a bounded CPU ring when Vulkan acceleration
// is active, without silently reducing OpenGL render distance.
constexpr int interactive(int visible, bool vulkan) noexcept {
    return vulkan ? std::min(clamp(visible), 8) : clamp(visible);
}
constexpr int visual(int ordinary, int requestedVisual) noexcept {
    return std::max(clamp(ordinary), clamp(requestedVisual));
}
constexpr int effective(int ordinary, int requestedVisual, bool gpuOwnedWorld) noexcept {
    return gpuOwnedWorld ? visual(ordinary, requestedVisual) : clamp(ordinary);
}
// Legacy options.txt used one render radius and a fixed six-chunk Vulkan CPU
// zone. Do not alter OpenGL or unsupported Vulkan devices during migration.
constexpr int migrate_legacy_ordinary(int previousRadius, bool gpuOwnedWorld) noexcept {
    return gpuOwnedWorld ? std::min(clamp(previousRadius), 6) : clamp(previousRadius);
}
constexpr float projection_far(int activeRadius) noexcept {
    // The stream window is an X/Z square. Include its diagonal and the
    // chunk's outer boundary; otherwise the far GPU rings are frustum clipped.
    return std::max(Config::camera_far,
                    float(clamp(activeRadius) * Config::chunk_size) * 1.414214f + 160.0f);
}
constexpr float fog_end(int activeRadius, float projectionFar) noexcept {
    return std::min(std::max(96.0f,
                    float(clamp(activeRadius) * Config::chunk_size) * 1.414214f),
                    projectionFar * 0.94f);
}
} // namespace Visual_Render_Distance
