#pragma once
#include "world/generation/World_Generator.h"
#include <cmath>
#include <optional>

namespace Snow_Guardian_Trail {

// This only proposes a new footprint. Occupancy and support are rechecked by
// the owner immediately before publication; calling once per update is enough.
inline std::optional<glm::ivec3> step(glm::vec3 before,glm::vec3 after) noexcept{
    constexpr double bound=8'000'000.0;
    auto sane=[&](glm::vec3 p){
        return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&
            std::abs(double(p.x))<=bound&&std::abs(double(p.z))<=bound&&
            p.y>=Config::world_min_y&&p.y<=Config::world_max_y+.08;
    };
    if(!sane(before)||!sane(after))return {};
    const double dx=double(after.x)-before.x,dz=double(after.z)-before.z;
    if(dx*dx+dz*dz>1.0)return {};
    const double y=std::round(double(after.y));
    if(std::abs(double(after.y)-y)>.08||y<=Config::world_min_y||y>Config::world_max_y)return {};
    const glm::ivec3 p(int(std::floor(after.x)),int(y),int(std::floor(after.z)));
    if(p.x==std::floor(before.x)&&p.z==std::floor(before.z))return {};
    return p;
}

inline bool support(Block_Types t){
    if(t==Block_Types::Air||t==Block_Types::Ice||shared_chest_block(t))return false;
    const auto id=static_cast<Block_ID>(t);
    if(!Block_Registry::get_instance().is_known(id))return false;
    const auto& p=get_block_props(t);
    return !p.is_item&&p.is_solid&&!p.is_transparent&&p.mesh_type==Block_Mesh_Type::Solid&&
        p.mesh_style==Block_Mesh_Style::Block&&p.shape==Block_Shape::None&&p.state==Block_State::Solid;
}

inline constexpr bool allowed_biome(Biome_Id b) noexcept{
    switch(b){
        case Biome_Id::Ocean:case Biome_Id::Shallow_Water:case Biome_Id::Beach:
        case Biome_Id::Plains:case Biome_Id::Forest:case Biome_Id::Birch_Forest:
        case Biome_Id::Taiga:case Biome_Id::Steppe:case Biome_Id::Tundra:
        case Biome_Id::Ice_Fields:case Biome_Id::Mountains:case Biome_Id::High_Mountains:
        case Biome_Id::Plateau:case Biome_Id::Slime:case Biome_Id::Sky:
        case Biome_Id::Underground:case Biome_Id::Deep_Underground:case Biome_Id::Flooded_Underground:
        case Biome_Id::Temperate_Rainforest:case Biome_Id::Swamp:
        case Biome_Id::Cherry_Grove:case Biome_Id::Beech_Forest:case Biome_Id::Aspen_Grove:
        case Biome_Id::Meadow:case Biome_Id::Shrubland:case Biome_Id::Cold_Desert:
        case Biome_Id::Snowy_Taiga:case Biome_Id::Alpine_Meadow:case Biome_Id::Cold_Ocean:
        case Biome_Id::Mushroom_Fields:return true;
        default:return false;
    }
}
inline constexpr bool allowed_dimension(Dimension_Id d) noexcept{
    return d==Dimension_Id::Overworld||d==Dimension_Id::Superflat||
        d==Dimension_Id::Single_Biome||d==Dimension_Id::Single_Islands;
}
inline constexpr bool ambient_ok(uint8_t block_light) noexcept{return block_light<12;}

template<class Reader,class Commit>
bool try_place(glm::ivec3 target,Block_Types snow,Reader&& resident,Commit&& commit){
    if(target.y<=Config::world_min_y||target.y>Config::world_max_y)return false;
    if(resident(target)!=Block_Types::Air)return false;
    auto floor=resident(target-glm::ivec3(0,1,0));
    return floor&&support(*floor)&&commit(target,snow);
}
}
