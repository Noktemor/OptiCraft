#pragma once

#include "world/crafting/Crop_Manager.h"
#include "mobs/village/Village_Seeds.h"
#include "world/chunks/Chunk_Manager.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <optional>

namespace Village_Farming {
struct Harvest {
    glm::ivec3 position{};
    Crop_Kind kind = Crop_Kind::Wheat;
    int surplus = 0;
    bool planted = false;
    Block_Types extra_seed=Block_Types::Air;
};

// Один сбор или посадка за рабочий интервал. Не создаём чанки и не обходим весь мир.
inline std::optional<Harvest> work_once(Chunk_Manager& world,Crop_Manager& crops,glm::ivec3 workstation,Village_Seeds::Stock& seeds) {
    if (world.get_block_world(workstation.x,workstation.y,workstation.z)!=Block_Types::Composter)
        return std::nullopt;
    std::optional<glm::ivec3> empty_plot;
    for (int dz=-6;dz<=6;++dz) for(int dx=-6;dx<=6;++dx) for(int dy=-2;dy<=2;++dy) {
        const glm::ivec3 soil=workstation+glm::ivec3(dx,dy,dz);
        const glm::ivec3 plant=soil+glm::ivec3(0,1,0);
        const auto soil_chunk=world.get_chunk_coords_for_world(soil.x,soil.y,soil.z);
        const auto plant_chunk=world.get_chunk_coords_for_world(plant.x,plant.y,plant.z);
        if (!world.is_chunk_loaded(soil_chunk.x,soil_chunk.y,soil_chunk.z) ||
            !world.is_chunk_loaded(plant_chunk.x,plant_chunk.y,plant_chunk.z)) continue;
        const Block_Types ground=world.get_block_world(soil.x,soil.y,soil.z);
        if (ground!=Block_Types::Farmland && ground!=Block_Types::Farmland_Wet) continue;
        const Block_Types above=world.get_block_world(plant.x,plant.y,plant.z);
        if (Crop_Manager::is_crop_block(above) && Crop_Manager::is_mature(above)) {
            const Crop_Kind kind=Crop_Manager::kind_of(above);
            if(kind!=Crop_Kind::Wheat&&kind!=Crop_Kind::Carrot&&kind!=Crop_Kind::Potato&&kind!=Crop_Kind::Beetroot)continue;
            if(!crops.plant_world(plant,kind,world,true))return std::nullopt;
            return Harvest{plant,kind,(kind==Crop_Kind::Wheat||kind==Crop_Kind::Beetroot)?1:2,false,
                kind==Crop_Kind::Wheat?Block_Types::Wheat_Seeds:kind==Crop_Kind::Beetroot?Block_Types::Beetroot_Seeds:Block_Types::Air};
        }
        if (!empty_plot && above==Block_Types::Air &&
            Farming_Rules::can_plant(world.get_packed_light_world(plant.x,plant.y,plant.z)))
            empty_plot=plant;
    }
    if (!empty_plot) return std::nullopt;
    const glm::ivec3 pos=*empty_plot;
    const int row=(pos.x%3+pos.z%3+6)%3;
    const bool beets=(uint32_t(pos.x)*31u+uint32_t(pos.z)*17u)%12u==0u;
    constexpr std::array kinds{Crop_Kind::Wheat,Crop_Kind::Carrot,Crop_Kind::Potato,Crop_Kind::Beetroot};
    const auto selected=seeds.choose(beets?3u:unsigned(row));
    if(!selected)return std::nullopt;
    const auto kind=kinds[*selected];
    if(!crops.plant_world(pos,kind,world))return std::nullopt;
    seeds.spend(*selected);
    return Harvest{pos,kind,0,true};
}
}
