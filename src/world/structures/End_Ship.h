#pragma once

#include "world/structures/End_City.h"

namespace End_Ship {
using End_City::Site;
using End_City::Voxel;
using Block=Block_Types;
inline constexpr int min_u=21,max_u=39,min_v=-2,max_v=6,keel=10,roof=23;
inline constexpr unsigned hold_kind=5,medicine_kind=6;

inline bool candidate(uint32_t seed,const Site& city){
    using namespace End_City;
    const int cx=Dungeon_Regions::floor_div(city.x,cell),cz=Dungeon_Regions::floor_div(city.z,cell);
    if(Dungeon_Regions::region_hash(seed,cx,cz,0x464c4f4154494e47ull)%3u==0u)return false;
    for(int u:{min_u,max_u})for(int v:{min_v,max_v}){
        const auto p=world(city,u,v);
        // Independent generation in each cell, with a buffer between ships.
        if(Dungeon_Regions::floor_div(p.x-2,cell)!=cx||Dungeon_Regions::floor_div(p.x+2,cell)!=cx||
           Dungeon_Regions::floor_div(p.z-2,cell)!=cz||Dungeon_Regions::floor_div(p.z+2,cell)!=cz)return false;
    }
    return true;
}

inline unsigned cache_kind(int u,int y,int v){
    if(u==35&&y==12&&v==2)return hold_kind;
    if(u==23&&y==16&&v==1)return medicine_kind;
    return 0;
}
inline unsigned cache_kind(int u,int v){
    if(u==35&&v==2)return hold_kind;
    if(u==23&&v==1)return medicine_kind;
    return 0;
}

template<class Clear>
bool validate(const Site& city,Clear&& clear){
    for(int u=min_u;u<=max_u;++u)for(int v=min_v;v<=max_v;++v){
        const auto p=End_City::world(city,u,v);
        if(!clear(p.x,city.y+keel,p.z))return false;
    }
    return true;
}

inline std::optional<Voxel> voxel(const Site& city,int u,int y,int v){
    using B=Block;
    const int a=std::abs(v-2);
    if(u<min_u||u>max_u||y<keel||y>roof)return {};
    const int width=u==21||u>=38?1:u==22||u==37?2:u==23||u==36?3:4;
    const auto box=[](B b){return Voxel{b};};
    const auto face=[&](B b,unsigned dir){return Voxel{b,End_City::facing(city,dir)};};
    if(a>width)return {};
    if(y==keel&&u>=24&&u<=36&&a<=1)return box(B::Purpur_Pillar);
    if(y==11&&u>=22&&u<=37&&a<=std::max(1,width-1))return box(B::End_Stone_Bricks);
    if(y>=12&&y<=14&&(a==width||(u==22||u==37))){
        return box(y==13&&a==width&&u%4==0?End_City::glass_pane:B::Purpur_Block);
    }
    if(u>=26&&u<=29&&v==2&&y==41-u)return face(B::Purpur_Stairs,Block_Meta::facing_west);
    // Four-step hatch with a full block of horizontal headroom on both approaches.
    if(y==15&&!(u>=26&&u<=29&&v==2))return box(B::Purpur_Block);
    if(y==16&&(a==width||u==21||u==39))return box(B::Purpur_Slab);
    if(const auto kind=cache_kind(u,y,v))return face(B::Chest,kind==hold_kind?Block_Meta::facing_west:Block_Meta::facing_east);
    if(u==23&&v==3&&y==16)return box(B::Alchemy_Station);
    if(y==12&&u==34&&(v==1||v==3))return box(End_City::end_rod);
    if(y==16&&u==37&&v==2)return box(End_City::end_rod);
    // Raised quarterdeck with a full-width entry, and a square mast with a lit cap.
    if(y>=16&&y<=18&&u>=22&&u<=24&&((u==22&&v==2)||(u==24&&a==3)))return box(B::Purpur_Pillar);
    if(y==19&&u>=22&&u<=24&&a<=std::min(width,3))return box(B::Purpur_Block);
    if(u==32&&v==2&&y>=16&&y<=22)return box(B::Purpur_Pillar);
    if(u==32&&y==21&&a<=2)return box(B::Purpur_Slab);
    if(u==32&&v==2&&y==roof)return box(End_City::end_rod);
    return {};
}
}
