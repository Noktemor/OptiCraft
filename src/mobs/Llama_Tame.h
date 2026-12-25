#pragma once
#include <algorithm>
#include <cstdint>
#include <random>
#include "world/crafting/Hay_Bale.h"
#include "mobs/Pet_Rules.h"

namespace Llama_Tame {
inline constexpr bool valid_capacity(size_t n) noexcept {return n>=3&&n<=15&&n%3==0;}
inline constexpr bool valid_strength(unsigned n) noexcept {return n>=1&&n<=5;}
template<class Rng> uint8_t sample_strength(Rng& rng){
    const unsigned ceiling=std::uniform_int_distribution<unsigned>(1,100)(rng)<=4?5:3;
    return uint8_t(std::uniform_int_distribution<unsigned>(1,ceiling)(rng));
}
template<class Rng> uint8_t inherit_strength(unsigned a,unsigned b,Rng& rng){
    const auto cap=std::clamp(std::max(a,b),1u,5u);
    const auto base=std::uniform_int_distribution<unsigned>(1,cap)(rng);
    return uint8_t(std::min(5u,base+(std::uniform_int_distribution<unsigned>(1,100)(rng)<=3)));
}
enum class Trial { Waiting, Tamed, Buck };
struct State {
    uint8_t temper=0;
    float elapsed=0;
    bool buck=false;
    void begin() noexcept { elapsed=0; buck=false; }
    void raise(unsigned amount) noexcept { temper=uint8_t(std::min(100u,unsigned(temper)+amount)); }
    template<class Roll> Trial step(float dt,Roll&& roll) {
        if(buck)return Trial::Buck;
        elapsed+=dt;
        if(elapsed<1.25f)return Trial::Waiting;
        if(unsigned(roll())<temper){temper=100;return Trial::Tamed;}
        raise(5);buck=true;return Trial::Buck;
    }
};
inline bool food(Block_Types item) noexcept {return item==Block_Types::Wheat||item==Hay_Bale::block;}
inline bool feed(State& state,Pets::State& pet,float& hp,float max_hp,Block_Types item) noexcept {
    if(!food(item))return false;
    const bool hay=item==Hay_Bale::block;
    const bool heal=hp<max_hp,baby=pet.baby!=0,temper=!pet.tamed&&state.temper<100;
    const bool breed=hay&&pet.tamed&&pet.can_breed();
    if(!heal&&!baby&&!temper&&!breed)return false;
    if(heal)hp=std::min(max_hp,hp+(hay?10.f:2.f));
    if(baby)pet.baby=std::max(1u,pet.baby> (hay?1800u:200u)?pet.baby-(hay?1800u:200u):1u);
    if(temper)state.raise(hay?6:3);
    if(breed)pet.love=Pets::love_ticks;
    return true;
}
}
