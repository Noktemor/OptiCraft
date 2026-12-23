#pragma once

#include "world/blocks/Block_Types.h"
#include "world/structures/Dungeon_Regions.h"
#include <cstdint>
#include <optional>
#include <utility>

namespace Rift_Shrine {
using B=Block_Types;
inline constexpr B stone_masonry=B(1168), carved_stone_masonry=B(1171), iron_grate=B(409);
inline constexpr int cell_size=512, min_x=-7,max_x=7,min_z=-7,max_z=18,min_y=-8,max_y=4;
inline constexpr int entrance_x=0,entrance_y=1,entrance_z=17;
inline constexpr int portal_x=0,portal_y=-7,portal_z=-2;
inline constexpr int lower_floor=-12,lower_min_y=lower_floor;
inline constexpr int lower_cache_x=5,lower_cache_y=-11,lower_cache_z=15;
inline constexpr int max_range=4096, max_terrain_probes=96, min_sea_rise=6, coordinate_limit=10'000'000;
struct Site { int x,y,z; }; // y is the upper terrain block, not player's feet.
struct Cell { B type; uint8_t meta=0; };
constexpr int magnitude(int n){return n<0?-n:n;}

inline std::optional<std::pair<int,int>> centre(uint32_t seed,int rx,int rz){
    const int64_t x0=int64_t(rx)*cell_size,z0=int64_t(rz)*cell_size;
    if(x0 < -coordinate_limit-2*cell_size||z0 < -coordinate_limit-2*cell_size||
       x0 > coordinate_limit+2*cell_size||z0 > coordinate_limit+2*cell_size)return {};
    const auto h=Dungeon_Regions::region_hash(seed,rx,rz,0x5253465443495445ull);
    if(h%3u==2u)return {};
    // One hydrology region covers our complete footprint and dry border.
    return std::pair{int(x0)+int((h>>7u)&1u)*256+32+int((h>>16u)%192u),
                     int(z0)+int((h>>9u)&1u)*256+32+int((h>>32u)%192u)};
}

// Exact overlay cells. Empty means leave naturally generated terrain alone;
// explicit Air excavates. Inward facings use -Z,+X,+Z,-X ordering.
constexpr std::optional<Cell> cell(int x,int y,int z){
    if(x<min_x||x>max_x||z<min_z||z>max_z||y<min_y||y>max_y)return {};
    const int ax=magnitude(x);
    if(z<=7){
        if(y==-8){
            return Cell{ax==7||z==-7||z==7?B::Deep_Stone:
                (ax<=3&&magnitude(z-portal_z)<=3)?stone_masonry:
                (ax+2*magnitude(z))%7==0?B::Mossy_Stone:B::Stone};
        }
        if(y==-3)return Cell{B::Deep_Stone};
        if(y<portal_y||y>-4)return {};
        if(z==7&&ax<=1)return Cell{B::Air}; // three-wide landing from stairs
        if(ax==7||z==-7||z==7)return Cell{
            (ax==7&&(z==-4||z==3)&&y==-5)?B::Glowstone:
            (2*ax+magnitude(z)-y)%6==0?B::Mossy_Stone:B::Deep_Stone};
        const int apx=magnitude(x-portal_x),apz=magnitude(z-portal_z);
        if(y==portal_y&&((apx==2&&apz<=1)||(apz==2&&apx<=1))){
            const bool filled=(apx==2&&apz==0)||(apz==2&&apx==0);
            const uint8_t inward=apx==2?(x<portal_x?1:3):(z<portal_z?2:0);
            return Cell{filled?B::End_Portal_Frame_Filled:B::End_Portal_Frame,inward};
        }
        if(y==-7&&ax==5&&(z==-5||z==4))return Cell{B::Mossy_Stone};
        return Cell{B::Air};
    }
    if(z>=8&&z<=14){
        const int tread=z-15; // -7 at chamber door; -1 at the outdoor landing.
        if(ax==2&&y>=tread-1&&y<=0)return Cell{(z%3==0&&y==0)?B::Mossy_Stone:B::Deep_Stone};
        if(ax>1)return {};
        if(y==tread-1)return Cell{B::Deep_Stone};
        if(y==tread)return Cell{B::Stone_Stairs,2}; // high half toward +Z (outdoors).
        if(y>tread&&y<=2)return Cell{B::Air};
        return {};
    }
    if(ax>2)return {};
    if(z==15&&ax<=1&&y==-1)return Cell{B::Deep_Stone};
    if(y==0)return z==15&&ax<=1?Cell{B::Stone_Stairs,2}:Cell{B::Stone};
    if(z==15&&ax==2&&y>=1&&y<=3)return Cell{y==2?B::Glowstone:B::Mossy_Stone};
    if(z==15&&y==4)return Cell{ax==0?carved_stone_masonry:B::Deep_Stone};
    if(y>=1&&y<=3)return Cell{B::Air};
    return {};
}
// The new plan stays inside the original X/Z footprint. No edits can
// reach the exterior approach, landmark coordinate, portal or its facing.
// The old variant still executes cell() unchanged, including its iteration order.
constexpr std::optional<Cell> lower_cell(int x,int y,int z){
    if(x<min_x||x>max_x||z<3||z>17||y<lower_min_y||y>-7)return {};
    const int ax=magnitude(x);
    if(ax>=2&&ax<=5&&z>=4&&z<=6){
        const int tread=-6-ax;
        if(y==tread-1)return Cell{B::Deep_Stone};
        if(y==tread)return Cell{B::Stone_Stairs,x>0?Block_Meta::facing_west:Block_Meta::facing_east};
        if(y>tread)return Cell{B::Air};
    }
    // Low parapets at both exposed sides of each descent. The old path
    // through the middle stays clear. The landing joins its branch below.
    if(ax>=2&&ax<=5&&z==3&&y>=-7)return Cell{stone_masonry};
    if(ax>=2&&ax<=3&&(z==3||z==7)&&y>=-6-ax-1)return Cell{B::Deep_Stone};
    if(ax>=4&&ax<=5&&z==3&&y>=-6-ax-1)return Cell{B::Deep_Stone};
    if(y>-8)return {};

    const bool terminal=z>=4&&z<=6&&ax>=6;
    const bool corridor=z>=7&&z<=8&&ax>=3;
    const bool halls=z>=9&&z<=17;
    if(!terminal&&!corridor&&!halls)return {};
    if(y==lower_floor){
        if(halls&&ax<7&&z<17){
            // The west room's chart marks and the east room's blue-green
            // drainage stripe are just solid inlays, not hazards or switches.
            if(x<0&&(z==10||z==16)&&ax>=2&&ax<=5)return Cell{carved_stone_masonry};
            if(x>0&&ax==4&&z>=11&&z<=16)return Cell{B::Dark_Prismarine};
            if(x==0&&z>=12&&z<=14)return Cell{carved_stone_masonry};
        }
        return Cell{B::Deep_Stone};
    }
    if(y==-8){
        // The former hall's intact floor remains byte-identical where it
        // doubles as the ceiling. Fixtures in the new roof are further back.
        if(const auto old=cell(x,y,z))return old;
        return Cell{(ax==4&&(z==10||z==15))?B::Glowstone:B::Deep_Stone};
    }
    if(terminal){
        if(ax==7||z==4)return Cell{B::Deep_Stone};
        return Cell{B::Air};
    }
    if(corridor){
        if(ax==3||ax==7)return Cell{B::Deep_Stone};
        return Cell{B::Air};
    }
    const bool crosspass=ax==0&&z>=12&&z<=14;
    const bool mouth=z==9&&ax>=4&&ax<=6;
    if(!crosspass&&!mouth&&(ax==7||ax==0||z==9||z==17))
        return Cell{(z==17&&y==-10&&ax==3)?carved_stone_masonry:B::Deep_Stone};
    if(x==lower_cache_x&&y==lower_cache_y&&z==lower_cache_z)return Cell{B::Chest};
    // West: solid spruce crates in the chart room; east: an inspection niche and
    // short broken grilles against the back, clear of both routes.
    if(x==-2&&y==-11&&(z==10||z==16))return Cell{B::Spruce_Planks};
    if(x==2&&y==-11&&z==16)return Cell{iron_grate};
    if(x==3&&y==-11&&z==16)return Cell{iron_grate};
    return Cell{B::Air};
}
constexpr std::optional<Cell> room_cell(int x,int y,int z,bool lower){
    if(lower)if(const auto extra=lower_cell(x,y,z))return extra;
    return cell(x,y,z);
}
} // namespace Rift_Shrine
