#pragma once

#include "world/blocks/Block_Types.h"
#include "world/structures/Dungeon_Regions.h"
#include <algorithm>
#include <cstdint>
#include <optional>

namespace End_City {
inline constexpr int cell=160, reach=16, min_u=-10, max_u=15, min_v=-5, max_v=6, top=20;
// Existing asset slots (the registry has not assigned enum labels to these).
inline constexpr auto glass_pane=static_cast<Block_Types>(410),end_rod=static_cast<Block_Types>(423);
struct Point { int x,z; };
struct Site { int x,z,y; unsigned turn; };
struct Voxel { Block_Types type; uint8_t meta=0; };
inline Point rotate(int u,int v,unsigned turn) {
    switch(turn&3u){case 1:return {-v,u};case 2:return {-u,-v};case 3:return {v,-u};default:return {u,v};}
}
inline Point world(const Site& s,int u,int v){
    const auto p=rotate(u,v,s.turn);return {s.x+p.x,s.z+p.z};
}
inline Point local(const Site& s,int x,int z){return rotate(x-s.x,z-s.z,4u-s.turn);}
inline uint8_t facing(const Site& s,unsigned dir){return uint8_t((dir+s.turn)&3u);}

inline std::optional<Site> anchor(uint32_t seed,int cx,int cz) {
    const int64_t xx=int64_t(cx)*cell,zz=int64_t(cz)*cell;
    if(xx<INT32_MIN+4096||zz<INT32_MIN+4096||xx>INT32_MAX-4096||zz>INT32_MAX-4096)return {};
    const uint64_t h=Dungeon_Regions::region_hash(seed,cx,cz,0x454e444349545933ull);
    // A bounded, separated layout per grid cell. Reject void and every prior
    // Rift footprint rather than replacing another naturally generated site.
    if(h%7u==0u)return {};
    Site s{int(xx)+30+int((h>>7)%100u),int(zz)+30+int((h>>23)%100u),0,unsigned((h>>55)&3u)};
    if(double(s.x)*s.x+double(s.z)*s.z<1030.*1030.)return {};
    return s;
}

template<class Surface>
std::optional<Site> validate(Site s,Surface&& surface) {
    int lo=120,hi=0;
    for(const Point p: {Point{0,0},{-8,2},{12,2},{-4,-4},{4,4},{15,5},{15,-1}}) {
        const auto q=world(s,p.x,p.z);const int y=surface(q.x,q.z);
        if(y<56||y>78)return {};
        lo=std::min(lo,y);hi=std::max(hi,y);
    }
    for(int v=min_v;v<=max_v;++v)for(int u=min_u;u<=max_u;++u){
        const auto q=world(s,u,v);const int y=surface(q.x,q.z);
        if(y<56||y>78)return {};
        lo=std::min(lo,y);hi=std::max(hi,y);
    }
    if(hi-lo>5)return {};
    s.y=hi;return s;
}

inline std::optional<Voxel> voxel(const Site& s,int u,int y,int v) {
    using B=Block_Types;
    const auto abs=[](int n){return n<0?-n:n;};
    const bool tower=abs(u)<=4&&abs(v)<=4;
    const bool wing=abs(u-12)<=3&&abs(v-2)<=3;
    const auto box=[](B b){return Voxel{b};};
    const auto face=[&](B b,unsigned dir){return Voxel{b,facing(s,dir)};};
    if(u>=-10&&u<=-5&&abs(v-2)<=1){
        // A shallow approach below the threshold, with a flat last tread.
        const int step=u==-10?-3:std::min(0,u+7);
        if(y>=-6&&y<step)return box(B::End_Stone_Bricks);
        if(y==step)return u>=-9&&u<=-7
            ? face(B::Purpur_Stairs,Block_Meta::facing_east):box(B::Purpur_Block);
        if(y>step&&y<=2)return box(B::Air);
    }
    if(u>=4&&u<=9&&v>=0&&v<=4){
        if(y==6)return box(B::Purpur_Block);
        if(y==7&&(v==0||v==4)&&u>4&&u<9)return box(B::Purpur_Slab);
        if(y>=7&&y<=9&&v>0&&v<4)return box(B::Air);
    }
    if(tower){
        if(y>=-6&&y<=0)return box(B::End_Stone_Bricks);
        if((y>=1&&y<=3&&u==-4&&abs(v-2)<=1))return box(B::Air);
        // Continuous switchback, including easy turns and an open roof hatch.
        if(v==2&&u>=-3&&u<=2&&y==u+4)return face(B::Purpur_Stairs,Block_Meta::facing_east);
        if(u==3&&v==2&&y==6)return box(B::Purpur_Block);
        if(u==3&&v>=-1&&v<=1&&y==8-v)return face(B::Purpur_Stairs,Block_Meta::facing_north);
        if(u==3&&v==-2&&y==9)return box(B::Purpur_Block);
        if(v==-2&&u>=-2&&u<=2&&y==12-u)return face(B::Purpur_Stairs,Block_Meta::facing_west);
        if(u==-3&&v==-2&&y==14)return box(B::Purpur_Block);
        if(u==-3&&v>=-1&&v<=1&&y==16+v)return face(B::Purpur_Stairs,Block_Meta::facing_south);
        if(y==17&&!(u==-3&&v>=-1&&v<=1))return box(B::Purpur_Block);
        if(y==18&&(abs(u)==4||abs(v)==4))return box((u%2==0&&v%2==0)?B::Purpur_Pillar:B::Purpur_Slab);
        if(y>=19&&y<=20&&abs(u)==4&&abs(v)==4)return box(y==20?end_rod:B::Purpur_Pillar);
        if(y>=1&&y<=16&&(abs(u)==4||abs(v)==4)){
            if(abs(u)==4&&abs(v)==4)return box(B::Purpur_Pillar);
            if((y==4||y==5||y==11||y==12)&&((v==0&&abs(u)==4)||(u==0&&abs(v)==4)))return box(glass_pane);
            return box(y==6||y==13?B::Purpur_Block:B::End_Stone_Bricks);
        }
        if((v==3&&u==0&&y==1)||(v==-1&&u==-2&&y==18))return box(end_rod);
    }
    if(wing){
        if(y>=-6&&y<=5&&abs(u-12)==3&&abs(v-2)==3)return box(y<0?B::End_Stone_Bricks:B::Purpur_Pillar);
        if(y==6||y==12)return box(B::Purpur_Block);
        if(y==13&&(abs(u-12)==3||abs(v-2)==3))return box(B::Purpur_Slab);
        if(y>=7&&y<=11&&(abs(u-12)==3||abs(v-2)==3)){
            if(abs(u-12)==3&&abs(v-2)==3)return box(B::Purpur_Pillar);
            if((y==8||y==9)&&((v==2&&u==15)||(u==12&&abs(v-2)==3)))return box(glass_pane);
            return box(y==11?B::Purpur_Block:B::End_Stone_Bricks);
        }
        if(y==7&&u==14&&(v==1||v==3))return face(B::Chest,Block_Meta::facing_west);
        if(y==7&&u==14&&v==2)return box(end_rod);
    }
    return std::nullopt;
}
}
