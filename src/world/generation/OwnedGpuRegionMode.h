#pragma once
#include <cstdint>
#include <span>

// The shared GPU material kernel can build complete below-sky levels from
// CPU regional inputs. Y>=200 needs the autonomous sky-island GPU producer.
namespace OwnedGpuRegionMode {
inline bool cpuPreparedRegion(bool requested, uint32_t generationAlgorithm,
                              bool overworldNoiseGround, bool skyIslands,
                              std::span<const int> levels) noexcept {
    if(!requested || generationAlgorithm!=4 || !overworldNoiseGround || levels.empty())return false;
    if(skyIslands)
        for(int y:levels)
            if(int64_t(y)*32+31>=200)return false;
    return true;
}
}
