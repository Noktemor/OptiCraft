#pragma once
#include <algorithm>
#include <cstdint>

namespace OptiCraft::Vulkan {
// Fixed-at-world-attach split of the shared Vulkan resident slot table.
// Counts are 32^3 chunk sections, not columns. Retain enough CPU mirror
// slots for the ordinary radius + guard ring, but let small CPU zones
// devote more than 1/4 of the table to far GPU-only content.
// The estimate deliberately budgets six resident Y sections per near column;
// actual terrain and device-memory pressure still gate admissions.
struct GpuOwnedReservePolicy {
    static constexpr uint32_t choose(uint32_t total, int cpuRadius) noexcept {
        if (total < 64u) return 0;
        if (total <= 1024u) return std::clamp(total / 4u, 32u, 256u);
        const auto radius = static_cast<uint64_t>(std::clamp(cpuRadius, 2, 48));
        const uint64_t side = radius * 2u + 3u; // CPU window plus one-chunk guard
        const uint64_t estimatedNear = side * side * 6u;
        const uint32_t minimumCpu = std::max(256u, total / 4u);
        // Never allocate less than one quarter to the CPU mirror or more
        // than three quarters to the owned GPU zone. At large CPU radii,
        // retain the original 1/4 owned share instead of starving the CPU.
        const uint32_t keepCpu = static_cast<uint32_t>(std::clamp<uint64_t>(
            estimatedNear, minimumCpu, uint64_t(total) - std::max(32u, total / 4u)));
        return total - keepCpu;
    }
};
} // namespace OptiCraft::Vulkan
