#pragma once
#include "world/generation/World_Generator.h"
#include "world/decoration/Precipitation_Type.h"
namespace Precipitation_Climate {
inline constexpr Kind classify(Biome_Id b) noexcept{
    switch(b){
        case Biome_Id::Tundra:case Biome_Id::Ice_Fields:case Biome_Id::Snowy_Taiga:return Kind::Snow;
        case Biome_Id::Cold_Desert:case Biome_Id::Desert:case Biome_Id::Stone_Desert:case Biome_Id::Badlands:return Kind::None;
        default:return Kind::Rain;
    }
}
inline Kind at(const World_Generator* generator,glm::ivec3 p){
    const auto biome=generator?generator->try_biome_id(p.x,p.y,p.z):std::optional<Biome_Id>{};
    return biome?classify(*biome):Kind::None;
}
template<class World> bool liquid_exposed(World& world,glm::ivec3 p){
    return at(world.world_generator(),p)==Kind::Rain&&world.precipitation_open_column(p);
}
}
