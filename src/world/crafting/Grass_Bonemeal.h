#pragma once

#include "entities/player/Inventory.h"
#include "utils/configs/Config_World.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/crafting/Farming_Rules.h"
#include "world/generation/World_Generator.h"

#include <algorithm>
#include <array>
#include <random>

namespace Grass_Bonemeal {
using B = Block_Types;

enum class Result { Blocked, Retry, Grew };

inline B plant(Biome_Id biome, bool flower, unsigned variant) {
    using I = Biome_Id;
    constexpr std::array meadow{B::Cornflower, B::Pink_Tulip, B::Lilac,
        B::Azure_Bluet, B::White_Tulip, B::Orange_Tulip};
    constexpr std::array forest{B::Rose, B::Oxeye_Daisy, B::Dandelion, B::Lilac};
    switch (biome) {
    case I::Meadow: case I::Alpine_Meadow: case I::Cherry_Grove:
        return flower ? meadow[variant % meadow.size()] : B::Tall_Grass;
    case I::Forest: case I::Beech_Forest: case I::Birch_Forest:
        return flower ? forest[variant % forest.size()] : B::Tall_Grass;
    case I::Swamp: case I::Mangrove_Swamp: case I::Mushroom_Fields:
        return flower ? B::Blue_Orchid : B::Bog_Grass;
    case I::Jungle: case I::Temperate_Rainforest: case I::Aspen_Grove:
    case I::Taiga: case I::Snowy_Taiga: case I::Tundra:
        return B::Fern;
    default:
        return flower ? (variant % 2 ? B::Rose : B::Dandelion) : B::Tall_Grass;
    }
}

// Owner-thread interaction, not world generation. Never request neighbour chunks,
// dig through existing plants, or charge for an unsuccessful batch.
template<class Rng>
Result grow(Chunk_Manager& world, glm::ivec3 ground, Rng& rng) {
    constexpr glm::ivec3 up{0,1,0};
    constexpr std::size_t max_plants = 5;
    const auto* gen = world.world_generator();
    if (!gen || !gen->get_dimension().has_sky_light ||
        ground.y < Config::world_min_y || ground.y >= Config::world_max_y)
        return Result::Blocked;
    const auto loaded = [&](glm::ivec3 p) {
        const auto c = world.get_chunk_coords_for_world(p.x,p.y,p.z);
        return world.is_chunk_loaded(c.x,c.y,c.z);
    };
    const auto block = [&](glm::ivec3 p) { return world.get_block_world(p.x,p.y,p.z); };
    const auto open_grass = [&](glm::ivec3 p) {
        const auto q = p + up;
        return loaded(p) && loaded(q) && block(p)==B::Grass && block(q)==B::Air &&
               Farming_Rules::can_plant(world.get_packed_light_world(q.x,q.y,q.z));
    };
    if (!loaded(ground) || !loaded(ground+up)) return Result::Retry;
    if (!open_grass(ground)) return Result::Blocked;
    const auto biome = gen->surface_biome_id(ground.x,ground.z);

    std::array<glm::ivec3,12> nearby{{
        {1,0,0},{-1,0,0},{0,0,1},{0,0,-1},
        {1,0,1},{1,0,-1},{-1,0,1},{-1,0,-1},
        {2,0,0},{-2,0,0},{0,0,2},{0,0,-2}
    }};
    std::shuffle(nearby.begin(),nearby.end(),rng);
    const auto spawn = [&](glm::ivec3 pos, bool flower) {
        return world.set_plant_block_world(pos+up,plant(biome,flower,
            std::uniform_int_distribution<unsigned>(0,59)(rng)));
    };
    // One local plant at the impact point; nearby squares are mostly grass.
    if (!spawn(ground,true)) return Result::Retry;
    std::size_t planted = 1;
    for (const auto d : nearby) {
        const auto pos = ground+d;
        if (!open_grass(pos)) continue;
        if (!spawn(pos,std::uniform_int_distribution<unsigned>(0,3)(rng)==0)) break;
        if (++planted==max_plants) break;
    }
    return Result::Grew;
}

inline Result grow(Chunk_Manager& world, glm::ivec3 ground) {
    static thread_local std::mt19937 rng(std::random_device{}());
    return grow(world,ground,rng);
}

inline Result dispense(Chunk_Manager& world, glm::ivec3 ground, Item_Stack& stack) {
    if (stack.type!=B::Bone_Meal || stack.is_empty()) return Result::Blocked;
    const auto outcome = grow(world,ground);
    if (outcome==Result::Grew && --stack.count<=0) stack={};
    return outcome;
}
}
