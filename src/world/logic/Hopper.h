#pragma once
#include "world/blocks/Block_Entity.h"
#include "world/crafting/Smelting.h"
#include <algorithm>

namespace Hopper {
// Metadata 0 is down, also the legacy default. 1..4 are horizontal outputs.
inline uint8_t direction(glm::ivec3 d) {
    if(d.x==1)return 1;
    if(d.x==-1)return 2;
    if(d.z==1)return 3;
    if(d.z==-1)return 4;
    return 0;
}
inline glm::ivec3 offset(uint8_t meta) {
    switch(meta&7u){case 1:return {1,0,0};case 2:return {-1,0,0};case 3:return {0,0,1};case 4:return {0,0,-1};default:return {0,-1,0};}
}
inline bool storage(Block_Entity_Type t) {return t==Block_Entity_Type::Chest||t==Block_Entity_Type::Hopper||t==Block_Entity_Type::Copper_Dispenser||t==Block_Entity_Type::Copper_Dropper;}
inline bool same(const Item_Stack& a,const Item_Stack& b) {
    return a.type==b.type&&a.damage==b.damage&&a.custom_name==b.custom_name&&
        a.enchant_durability==b.enchant_durability&&a.enchant_efficiency==b.enchant_efficiency&&
        a.enchant_fortune==b.enchant_fortune&&a.enchant_sharpness==b.enchant_sharpness&&
        a.enchant_protection==b.enchant_protection&&a.enchant_looting==b.enchant_looting&&
        a.enchant_feather_falling==b.enchant_feather_falling;
}
inline bool insert_one(Item_Stack& source,Block_Entity& dst,size_t begin,size_t end) {
    if(source.is_empty())return false;
    end=std::min(end,dst.slots.size());
    for(int pass=0;pass<2;++pass)for(size_t i=begin;i<end;++i){
        auto& s=dst.slots[i]; if(&s==&source)continue;
        if(pass==0){if(s.is_empty()||!same(s,source)||s.count>=max_stack_for(s.type))continue;++s.count;}
        else {if(!s.is_empty())continue;s=source;s.count=1;}
        if(--source.count<=0)source={};
        return true;
    }
    return false;
}
// Insert as much as possible without losing per-stack metadata.
inline int insert_stack(Item_Stack& source,Block_Entity& dst) {
    if(source.is_empty())return 0;
    const int before=source.count;
    for(int pass=0;pass<2;++pass)for(auto& s:dst.slots){
        if(source.is_empty())return before;
        if(&s==&source)continue;
        if(pass==0){if(s.is_empty()||!same(s,source))continue;}
        else if(!s.is_empty())continue;
        const int count=std::min(source.count,max_stack_for(source.type)-(s.is_empty()?0:s.count));
        if(count<=0)continue;
        if(s.is_empty()){s=source;s.count=count;}else s.count+=count;
        source.count-=count;if(source.count<=0)source={};
    }
    return before-source.count;
}
inline bool push(Block_Entity& src,Block_Entity& dst,bool from_above,const Smelting_Registry& recipes) {
    if(&src==&dst||src.type!=Block_Entity_Type::Hopper)return false;
    for(auto& s:src.slots){
        if(s.is_empty())continue;
        if(storage(dst.type)){if(insert_one(s,dst,0,dst.slots.size()))return true;}
        else if(dst.type==Block_Entity_Type::Furnace){
            if(from_above&&recipes.find(s.type)&&insert_one(s,dst,0,1))return true;
            if(!from_above&&recipes.get_fuel_time(s.type)>0.f&&insert_one(s,dst,1,2))return true;
        }
    }return false;
}
inline bool pull(Block_Entity& src,Block_Entity& dst) {
    if(&src==&dst||dst.type!=Block_Entity_Type::Hopper)return false;
    if(storage(src.type)){for(auto& s:src.slots)if(insert_one(s,dst,0,dst.slots.size()))return true;}
    else if(src.type==Block_Entity_Type::Furnace&&src.slots.size()>=3)return insert_one(src.slots[2],dst,0,dst.slots.size());
    return false;
}
}
