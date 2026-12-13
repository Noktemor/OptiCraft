#pragma once
#include <array>
#include <cstdint>
namespace OptiCraft::Vulkan {
// Exact post-overlay block IDs and metadata; lighting is derived on CPU load.
struct GpuRecoveryWords {
    std::array<uint32_t,16384> blocks;
    std::array<uint32_t,8192> metadata;
};
static_assert(sizeof(GpuRecoveryWords)==96*1024);
}
