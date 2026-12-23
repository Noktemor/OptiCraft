#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/structures/Ocean_Layout.h"
#include "world/structures/Ocean_Regions.h"
#include "world/structures/Ocean_Loot.h"
#include <cassert>
#include <iostream>
#include <queue>
#include <set>
#include <tuple>
#include <vector>

using B=Block_Types;
using P=std::array<int,3>;
constexpr int W=49,H=23;
constexpr P westIn{12,5,31}, eastIn{36,5,31};
constexpr P westHall{12,1,12}, eastHall{36,1,12};
constexpr P bend{24,1,11}, nook{25,1,14}, cache{25,1,15};
constexpr P oldCenter{24,6,24};
constexpr std::array<P,6> neighbors={P{1,0,0},P{-1,0,0},P{0,1,0},P{0,-1,0},P{0,0,1},P{0,0,-1}};
auto values(const std::vector<Ocean_Block>& points) {
    std::vector<std::tuple<int,int,int,B>> out;
    for(auto b:points)out.emplace_back(b.x,b.y,b.z,b.type);
    return out;
}
using Grid=std::vector<B>;
static std::size_t flat(P p){return std::size_t(p[1])*W*W+std::size_t(p[2])*W+std::size_t(p[0]);}
static bool inside(P p) {return p[0]>=0&&p[0]<49&&p[1]>=0&&p[1]<23&&p[2]>=0&&p[2]<49;}
static Grid blocks(const Ocean_Layout& layout){
    Grid g(W*W*H, static_cast<B>(0xffffu));
    for(unsigned tile=0;tile<16;++tile){
        for(unsigned j=layout.tile_offsets[tile];j<layout.tile_offsets[tile+1];++j){
            auto b=layout.blocks[j];
            P p{b.x,b.y,b.z};
            assert(inside(p));
            assert((unsigned(p[2])/16)*4+unsigned(p[0])/16==tile);
            assert(g[flat(p)]==static_cast<B>(0xffffu));
            g[flat(p)]=b.type;
        }
    }
    return g;
}
static std::set<P> swim(const Grid& g,P start){
    const auto body=[&](P a){P head=a;++head[1];return inside(a)&&inside(head)&&
        g[flat(a)]==B::Water&&g[flat(head)]==B::Water;};
    if(!body(start))return {};
    std::queue<P> todo;std::set<P> seen{start};todo.push(start);
    while(!todo.empty()){
        const auto p=todo.front();todo.pop();
        for(const auto d:neighbors){
            const P t{p[0]+d[0],p[1]+d[1],p[2]+d[2]};
            if(body(t)&&seen.insert(t).second)todo.push(t);
        }
    }
    return seen;
}
static void route(uint32_t seed){
    const auto prior=make_ocean_layout(seed,false);
    const auto expanded=make_ocean_layout(seed,false,true);
    const auto ruined=make_ocean_layout(seed,true),ruined_try=make_ocean_layout(seed,true,true);
    assert(values(ruined.blocks)==values(ruined_try.blocks)&&ruined.tile_offsets==ruined_try.tile_offsets&&ruined_try.salvage_chests.empty());
    assert(prior.chests.size()==3&&expanded.chests.size()==4&&expanded.salvage_chests.size()==1);
    assert(values(prior.dry_air)==values(expanded.dry_air)&&values(prior.secret_chests)==values(expanded.secret_chests));
    const auto old_chests=values(prior.chests),new_chests=values(expanded.chests);
    for(unsigned i=0;i<3;++i)assert(new_chests[i]==old_chests[i]);
    assert(new_chests[3]==std::make_tuple(cache[0],cache[1],cache[2],B::Chest));
    const auto old=blocks(prior),newer=blocks(expanded);
    int changes=0;
    for(int y=0;y<H;++y)for(int z=0;z<W;++z)for(int x=0;x<W;++x){
        P at{x,y,z};const auto a=old[flat(at)],b=newer[flat(at)];
        if(a==b)continue;
        ++changes;
        assert(z>=7&&z<=18&&x>=9&&x<=39&&y<=8&&b!=B::Air);
    }
    assert(changes>650&&newer[flat(oldCenter)]==B::Chest&&newer[flat(cache)]==B::Chest&&newer[flat({25,2,15})]==B::Water);
    for(auto inlet:{westIn,eastIn}){
        const auto area=swim(newer,inlet);
        assert(area.contains(westHall)&&area.contains(eastHall)&&area.contains(bend)&&area.contains(nook));
        assert(area.contains(westIn)&&area.contains(eastIn));
    }
    assert(swim(old,westIn).count(nook)==0);
    // Even if a player seals or edits one entrance, the second is fully
    // usable and leads from the treasure alcove all the way back out.
    for(int x0:{11,35}){
        auto blocked=newer;
        for(int y=5;y<=8;++y)for(int x=x0;x<x0+3;++x)blocked[flat({x,y,18})]=B::Stone;
        const auto fromCache=swim(blocked,nook);
        assert(fromCache.contains(x0==11?eastIn:westIn));
        assert(fromCache.contains(westHall)&&fromCache.contains(eastHall));
    }
}
int main(){
    static_assert(sizeof(Ocean_Block)>=sizeof(B));
    for(uint32_t s=0;s<48;++s)route(s*1717987u);
    assert(!Ocean_Regions::salvage_depth(44,64,42,46));
    assert(!Ocean_Regions::salvage_depth(36,64,34,39));
    assert(Ocean_Regions::salvage_depth(36,64,34,38));
    assert(!Ocean_Regions::salvage_depth(17,64,15,19));
    Block_Entity chest;chest.type=Block_Entity_Type::Chest;chest.slots.resize(Block_Entity_Slots::chest);
    Ocean_Loot::fill_salvage(chest);
    assert(chest.slots[12].type==B::Wet_Sponge&&chest.slots[12].count==2&&chest.slots[23].type==B::Gold_Ingot);
    chest.slots[12]={};Ocean_Loot::fill_salvage(chest);assert(chest.slots[12].is_empty());
    std::cout<<"PASS 48 sea layouts: genuine two-way swim, two halls, guarded cache branch, each entrance blocked separately, original seal/tiles/ruin and salvage loot\n";
}
