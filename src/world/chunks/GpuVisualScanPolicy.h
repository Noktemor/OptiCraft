#pragma once
#include <cstddef>
#include <cstdint>

// A small fraction of the bounded visual scan continues through the older
// backlog while most probes always prioritize the current player vicinity.
// Does not create extra GPU submissions or bypass the existing admission cap.
struct GpuVisualScanPolicy final {
    static constexpr std::uint64_t fairProbeInterval = 4;
    static constexpr bool fairProbe(std::uint64_t index) noexcept {
        return index % fairProbeInterval == fairProbeInterval - 1;
    }
    static constexpr std::size_t clampCursor(std::size_t previous,
                                              std::size_t entries) noexcept {
        return entries ? previous % entries : 0;
    }
};
