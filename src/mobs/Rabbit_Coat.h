#pragma once
#include <cstdint>
#include <random>
namespace Rabbit_Coat {
inline constexpr uint8_t count=6;
enum class Climate{Temperate,Cold,Dry};
inline constexpr bool valid(unsigned coat){return coat<count;}
inline constexpr const char* model(unsigned coat){
    constexpr const char* files[]={"assets/mobs/rabbit.glb","assets/mobs/rabbit_white.glb","assets/mobs/rabbit_brown.glb","assets/mobs/rabbit_black.glb","assets/mobs/rabbit_sand.glb","assets/mobs/rabbit_spotted.glb"};
    return files[valid(coat)?coat:0];
}
template<class Rng> uint8_t sample(Climate climate,Rng& rng){
    const auto roll=std::uniform_int_distribution<unsigned>(0,99)(rng);
    if(climate==Climate::Cold)return roll<80?1:5;
    if(climate==Climate::Dry)return roll<80?4:2;
    return roll<35?0:roll<70?2:roll<90?3:5;
}
template<class Rng> uint8_t inherit(uint8_t a,uint8_t b,Climate climate,Rng& rng){
    if(std::uniform_int_distribution<unsigned>(0,99)(rng)<5)return sample(climate,rng);
    const auto selected=std::uniform_int_distribution<unsigned>(0,1)(rng)?a:b;
    return valid(selected)?selected:0;
}
}
