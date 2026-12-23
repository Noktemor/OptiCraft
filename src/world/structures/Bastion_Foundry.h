#pragma once
#include "world/structures/Nether_Structures.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace Bastion_Foundry {
using B=Block_Types;
using Point=std::array<int,3>; // local (x,y,z), y is feet unless named as a voxel
struct Anchor {
    int face=-1;
    Point wall{}, outside{};
    std::vector<Point> natural_path; // from exterior toe to the untouched wall-adjacent cell
};
struct Cell {
    Point p;
    B type;
    uint8_t meta=0;
    bool operator==(const Cell&) const=default;
};
struct Plan {
    Anchor anchor;
    std::vector<Cell> cells; // sorted, unique, immutable clipped commands
    std::optional<Cell> at(Point p) const {
        const auto i=std::lower_bound(cells.begin(),cells.end(),p,[](const Cell& c,Point q){return c.p<q;});
        return (i!=cells.end()&&i->p==p)?std::optional(*i):std::nullopt;
    }
};
inline constexpr int max_x=21, min_y=-4, max_y=11, max_z=23;
inline constexpr Point lower_chest{0,2,0}, upper_chest{12,6,8};
inline constexpr Point lower_watch{-13,1,1}, upper_watch{13,6,10};

inline bool dry_support(B b){
    switch(b){
        case B::Nether_Rock: case B::Basalt: case B::Blackglass: case B::Scoria:
        case B::Nether_Quartz: case B::Ancient_Alloy_Ore: case B::Obsidian:
        case B::Echo_Sand: case B::Cinder_Ash: case B::Bloodroot_Soil: case B::Azure_Spore_Soil:
            return true;
        default: return false;
    }
}
inline Point translated_y(Point p,int dy){p[1]+=dy;return p;}
inline bool valid_anchor(const Anchor& a){
    return (a.face==-1||a.face==1)&&a.wall[0]>=-6&&a.wall[0]<=6&&
        a.wall[1]>=-3&&a.wall[1]<=5&&a.wall[2]==24*a.face;
}

// Look for a genuinely walkable ledge of the existing world, never a floating
// marker. The search stays outside the stock wall: no loading, writes or RNG.
template<class Read>
std::optional<Anchor> find_anchor(Read&& source){
    constexpr int w=19,h=14,d=6,n=w*h*d;
    constexpr std::array<Point,4> dirs{{{-1,0,0},{1,0,0},{0,0,-1},{0,0,1}}};
    for(int face:{-1,1}){
        constexpr int sample_h=17;
        std::array<uint16_t,w*sample_h*d> cached{};
        auto read=[&](Point p){
            const auto ix=((p[0]+9)*sample_h+p[1]+7)*d+(p[2]*face-24);
            auto& old=cached[size_t(ix)];
            if(old==0)old=uint16_t(source(p))+1u;
            return B(old-1u);
        };
        auto in_bounds=[&](Point p){
            return p[0]>=-9&&p[0]<=9&&p[1]>=-6&&p[1]<=7&&p[2]*face>=24&&p[2]*face<=29;
        };
        auto code=[&](Point p){return int16_t(((p[0]+9)*h+p[1]+6)*d+p[2]*face-24);};
        auto decode=[&](int k){return Point{k/(h*d)-9,(k/d)%h-6,(k%d+24)*face};};
        auto walk=[&](Point p){
            return in_bounds(p)&&read(p)==B::Air&&read(translated_y(p,1))==B::Air&&
                dry_support(read(translated_y(p,-1)));
        };
        std::array<int16_t,n> previous, queue;
        previous.fill(-1);size_t head=0,tail=0;
        for(int x=-6;x<=6;++x)for(int y=-3;y<=5;++y){
            const Point p{x,y,24*face};
            if(walk(p)){const auto k=code(p);previous[size_t(k)]=k;queue[tail++]=k;}
        }
        while(head<tail){
            const auto k=queue[head++];const auto p=decode(k);
            if(p[2]==29*face){
                Anchor a;a.face=face;a.outside=p;
                for(int16_t t=k;;t=previous[size_t(t)]){
                    a.natural_path.push_back(decode(t));
                    if(t==previous[size_t(t)])break;
                }
                a.wall=a.natural_path.back();
                return a;
            }
            for(const auto& dir:dirs)for(int step:{0,1,-1}){
                const Point q{p[0]+dir[0],p[1]+step,p[2]+dir[2]};
                if(!in_bounds(q))continue;
                const auto c=code(q);if(previous[size_t(c)]>=0||!walk(q))continue;
                if((step>0&&read(translated_y(p,2))!=B::Air)||(step<0&&read(translated_y(q,2))!=B::Air))
                    continue;
                previous[size_t(c)]=k;queue[tail++]=c;
            }
        }
    }
    return {};
}

