#ifndef OPTICRAFT_TEMPLE_LAYOUT_H
#define OPTICRAFT_TEMPLE_LAYOUT_H

#include "world/blocks/Block_Types.h"
#include "world/structures/Snow_Refuge.h"
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

enum class Temple_Kind : uint8_t { Legacy, JungleShrine, MarshHut, SnowShelter, ForestLodge, Heathwatch, DryCistern };

struct Temple_Block {int x=0,y=0,z=0;Block_Types type=Block_Types::Air;uint8_t meta=0;};
struct Temple_Layout {
    static constexpr int tile_size=16,tile_count=4;
    int size_x=49,size_y=19,size_z=49;
    bool ruin=false;
    bool snow_refuge=false;
    Temple_Kind kind=Temple_Kind::Legacy;
    std::vector<Temple_Block> blocks;
    std::vector<Temple_Block> chests;
    std::vector<Temple_Block> secret_chests;
    std::vector<Temple_Block> spawners; // generated rune cages, not an activation state
    std::vector<Temple_Block> hazards; // lava at the bottom of each fall pit
    std::array<uint32_t,tile_count*tile_count+1> tile_offsets{};
};

struct Temple_Chest_Info { Temple_Kind kind=Temple_Kind::Legacy; bool hidden=false; bool upper_prize=false; bool healing_stash=false; };
inline std::optional<Temple_Chest_Info> temple_chest_lookup(const Temple_Layout& layout,int x,int y,int z) {
    auto matches=[=](const Temple_Block& block){return block.x==x&&block.y==y&&block.z==z;};
    for(const auto& chest:layout.chests) if(matches(chest)){
        if(layout.snow_refuge && x==Snow_Refuge::stash_x && y==Snow_Refuge::stash_y && z==Snow_Refuge::stash_z)
            return Temple_Chest_Info{layout.kind,true,false,true};
        for(const auto& secret:layout.secret_chests) if(matches(secret))return Temple_Chest_Info{layout.kind,true,layout.kind==Temple_Kind::Heathwatch&&chest.y==12};
        return Temple_Chest_Info{layout.kind,false};
    }
    return std::nullopt;
}

// Original layouts using existing OptiCraft blocks. Every coordinate occurs
// exactly once in a deterministic, tile-sorted write stream.
Temple_Layout make_temple_layout(uint32_t seed,bool ruin,Temple_Kind kind=Temple_Kind::Legacy,bool snow_refuge=false);
#endif
