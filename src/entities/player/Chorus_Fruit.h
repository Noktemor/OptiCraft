#pragma once

#include "entities/player/Player.h"
#include "world/chunks/Chunk_Manager.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <random>

namespace Chorus_Fruit {
inline bool resident(const Chunk_Manager& world,int x,int y,int z) {
    if(y<Config::world_min_y||y>Config::world_max_y)return false;
    const auto key=world.get_chunk_coords_for_world(x,y,z);
    return world.is_chunk_loaded(key.x,key.y,key.z);
}

template<class Offset>
bool try_relocate(Player& player,const Chunk_Manager& world,Offset&& offset) {
    if(player.is_riding())return false;
    const auto origin=player.get_position();
    const auto cell=glm::ivec3(glm::floor(origin));
    using B=Block_Types;
    for(int attempt=0;attempt<16;++attempt){
        const auto d=offset();
        const int x=cell.x+d.x,z=cell.z+d.z;
        if(x==cell.x&&z==cell.z)continue;
        const int first=std::min(cell.y+d.y,Config::world_max_y-2);
        const int bottom=std::max(cell.y-8,Config::world_min_y+1);
        for(int y=first;y>=bottom;--y){
            if(!resident(world,x,y-1,z)||!resident(world,x,y,z)||!resident(world,x,y+1,z))break;
            const auto floor=world.get_block_world(x,y-1,z);
            const auto& props=get_block_props(floor);
            if(floor==B::Air)continue;
            if(!props.is_solid||props.shape!=Block_Shape::None||floor==B::Cactus)break;
            if(world.get_block_world(x,y,z)!=B::Air||world.get_block_world(x,y+1,z)!=B::Air)break;
            const glm::vec3 destination{x+.5f,float(y),z+.5f};
            if(player.check_collision(destination,world))break;
            player.set_position(destination);
            player.reset_velocity();
            player.reset_fall_tracking();
            return true;
        }
    }
    return false;
}

inline bool try_relocate(Player& player,const Chunk_Manager& world) {
    static thread_local std::mt19937 rng(static_cast<unsigned>(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::uniform_int_distribution<int> d(-8,8);
    return try_relocate(player,world,[&]{return glm::ivec3{d(rng),d(rng),d(rng)};});
}
}