inline Plan make_plan(Anchor anchor){
    Plan p{std::move(anchor),{}};
    if(!valid_anchor(p.anchor))return p;
    std::map<Point,Cell> plan;
    auto put=[&](int x,int y,int z,B type,uint8_t meta=0){
        const Point q{x,y,z};
        // This is a hard ownership bound. Neither treasury nor stock watch feet,
        // headroom and supports can be overwritten by later design edits.
        if(std::abs(x)>max_x||y<min_y||y>max_y||std::abs(z)>max_z||
           q==lower_chest||q==upper_chest)return;
        for(const auto w:{lower_watch,upper_watch})
            if(x==w[0]&&z==w[2]&&y>=w[1]-1&&y<=w[1]+1)return;
        plan.insert_or_assign(q,Cell{q,type,meta});
    };
    const int face=p.anchor.face, x0=p.anchor.wall[0], start_y=p.anchor.wall[1];
    // A stepped ceiling above a descending path looked closed at normal eye
    // height. Keep a common open sightline to the amber-lit end of the throat.
    const int vault_y=std::max(start_y,1)+4;
    const auto inward=face<0?Block_Meta::facing_south:Block_Meta::facing_north;
    const auto outward=face<0?Block_Meta::facing_north:Block_Meta::facing_south;
    // The natural exterior is never modified. Only the four wall layers and
    // their own tiny inset apron are cut, following the admitted ledge grade.
    for(int i=0;i<=8;++i){
        const int z=(23-i)*face;
        const int h=start_y+std::clamp(1-start_y,-i,i);
        const int previous_y=start_y+std::clamp(1-start_y,-std::max(0,i-1),std::max(0,i-1));
        const int next_y=start_y+std::clamp(1-start_y,-std::min(8,i+1),std::min(8,i+1));
        for(int x=x0-1;x<=x0+1;++x){
            put(x,h-2,z,B::Basalt);
            const bool raised_next=next_y<h,raised_previous=previous_y<h;
            if(raised_next||raised_previous)put(x,h-1,z,B::Nether_Brick_Stairs,raised_next?outward:inward);
            else put(x,h-1,z,i==0?B::Red_Nether_Bricks:B::Nether_Bricks);
            for(int y=h;y<(i<=4?vault_y:h+3);++y)put(x,y,z,B::Air);
            if(i<=4)put(x,vault_y,z,B::Blackglass);
        }
        if(i<=4)for(int dx:{-2,2}){
            put(x0+dx,h-1,z,B::Basalt);
            for(int y=h;y<=vault_y;++y)
                put(x0+dx,y,z,(i==0||i==4)&&y==std::max(start_y,1)+1?B::Glowstone:B::Basalt);
        }
        // Warm inset threshold stripe and lower side piers, not a floor light
        // covering the whole courtyard.
        if(i==6)for(int dx:{-2,2}){
            put(x0+dx,h-1,z,B::Basalt);
            put(x0+dx,h,z,B::Red_Nether_Bricks);
            put(x0+dx,h+1,z,B::Nether_Ember);
        }
    }

    // An east foundry catwalk, joining the two existing ends of the elevated
    // stock bridge. New traversable stairs in both directions, independent of
    // guards, doors, power or any one-way transition.
    for(int z=-9;z<=9;++z)for(int x=16;x<=19;++x){
        put(x,5,z,(std::abs(z)==9||std::abs(z)==5)?B::Red_Nether_Bricks:B::Nether_Bricks);
        for(int y=6;y<=8;++y)put(x,y,z,B::Air);
        if((x==19&&std::abs(z)<9)||(x==16&&std::abs(z)<=5))
            put(x,6,z,B::Nether_Brick_Fence);
    }
    for(int z:{-5,0,5}){
        for(int y=1;y<=5;++y)put(19,y,z,B::Basalt);
        put(19,6,z,B::Blackglass);
        put(19,7,z,z>0?B::Glowstone:B::Sea_Lantern);
        put(19,8,z,B::Blackglass);
    }
    for(int s:{-1,1}){
        const uint8_t up=s<0?Block_Meta::facing_south:Block_Meta::facing_north;
        for(int a=10;a<=16;++a){
            const int z=s*a,h=std::clamp(16-a,1,6);
            for(int x=16;x<=18;++x){
                for(int b=0;b<h-1;++b)put(x,b,z,B::Scoria);
                put(x,h-1,z,h>1?B::Nether_Brick_Stairs:B::Red_Nether_Bricks,h>1?up:0);
                for(int b=h;b<=h+2;++b)put(x,b,z,B::Air);
            }
            for(int x:{15,19}){
                for(int b=1;b<h;++b)put(x,b,z,B::Basalt);
                if(a<16)put(x,h,z,B::Nether_Brick_Fence);
                else {put(x,h,z,B::Basalt);put(x,h+1,z,s>0?B::Glowstone:B::Sea_Lantern);}
            }
        }
    }
    p.cells.reserve(plan.size());for(auto& [point,cell]:plan)p.cells.push_back(cell);
    return p;
}
}
