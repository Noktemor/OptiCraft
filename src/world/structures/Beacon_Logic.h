#pragma once

#include "entities/effects/Status_Effect_Types.h"
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <array>
#include <cstdint>

namespace Beacon_Logic {
inline constexpr auto block=static_cast<Block_Types>(931);
inline constexpr int max_range=50,layer_count=4;
inline constexpr float effect_seconds=5.f;
inline constexpr std::array choices{Status_Effect::Speed,Status_Effect::Jump_Boost,Status_Effect::Resistance};
inline bool mineral(Block_Types block) noexcept {
    // Registry IDs for compact iron, gold and copper blocks.
    const auto id=static_cast<Block_ID>(block);
    return id>=257&&id<=259;
}
template<class Read>
int layers(Read&& read){
    int complete=0;
    for(int layer=1;layer<=layer_count;++layer){
        for(int z=-layer;z<=layer;++z)for(int x=-layer;x<=layer;++x)
            if(!mineral(read(x,-layer,z)))return complete;
        complete=layer;
    }
    return complete;
}
inline int range(int tier) noexcept {return tier>=1&&tier<=layer_count?10+tier*10:0;}
inline int selectable(int tier) noexcept {return std::clamp(tier,1,3);}
inline unsigned focus(uint8_t metadata,int tier) noexcept {
    return metadata<unsigned(selectable(tier))?metadata:0u;
}
inline bool in_range(glm::vec3 player,glm::ivec3 cell,int tier) noexcept {
    const auto d=player-(glm::vec3(cell)+glm::vec3(.5f));
    const auto r=float(range(tier));
    return r>0.f&&glm::dot(d,d)<=r*r;
}
}
