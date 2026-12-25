#pragma once
#include <cstdint>
#include <random>
namespace Equine_Coat {
inline constexpr uint8_t base_count=7, marking_count=5,count=base_count*marking_count;
inline constexpr bool valid(unsigned id){return id<count;}
inline constexpr uint8_t base(uint8_t id){return valid(id)?id%base_count:0;}
inline constexpr uint8_t marking(uint8_t id){return valid(id)?id/base_count:0;}
inline constexpr uint8_t variant(uint8_t color,uint8_t mark){return color<base_count&&mark<marking_count?uint8_t(color+base_count*mark):0;}
inline constexpr const char* model(unsigned coat){
    constexpr const char* files[]={"assets/mobs/horse.glb","assets/mobs/horse_cream.glb","assets/mobs/horse_white.glb","assets/mobs/horse_black.glb","assets/mobs/horse_gray.glb","assets/mobs/horse_dark_brown.glb","assets/mobs/horse_bay.glb","assets/mobs/horse_chestnut_solid.glb","assets/mobs/horse_cream_solid.glb","assets/mobs/horse_white_solid.glb","assets/mobs/horse_black_solid.glb","assets/mobs/horse_gray_solid.glb","assets/mobs/horse_dark_brown_solid.glb","assets/mobs/horse_bay_solid.glb","assets/mobs/horse_chestnut_socks.glb","assets/mobs/horse_cream_socks.glb","assets/mobs/horse_white_socks.glb","assets/mobs/horse_black_socks.glb","assets/mobs/horse_gray_socks.glb","assets/mobs/horse_dark_brown_socks.glb","assets/mobs/horse_bay_socks.glb","assets/mobs/horse_chestnut_piebald.glb","assets/mobs/horse_cream_piebald.glb","assets/mobs/horse_white_piebald.glb","assets/mobs/horse_black_piebald.glb","assets/mobs/horse_gray_piebald.glb","assets/mobs/horse_dark_brown_piebald.glb","assets/mobs/horse_bay_piebald.glb","assets/mobs/horse_chestnut_dappled.glb","assets/mobs/horse_cream_dappled.glb","assets/mobs/horse_white_dappled.glb","assets/mobs/horse_black_dappled.glb","assets/mobs/horse_gray_dappled.glb","assets/mobs/horse_dark_brown_dappled.glb","assets/mobs/horse_bay_dappled.glb"};
    return files[valid(coat)?coat:0];
}
template<class Rng> uint8_t sample(Rng& rng){
    return variant(uint8_t(std::uniform_int_distribution<unsigned>(0,base_count-1)(rng)),
                   uint8_t(std::uniform_int_distribution<unsigned>(0,marking_count-1)(rng)));
}
template<class Rng> uint8_t inherit(uint8_t a,uint8_t b,Rng& rng){
    const auto combine=[&](unsigned x,unsigned y,unsigned n){
        const unsigned roll=std::uniform_int_distribution<unsigned>(0,8)(rng);
        return uint8_t(roll<4?x:roll<8?y:std::uniform_int_distribution<unsigned>(0,n-1)(rng));
    };
    const auto color=combine(base(a),base(b),base_count);
    const auto mark=combine(marking(a),marking(b),marking_count);
    return variant(color,mark);
}
}
