#pragma once
#include "world/generation/Ore_Heights_Ridge.h"
#include <bit>
#include <cstdint>
#include <span>
#include <algorithm>
namespace Gpu_Ridge_Levels {
// World topology and shader-material contracts are distinct. V9 changes
// only CPU-authored cave masks; its packed ore payload is still V8.
// Keep the exact material shader and all older callers' version values.
inline constexpr uint32_t shader_contract_version(uint32_t world_version) noexcept {
    return world_version==9u ? 8u : world_version;
}

// std430 binding 5 for *material-only* V6: nine signed Y locations, exact seed,
// biome IDs, then eight pre-rounded binary32 thresholds per world Y in dispatch order.
inline constexpr size_t header=12, words_per_level=32*8, capacity=header+9*words_per_level;
struct Packet {
    std::array<int32_t,capacity> words;
    size_t count{};
    bool pack(std::span<const int> levels,uint32_t seed,uint32_t forest,uint32_t badlands){
        if(levels.empty() || levels.size()>9)return false;
        for(int cy:levels)if(cy<Config::world_min_chunk_y||cy>Config::world_max_chunk_y)return false;
        std::fill_n(words.data(),9,0);
        std::copy(levels.begin(),levels.end(),words.begin());
        words[9]=std::bit_cast<int32_t>(seed);words[10]=int32_t(forest);words[11]=int32_t(badlands);
        count=header;
        for(int cy:levels)for(int j=0;j<32;++j){
            const int wy=cy*32+j;
            Ridge_Ore_Heights::Profile p{};
            if(wy>=Config::world_min_y && wy<=Config::world_max_y)
                p=Ridge_Ore_Heights::profiles[size_t(wy-Config::world_min_y)];
            for(float t:{p.coal,p.copper,p.iron,p.lapis,p.gold,p.badlands_gold,p.diamond,p.rare})
                words[count++]=std::bit_cast<int32_t>(t);
        }
        return true;
    }
};
}
