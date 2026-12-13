#pragma once
#include <string_view>

// Immutable for a world lifetime, including Vulkan -> OpenGL fallback.
// The legacy CPU-column material accelerator is NOT the graphics-owned
// Vulkan far-chunk producer. In a threaded world it submits/polls only on
// the graphics owner, using the existing protected preparation queues.
struct Simulation_Backend_Policy {
    bool opengl_worker = true;
    bool vulkan_worker = true;

    static constexpr bool enabled(const char* value) noexcept {
        return value && std::string_view(value) == "1";
    }
    static constexpr bool enabled_by_default(const char* value) noexcept {
        return !value || enabled(value);
    }

    static constexpr Simulation_Backend_Policy from_environment(
        const char* gl, const char* vk) noexcept {
        // Both backends use independent simulation. An explicit value other
        // than "1" selects the sequential A/B and troubleshooting path.
        return {enabled_by_default(gl), enabled_by_default(vk)};
    }
    constexpr bool worker(bool vulkan) const noexcept {
        return vulkan ? vulkan_worker : opengl_worker;
    }
    // Direct world-owner pumping is allowed only in a sequential world.
    constexpr bool allow_legacy_gpu_worldgen() const noexcept {
        return !opengl_worker && !vulkan_worker;
    }
    constexpr bool graphics_owned_legacy_worldgen() const noexcept {
        return opengl_worker || vulkan_worker;
    }
};
