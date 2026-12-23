#pragma once
// A short foot crossing, not a second observatory, new island or portal.
// Every emitted span joins two checked natural shores in its own tile.
#include "world/blocks/Block_Types.h"
#include "world/structures/Dungeon_Regions.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <vector>
namespace Rift_Pass_Route {
using B=Block_Types;
inline constexpr int island_cell=105, tile_size=2*island_cell, tile_offset=island_cell;
inline constexpr int min_y=55, max_y=77, max_gap=12;
inline constexpr B stair=static_cast<B>(399), wall=static_cast<B>(401); // stock Deep Stone variants
using Point=std::array<int,3>;
struct Column {
    enum Kind : uint8_t { Occupied, Ground, Void };
    Kind kind=Occupied;
    int top=0;
};
struct Cell {
    Point p;
    B type=B::Air;
    uint8_t meta=0;
    bool operator==(const Cell&) const=default;
};
struct Frame {
    bool x_axis=true;
    int v=0, edge_a=0, edge_b=0, ground_a=0, ground_b=0, cache_floor=0;
    Point map(int u,int y,int across=0) const {
        return x_axis?Point{u,y,v+across}:Point{v+across,y,u};
    }
    int from() const {return edge_a-2;}
    int to() const {return edge_b+2;}
    Point cache() const {return map(to()+1,cache_floor+1,1);}
    int deck(int u) const {
        const int span=to()-from(),delta=ground_b-ground_a;
        return ground_a+(delta<0?-1:1)*(std::abs(delta)*(u-from())+span/2)/span;
    }
};
struct Plan {
    Frame frame;
    std::vector<Cell> cells;
    Point cache() const {return frame.cache();}
};
struct Island {int x=0,z=0,radius=0;};
inline int tile_for(int coordinate){
    // Caller is already in the supported +/-INT32 world margin.
    return Dungeon_Regions::floor_div(coordinate-tile_offset,tile_size);
}
inline bool outer(int x,int z){
    constexpr int64_t radius=1050;
    return int64_t(x)*x+int64_t(z)*z>radius*radius;
}
inline bool valid_tile(int x,int z){
    const int64_t a=int64_t(x)*tile_size+tile_offset,b=int64_t(z)*tile_size+tile_offset;
    return a>int64_t(std::numeric_limits<int>::min())+4096&&b>int64_t(std::numeric_limits<int>::min())+4096&&
           a<int64_t(std::numeric_limits<int>::max())-4096&&b<int64_t(std::numeric_limits<int>::max())-4096;
}
inline std::optional<Island> island_candidate(uint32_t seed,int x,int z) {
    // Cheap integer witness only. The existing shared CPU/GPU End kernel
    // authorizes every real column afterwards, including other intersecting islands.
    const uint32_t h=seed^(uint32_t(x)*0x9e3779b9u)^(uint32_t(z)*0x85ebca6bu);
    const uint32_t a=h^(h>>16u);
    if(a%100u<24u)return {};
    Island s{x*island_cell+31+int((a>>8u)%43u),z*island_cell+31+int((a>>17u)%43u),19+int(a%34u)};
    if(!outer(s.x,s.z))return {};
    return s;
}
inline int edge_radius(int radius,int offset){
    const int squared=radius*radius-offset*offset-1;
    if(squared<0)return -1;
    // Integer circle admission: not a floating point edge classification.
    int result=0;while((result+1)*(result+1)<=squared)++result;
    return result;
}
inline Plan make_plan(Frame f){
    Plan p{f,{}};
    if(f.edge_b-f.edge_a<4||f.edge_b-f.edge_a>max_gap+1||std::abs(f.ground_b-f.ground_a)>4||
       f.ground_a<min_y||f.ground_a>max_y-3||f.ground_b<min_y||f.ground_b>max_y-3||
       f.cache_floor<min_y||f.cache_floor>max_y-3)return p;
    std::map<Point,Cell> cells;
    const auto put=[&](int u,int y,int v,B type,uint8_t meta=0){
        const auto q=f.map(u,y,v);cells.insert_or_assign(q,Cell{q,type,meta});
    };
    const auto forward=f.x_axis?Block_Meta::facing_east:Block_Meta::facing_south;
    const auto backward=f.x_axis?Block_Meta::facing_west:Block_Meta::facing_north;
    for(int u=f.from();u<=f.to();++u){
        const int y=f.deck(u);
        const bool drops_after=u<f.to()&&f.deck(u+1)<y;
        const bool drops_before=u>f.from()&&f.deck(u-1)<y;
        for(int v=-1;v<=1;++v){
            if(drops_before||drops_after)put(u,y,v,stair,drops_before?forward:backward);
            else put(u,y,v,(u-f.from())%5==0?B::Cloud_Stone:B::End_Stone_Bricks);
        }
        for(int v:{-2,2}){
            put(u,y,v,B::End_Stone_Bricks);
            put(u,y+1,v,u==f.from()||u==f.to()?B::Blackglass:wall);
            if(u==f.from())put(u,y+2,v,B::Sun_Stone);
            if(u==f.to()&&v==2)put(u,y+2,v,B::Sea_Lantern);
        }
    }
    const auto cache_face=f.x_axis?Block_Meta::facing_west:Block_Meta::facing_north;
    put(f.to()+1,f.cache_floor+1,1,B::Chest,cache_face);
    p.cells.reserve(cells.size());for(auto& [point,c]:cells)p.cells.push_back(c);
    return p;
}

template<class Read,class Clear>
std::optional<Plan> find(uint32_t seed,int tile_x,int tile_z,Read&& read,Clear&& clear){
    if(!valid_tile(tile_x,tile_z))return {};
    const int tx=tile_x*2+1,tz=tile_z*2+1;
    const int x0=tile_x*tile_size+tile_offset,z0=tile_z*tile_size+tile_offset;
    struct Pair{int ax,az,bx,bz;bool axis;};
    constexpr std::array<Pair,4> pairs{{{0,0,0,1,false},{0,0,1,0,true},
                                       {1,0,1,1,false},{0,1,1,1,true}}};
    const auto column=[&](Point p){return read(p[0],p[2]);};
    for(const auto pr:pairs){
        const auto a=island_candidate(seed,tx+pr.ax,tz+pr.az),b=island_candidate(seed,tx+pr.bx,tz+pr.bz);
        if(!a||!b)continue;
        const int ua=pr.axis?a->x:a->z,ub=pr.axis?b->x:b->z,va=pr.axis?a->z:a->x,vb=pr.axis?b->z:b->x;
        const int mid=(va+vb)/2;
        // Try the shortest central line first, then progressively reach side
        // shelves. Four fixed pairs times 29 alignments is a hard scan ceiling.
        for(int i=0;i<=28;++i){
            const int v=mid+(i==0?0:(i%2?-(i+1)/2:i/2));
            const int da=edge_radius(a->radius,v-va),db=edge_radius(b->radius,v-vb);
            if(da<4||db<4)continue;
            Frame f{pr.axis,v,ua+da,ub-db};
            const int gap=f.edge_b-f.edge_a-1;
            if(gap<3||gap>max_gap)continue;
            const auto low=f.map(f.from()-2,0,-3),high=f.map(f.to()+3,0,3);
            if(low[0]<x0+5||low[2]<z0+5||high[0]>=x0+tile_size-5||high[2]>=z0+tile_size-5||
               !outer(low[0],low[2])||!outer(high[0],high[2]))continue;
            const auto ca=column(f.map(f.from(),0)),cb=column(f.map(f.to(),0));
            const auto stash=column(f.map(f.to()+1,0,1));
            if(ca.kind!=Column::Ground||cb.kind!=Column::Ground||stash.kind!=Column::Ground||
               std::abs(ca.top-cb.top)>4||std::abs(cb.top-stash.top)>1)continue;
            f.ground_a=ca.top;f.ground_b=cb.top;f.cache_floor=stash.top;
            bool good=true;
            // The last natural cliff cells are real full-depth banks on both
            // sides. The deck's centerline crosses only actual empty columns.
            for(int u=f.edge_a+1;u<f.edge_b;++u)
                if(column(f.map(u,0)).kind!=Column::Void){good=false;break;}
            for(int back=0;back<3&&good;++back)for(int v2=-1;v2<=1&&good;++v2)for(int side:{0,1}){
                const int u=side?f.edge_b+back:f.edge_a-back;
                const auto c=column(f.map(u,0,v2));
                const int g=side?f.ground_b:f.ground_a;
                if(c.kind!=Column::Ground||std::abs(c.top-g)>1){good=false;break;}
            }
            if(!good)continue;
            for(const int u:{f.from()-1,f.from()-2,f.to()+1,f.to()+2}){
                const auto c=column(f.map(u,0));
                const int g=u<f.from()?f.ground_a:f.ground_b;
                if(c.kind!=Column::Ground||std::abs(c.top-g)>1||
                   !clear(f.map(u,c.top+1))||!clear(f.map(u,c.top+2))){good=false;break;}
            }
            if(!good)continue;
            for(int u=f.from();u<=f.to()&&good;++u)for(int v2=-2;v2<=2;++v2){
                const auto c=column(f.map(u,0,v2));
                if(c.kind==Column::Occupied||(c.kind==Column::Ground&&c.top>f.deck(u))){
                    good=false;break;
                }
                if(std::abs(v2)<=1&&(!clear(f.map(u,f.deck(u)+1,v2))||!clear(f.map(u,f.deck(u)+2,v2)))){
                    good=false;break;
                }
            }
            if(!good||!clear(f.cache())||!clear(f.map(f.to()+1,stash.top+2,1)))continue;
            auto plan=make_plan(f);
            if(!plan.cells.empty()&&std::all_of(plan.cells.begin(),plan.cells.end(),
                [&](const Cell& c){return clear(c.p);}))return plan;
        }
    }
    return {};
}
}
