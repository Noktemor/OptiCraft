#pragma once
#include <algorithm>
#include <cstdint>
#include <random>
#include <glm/glm.hpp>
namespace Zombie_Reinforcement {
inline constexpr uint8_t unrolled=255;
inline constexpr unsigned penalty=5, tries=50, global_cap=128;
constexpr bool valid(unsigned chance) noexcept {return chance<=10||chance==unrolled;}
constexpr unsigned reduce(unsigned chance) noexcept {return chance>penalty?chance-penalty:0;}
constexpr bool passes(unsigned chance,unsigned roll) noexcept {return chance<=10&&roll<chance;}
constexpr bool eligible(int difficulty,bool survival,bool enabled,bool alive,bool credited,bool damaged) noexcept {
    return difficulty==2&&survival&&enabled&&alive&&credited&&damaged;
}
template<class Rng> uint8_t initialize(uint8_t chance,Rng& rng) {
    return chance==unrolled?uint8_t(std::uniform_int_distribution<unsigned>(0,10)(rng)):chance;
}
template<class Rng,class Accept> bool find(glm::ivec3 origin,Rng& rng,Accept&& accept) {
    std::uniform_int_distribution<int> sign(-1,1),distance(7,40);
    auto axis=[&](){return sign(rng)*distance(rng);};
    for(unsigned i=0;i<tries;++i){
        const glm::ivec3 offset{axis(),axis(),axis()};
        if(offset==glm::ivec3(0))continue;
        if(accept(origin+offset))return true;
    }
    return false;
}
}
