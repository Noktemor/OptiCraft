#pragma once

#include <algorithm>
#include <cassert>
#include <cstddef>

// CPU chunk admission: scanning a far GPU section never consumes a CPU worker
// slot. An independent scan bound keeps per-frame filesystem work finite.
// Small, inline and allocation-free: this remains in Chunk_Manager's hot path.
class ChunkLoadScanBudget final {
public:
    static constexpr std::size_t defaultScanLimit = 768;
    explicit constexpr ChunkLoadScanBudget(std::size_t cpuSlots,
                                            std::size_t scanLimit = defaultScanLimit) noexcept
        : cpuSlots_(cpuSlots), scanLimit_(scanLimit) {}

    constexpr bool available() const noexcept {
        return cpuSlots_ != 0 && scanned_ < scanLimit_;
    }
    constexpr std::size_t take(std::size_t entries) const noexcept {
        return std::min({cpuSlots_, scanLimit_ - scanned_, entries});
    }
    constexpr void consume(std::size_t inspected, std::size_t admittedToCpu) noexcept {
        assert(inspected <= take(inspected));
        assert(admittedToCpu <= inspected);
        scanned_ += inspected;
        cpuSlots_ -= admittedToCpu;
    }
    constexpr std::size_t remainingCpuSlots() const noexcept { return cpuSlots_; }
    constexpr std::size_t scanned() const noexcept { return scanned_; }

private:
    std::size_t cpuSlots_ = 0;
    std::size_t scanned_ = 0;
    std::size_t scanLimit_ = defaultScanLimit;
};
