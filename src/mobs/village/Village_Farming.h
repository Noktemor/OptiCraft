#pragma once

#include "world/crafting/Crop_Manager.h"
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
};

// Один сбор или посадка за рабочий интервал. Не создаём чанки и не обходим весь мир.
inline std::optional<Harvest> work_once(Chunk_Manager& world,Crop_Manager& crops,glm::ivec3 workstation) {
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
            if(kind==Crop_Kind::Cocoa||Crop_Manager::fruit_of(kind)!=Block_Types::Air)continue;
            if (!world.set_block_world(plant.x,plant.y,plant.z,Crop_Manager::crop_block(kind,0)))
                return std::nullopt;
            crops.plant(plant,kind);
            return Harvest{plant,kind,(kind==Crop_Kind::Wheat||kind==Crop_Kind::Beetroot)?1:2,false};
        }
        if (!empty_plot && above==Block_Types::Air &&
            Farming_Rules::can_plant(world.get_packed_light_world(plant.x,plant.y,plant.z)))
            empty_plot=plant;
    }
    if (!empty_plot) return std::nullopt;
    const glm::ivec3 pos=*empty_plot;
    const int row=(pos.x%3+pos.z%3+6)%3;
    const bool beets=(uint32_t(pos.x)*31u+uint32_t(pos.z)*17u)%12u==0u;
    const Crop_Kind kind=beets?Crop_Kind::Beetroot:
        row==0?Crop_Kind::Wheat:row==1?Crop_Kind::Carrot:Crop_Kind::Potato;
    if (!world.set_block_world(pos.x,pos.y,pos.z,Crop_Manager::crop_block(kind,0)))
        return std::nullopt;
    crops.plant(pos,kind);
    return Harvest{pos,kind,0,true};
}
}
