#pragma once
#include <cstdint>

namespace OptiCraft::Vulkan {
// The GPU priority flood performs the same strictly ordered serial actions
// regardless of where VkDispatch boundaries fall. A dispatch resumes from
// FloodState; the upper bound is sufficient for all 768x768 cells.
struct RegionalFloodSchedule final {
    static constexpr uint32_t width = 768;
    static constexpr uint32_t cells = width * width;
    static constexpr uint32_t maxActions = 5u * cells + 32u;
    // Four times as much progress per dispatch as the previous 1024-action
    // schedule, reducing per-dispatch barriers and fence scheduling overhead.
    // Do not increase without hardware frame-time validation.
    static constexpr uint32_t actionsPerDispatch = 4096;
    static constexpr uint32_t maxDispatches =
        (maxActions + actionsPerDispatch - 1u) / actionsPerDispatch;
};
static_assert(RegionalFloodSchedule::maxDispatches *
              RegionalFloodSchedule::actionsPerDispatch >= RegionalFloodSchedule::maxActions);
} // namespace OptiCraft::Vulkan
