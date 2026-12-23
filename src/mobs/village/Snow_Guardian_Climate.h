#pragma once
#include "world/generation/World_Generator.h"
#include <cmath>
#include <utility>

namespace Snow_Guardian_Climate {
// The project's surface biome classes, not a copied game temperature scale.
// The tropical and arid land palettes are warm; normal forests, cold deserts,
// high mountains and other non-hot palettes remain safe.
constexpr bool hot_biome(Biome_Id biome) noexcept {
    switch(biome){
        case Biome_Id::Jungle: case Biome_Id::Savanna: case Biome_Id::Desert:
        case Biome_Id::Stone_Desert: case Biome_Id::Badlands: case Biome_Id::Mangrove_Swamp:
            return true;
        default:return false;
    }
}
constexpr bool allowed_dimension(Dimension_Id id) noexcept {
    return id==Dimension_Id::Overworld||id==Dimension_Id::Superflat||
           id==Dimension_Id::Single_Biome||id==Dimension_Id::Single_Islands;
}
// One environmental pulse from the ordinary world damage cadence. Pause on
// unavailable body samples. Heat resistance cancels climate, not wet contact;
// concurrent causes never deal duplicate damage.
template<class Resident,class Hot,class Wet>
int pulse(glm::vec3 feet,float height,bool fire_resistant,
          Resident&& resident,Hot&& hot,Wet&& wet) {
    if(!std::isfinite(feet.x)||!std::isfinite(feet.y)||!std::isfinite(feet.z)||
       !std::isfinite(height)||height<=0.f||height>8.f||
       std::abs(feet.x)>1.e7f||std::abs(feet.z)>1.e7f||
       feet.y<Config::world_min_y||feet.y+height*.9f>Config::world_max_y+1.f)
        return 0;
    for(float h:{.06f,height*.5f,height*.9f})
        if(!resident(glm::ivec3(glm::floor(feet+glm::vec3(0,h,0)))))return 0;
    if(!fire_resistant&&std::forward<Hot>(hot)())return 1;
    return std::forward<Wet>(wet)()?1:0;
}
}
