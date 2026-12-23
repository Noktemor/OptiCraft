#pragma once
// Deterministic fortress / ruined bastion / ossuary plans in the Nether.
// No mutable RNG, no chunk pointer, no load-order dependence. A pure voxel
// function is clipped by the shared Generation_Overlay finalization stage.
#include "world/blocks/Block_Types.h"
#include "world/structures/Dungeon_Regions.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>

namespace Nether_Structures {
inline constexpr int cell_size=448;
inline constexpr int inset=96;
inline constexpr int half_extent=34;
inline constexpr int max_height=28;

enum class Kind : uint8_t { Citadel, Bastion, Ossuary, Waystation };
struct Site {int x=0,y=0,z=0;uint32_t layout_seed=0;Kind kind=Kind::Citadel;};
inline int floor_div(int x,int d){return Dungeon_Regions::floor_div(x,d);}
inline uint64_t hash(uint32_t seed,int cx,int cz,uint64_t salt){return Dungeon_Regions::region_hash(seed,cx,cz,salt);}
inline std::optional<Site> site(uint32_t seed,int cx,int cz, bool waystation=false){
    // One potential location per cell, with enough margins to avoid overlap.
    const auto selector=hash(seed,cx,cz,0x4e45544852454701ull)%100u;
    if(waystation?(selector<68u||selector>=94u):(selector>=68u))return std::nullopt;
    const int64_t ox=int64_t(cx)*cell_size,oz=int64_t(cz)*cell_size;
    if(ox<std::numeric_limits<int>::min()+1024||oz<std::numeric_limits<int>::min()+1024||
       ox>std::numeric_limits<int>::max()-1024||oz>std::numeric_limits<int>::max()-1024)return std::nullopt;
    constexpr int span=cell_size-2*inset;
    const int x=int(ox)+inset+int(hash(seed,cx,cz,0x4e45544852454702ull)%span);
    const int z=int(oz)+inset+int(hash(seed,cx,cz,0x4e45544852454703ull)%span);
    // Fortress platforms sit near the navigable central lava cavern altitudes.
    const int y=66+int(hash(seed,cx,cz,0x4e45544852454704ull)%35u);
    return Site{x,y,z,uint32_t(hash(seed,cx,cz,0x4e45544852454705ull)),Kind::Citadel};
}
// Small waystations only use unused cells. Search a bounded slice of the
// actual solid terrain and reject any site without a walkable natural ledge.
template<class Read>
std::optional<Site> anchor_waystation(Site s,Read&& read){
    using B=Block_Types;
    if(std::abs(int64_t(s.x))<=48&&std::abs(int64_t(s.z))<=48)return {};
    auto solid=[](B b){return b!=B::Air&&b!=B::Lava&&b!=B::Water;};
    for(int y=98;y>=56;--y){
        if(!solid(read(s.x,y,s.z+7))||read(s.x,y+1,s.z+7)!=B::Air||
           read(s.x,y+2,s.z+7)!=B::Air||!solid(read(s.x,y-3,s.z)))continue;
        bool ledge=true;
        for(int x:{-1,1}){
            if(!solid(read(s.x+x,y,s.z+7))||read(s.x+x,y+1,s.z+7)!=B::Air||
               read(s.x+x,y+2,s.z+7)!=B::Air){ledge=false;break;}
        }
        // Continue past the doorstep so the door does not open into a
        // one-block-deep pocket surrounded by solid rock.
        for(int z:{8,9}){
            if(!ledge||!solid(read(s.x,y,s.z+z))||read(s.x,y+1,s.z+z)!=B::Air||
               read(s.x,y+2,s.z+z)!=B::Air){ledge=false;break;}
        }
        if(!ledge||!solid(read(s.x-4,y-3,s.z-3))||!solid(read(s.x+4,y-3,s.z-3)))continue;
        s.y=y;s.kind=Kind::Waystation;
        return s;
    }
    return {};
}
inline Kind choose_kind(int biome,uint32_t layout_seed){
    if(biome==3)return Kind::Ossuary;
    if(biome==4)return Kind::Bastion;
    return layout_seed%4u==0u?Kind::Bastion:Kind::Citadel;
}
inline bool contains(const Site& s,int x,int y,int z){
    const int dx=x-s.x,dy=y-s.y,dz=z-s.z;
    return dx>=-half_extent&&dx<=half_extent&&dz>=-half_extent&&dz<=half_extent&&dy>=-4&&dy<max_height;
}
inline bool chest_at(const Site& s,int x,int y,int z){
    const int dx=x-s.x,dy=y-s.y,dz=z-s.z;
    if(s.kind==Kind::Ossuary)return false;
    if(s.kind==Kind::Waystation)return dx==-3&&dy==1&&dz==-3;
    if(dx==0&&dy==2&&dz==0)return true;
    return s.kind==Kind::Bastion && dx==12&&dy==6&&dz==8;
}
inline std::optional<Block_Types> block_at(const Site& s,int x,int y,int z){
    if(!contains(s,x,y,z))return std::nullopt;
    const int a=x-s.x,b=y-s.y,c=z-s.z;
    const int ax=std::abs(a),az=std::abs(c);
    if(s.kind==Kind::Waystation){
        using B=Block_Types;
        if(ax>5||c<-5||c>6||b>7)return std::nullopt;
        if(chest_at(s,x,y,z))return B::Chest;
        if(b==0)return B::Basalt;
        if(b<0){
            if((ax==4&&(c==-3||c==3))||(ax==0&&az<=1))return B::Basalt;
            return std::nullopt;
        }
        if(b==7)return ax==0&&c==5?std::optional<B>(B::Cave_Crystal):std::nullopt;
        if(b==6&&ax<=4&&c>=-4&&c<=5)return B::Scoria;
        if(b==5)return B::Basalt;
        if(b==3&&ax==2&&c==6)return B::Nether_Ember;
        if((ax==5||c==-5||c==6)&&!(c==6&&ax<=1&&b<=3))return B::Basalt;
        if(b==1&&a==3&&c<=-2)return B::Blackglass;
        if(b==2&&a==3&&c==-3)return B::Glow_Shard;
        return B::Air;
    }
    if(s.kind==Kind::Ossuary){
        // Huge wind-scoured spine and angled rib formations with empty gaps.
        // Built out of pale fossil blocks (not copied assets or silhouettes).
        const bool spine=az<=1 && ax<=24 && b>=0 && b<=2;
        const bool rib=(ax==4||ax==8||ax==13||ax==18||ax==23) && az<=10 &&
            b>=1 && b<=std::max(1,10-(az*az)/12) && ((az+b+ax)%5!=0);
        const bool tooth=ax<=2&&az<=2&&b>=2&&b<=16;
        if(spine||rib||tooth)return Block_Types::Nether_Fossil;
        if(b==0&&ax<=24&&az<=10&&((a*13+c*7)&7)==0)return Block_Types::Echo_Sand;
        return std::nullopt;
    }
    if(s.kind==Kind::Citadel){
        const bool floor=ax<=30&&az<=12&&b==0;
        const bool support=(ax>=27&&ax<=29&&az<=12&&b>=-4&&b<=0);
        const bool wall=(ax==26&&az<=12 || az==12&&ax<=26) && b>=1&&b<=9;
        const bool gate=(a==26||a==-26) && az<=3 && b<=5;
        const bool towers=(ax>=24&&ax<=30&&az>=9&&az<=15 && (ax>=29||az>=14))&&b>=0&&b<=19;
        const bool battlement=(b==10&&(ax==26&&az<=12 || az==12&&ax<=26)&&((a+c)&3)!=0);
        const bool inner=(ax<=12&&az<=8)&&(b==1||b==9||((ax==12||az==8)&&b>=2&&b<=8));
        const bool inner_door=az==8&&ax<=2&&b<=5;
        if(chest_at(s,x,y,z))return Block_Types::Chest;
        // Beds along the sides of the hall; leave the center aisle and the
        // entry open. Each crop has its own sand immediately underneath it.
        if(ax>=5&&ax<=9&&(c==-4||c==4)){
            if(b==1)return Block_Types::Soul_Sand;
            if(b==2&&((ax+az+s.layout_seed)&3u)!=0u)return Block_Types::Nether_Wart_3;
        }
        if(floor||support||towers||battlement || (wall&&!gate)||(inner&&!inner_door))return Block_Types::Blackglass;
        // Clear the entire habitable volume; even a rock-intersecting fortress is accessible.
        if(ax<=27&&az<=13&&b>=1&&b<=11)return Block_Types::Air;
        return std::nullopt;
    }
    // Jagged basalt bastion: ring walls, four towers and central treasury.
    const bool ground=ax<=23&&az<=23&&b==0;
    const bool courtyard=ax<=23&&az<=23&&b>=1&&b<=13;
    const bool ring=(ax>=20||az>=20)&&ax<=23&&az<=23&&b>=1&&b<=10;
    const bool breach=(az==23&&ax<=4&&b<=7);
    const bool tower=(ax>=18&&az>=18&&ax<=25&&az<=25 && (ax>=24||az>=24))&&b>=0&&b<=22;
    const bool treasury=ax<=8&&az<=8&&(b==1||b==10||(b>=2&&b<=9&&(ax==8||az==8)));
    const bool treasury_gate=az==8&&ax<=2&&b<=5;
    const bool bridge=(a>=8&&a<=18&&az>=7&&az<=9&&b==5);
    const bool second_platform=a>=9&&a<=15&&c>=5&&c<=11&&b==5;
    const bool ruined=((a*17+c*31+int(s.layout_seed))&15)==0;
    if(chest_at(s,x,y,z))return Block_Types::Chest;
    if(ground||tower||bridge||second_platform||(ring&&!breach&&!ruined)||(treasury&&!treasury_gate))return Block_Types::Scoria;
    if(courtyard)return Block_Types::Air;
    return std::nullopt;
}
} // namespace Nether_Structures
