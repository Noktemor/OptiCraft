#pragma once
#include "entities/player/Inventory.h"
#include <span>

namespace Cake_Rules {
using B=Block_Types;
constexpr uint8_t slices=7;
constexpr int food_points=2;
constexpr float saturation=.4f;

template<class Commit,class Feed>
bool slice(uint8_t eaten,bool can_eat,Commit&& commit,Feed&& feed) {
    if(!can_eat||eaten>=slices)return false;
    const auto count=uint8_t(eaten+1);
    if(!commit(count==slices?B::Air:B::Cake,count==slices?0:count))return false;
    feed(food_points,saturation);
    return true;
}

inline bool valid_grid(B result,std::span<const Item_Stack> slots) noexcept {
    if(result!=B::Cake)return true;
    unsigned milk=0;
    for(const auto& s:slots)if(s.type==B::Milk_Bucket){
        if(s.count!=1)return false;
        ++milk;
    }
    return milk==3;
}

// The grid has already matched and output was admitted. For cake, the full
// bucket is nonstackable, so its own slot has room for exactly one remainder.
inline void pay_grid(B result,std::span<Item_Stack> slots) noexcept {
    for(auto& s:slots){
        if(s.is_empty())continue;
        if(result==B::Cake&&s.type==B::Milk_Bucket)s=Item_Stack{B::Iron_Bucket,1};
        else if(--s.count==0)s={};
    }
}
}
