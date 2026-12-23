#pragma once

#include "world/fishing/Fishing_Line.h"
#include "world/generation/World_Generator.h"

namespace Fishing_Loot {
inline Habitat habitat_at(const World_Generator& gen,glm::ivec3 p) {
    const auto classify=[](Biome_Id biome){
        switch(biome){
            case Biome_Id::Ocean:case Biome_Id::Cold_Ocean:case Biome_Id::Warm_Ocean:case Biome_Id::Coral_Reef:
                return Habitat::Ocean;
            case Biome_Id::Swamp:case Biome_Id::Mangrove_Swamp:
                return Habitat::Marsh;
            default:return Habitat::Inland;
        }
    };
    const auto here=gen.biome_id(p.x,p.y,p.z);
    if(here!=Biome_Id::Shallow_Water)return classify(here);
    // The biome API labels water atop a marsh as Shallow Water. Read
    // the shore climate at the natural bed, not the air above the float.
    const int floor=gen.get_height(p.x,p.z);
    return p.y>=floor&&p.y-floor<=8?classify(gen.biome_id(p.x,floor,p.z)):Habitat::Inland;
}
}
