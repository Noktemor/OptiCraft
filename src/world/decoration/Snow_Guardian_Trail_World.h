#pragma once

#include "world/decoration/Snow_Guardian_Trail.h"
#include "world/chunks/Chunk_Manager.h"
#include <new>
#include <utility>

namespace Snow_Guardian_Trail {
inline constexpr auto snow_layer=static_cast<Block_Types>(414); // existing Snow Layer registry ID

// Simulation-owner path only. This neither samples procedural block fallback
// nor requests a missing chunk. Foot and support may be in different sections.
inline bool leave(Chunk_Manager& world,glm::vec3 before,glm::vec3 after){
    const auto target=step(before,after);
    if(!target)return false;
    const auto* generator=world.world_generator();
    if(!generator||!allowed_dimension(generator->get_dimension_id()))return false;

    const auto& read=std::as_const(world);
    const auto resident=[&](glm::ivec3 p)->std::optional<Block_Types>{
        if(p.y<Config::world_min_y||p.y>Config::world_max_y)return {};
        const auto section=read.get_chunk_coords_for_world(p.x,p.y,p.z);
        const auto* chunk=read.get_chunk(section.x,section.y,section.z);
        if(!chunk)return {};
        const auto local=p-section*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
        return chunk->get_block(local.x,local.y,local.z);
    };
    try {
        return try_place(*target,snow_layer,resident,[&](glm::ivec3 p,Block_Types layer){
            // Block light (not sky light): daylight and open snowfields still work.
            if(!ambient_ok(read.get_light_world(p.x,p.y,p.z))||
               !allowed_biome(generator->surface_biome_id(p.x,p.z)))return false;
            // The ordinary edit path owns lighting, meshes, fluids and persistence.
            return world.set_block_world(p.x,p.y,p.z,layer);
        });
    } catch(const std::bad_alloc&) {
        return false; // Optional trail never interrupts a guardian's simulation.
    }
}
}
