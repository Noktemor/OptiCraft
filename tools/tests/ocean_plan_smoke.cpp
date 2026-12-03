#include "world/structures/Ocean_Layout.h"
#include "world/structures/Ocean_Regions.h"
#include "world/structures/Ocean_Loot.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <map>
#include <queue>
#include <set>
#include <tuple>
#include <utility>

namespace {
using Key=std::tuple<int,int,int>;
void verify(uint32_t seed,bool ruin){
    const auto a=make_ocean_layout(seed,ruin),b=make_ocean_layout(seed,ruin);
    assert(a.ruin==ruin && a.size_x==49 && a.size_y==23 && a.size_z==49);
    assert(a.blocks.size()==b.blocks.size() && a.blocks.size()>7000 && a.blocks.size()<30000);
    std::map<Key,Block_Types> cells;
    for(size_t i=0;i<a.blocks.size();++i){
        const auto& x=a.blocks[i];const auto& y=b.blocks[i];
        assert(x.x==y.x && x.y==y.y && x.z==y.z && x.type==y.type);
        assert(x.x>=0&&x.x<49 && x.y>=0&&x.y<23 && x.z>=0&&x.z<49);
        assert(cells.emplace(Key{x.x,x.y,x.z},x.type).second);
    }
    assert(a.tile_offsets[0]==0 && a.tile_offsets.back()==a.blocks.size());
    for(int tile=0;tile<Ocean_Layout::tile_count*Ocean_Layout::tile_count;++tile){
        assert(a.tile_offsets[size_t(tile)]<=a.tile_offsets[size_t(tile+1)]);
        for(uint32_t i=a.tile_offsets[size_t(tile)];i<a.tile_offsets[size_t(tile+1)];++i){
            const auto& x=a.blocks[i];
            assert(x.z/16*Ocean_Layout::tile_count+x.x/16==tile);
        }
    }
    assert(a.chests.size()==3 && a.secret_chests.size()==1 && a.dry_air.size()==728);
    const auto at=[&](int x,int y,int z){
        const auto it=cells.find({x,y,z});
        return it==cells.end()?Block_Types::Water:it->second;
    };
    // A continuous closed stone shell around the hidden breathable pocket.
    for(int y=6;y<=14;++y)for(int z=20;z<=28;++z){
        assert(at(19,y,z)==Block_Types::Deep_Stone);
        assert(at(29,y,z)==Block_Types::Deep_Stone);
    }
    for(int y=6;y<=14;++y)for(int x=20;x<=28;++x){
        assert(at(x,y,19)==Block_Types::Deep_Stone);
        assert(at(x,y,29)==Block_Types::Deep_Stone);
    }
    for(int x=20;x<=28;++x)for(int z=20;z<=28;++z){
        assert(at(x,5,z)==Block_Types::Deep_Stone);
        assert(at(x,15,z)==Block_Types::Deep_Stone);
    }
    for(const auto& cell:a.dry_air)assert(at(cell.x,cell.y,cell.z)==Block_Types::Air);
    for(const auto& chest:a.chests){
        assert(at(chest.x,chest.y,chest.z)==Block_Types::Chest);
        auto first=Block_Entity::make(Block_Entity_Type::Chest);
        auto second=Block_Entity::make(Block_Entity_Type::Chest);
        Ocean_Loot::fill(first,seed,chest.x-95,chest.y+33,chest.z-104);
        Ocean_Loot::fill(second,seed,chest.x-95,chest.y+33,chest.z-104);
        int items=0;
        for(size_t k=0;k<first.slots.size();++k){
            assert(first.slots[k].type==second.slots[k].type && first.slots[k].count==second.slots[k].count);
            items+=!first.slots[k].is_empty();
        }
        assert(items>=4 && items<=8);
    }
    // Flooded water corridors remain traversable from the entrance, without
    // opening the sealed central air chamber.
    const auto free=[&](int x,int z){
        if(x<0||x>=49||z<0||z>=49)return false;
        return at(x,5,z)==Block_Types::Water && at(x,6,z)==Block_Types::Water;
    };
    const std::pair start{24,42};
    assert(free(start.first,start.second));
    std::queue<std::pair<int,int>> q;
    std::set<std::pair<int,int>> visited;
    q.push(start);visited.insert(start);
    while(!q.empty()){
        const auto [x,z]=q.front();q.pop();
        for(const auto [dx,dz]:{std::pair{1,0},std::pair{-1,0},std::pair{0,1},std::pair{0,-1}}){
            const std::pair next{x+dx,z+dz};
            if(!visited.contains(next)&&free(next.first,next.second)){
                visited.insert(next);q.push(next);
            }
        }
    }
    assert(visited.size()>150);
    for(size_t i=0;i<2;++i){
        const auto& c=a.chests[i];
        bool accessible=false;
        for(const auto [dx,dz]:{std::pair{1,0},std::pair{-1,0},std::pair{0,1},std::pair{0,-1}})
            accessible|=visited.contains({c.x+dx,c.z+dz});
        assert(accessible);
    }
    const auto& secret=a.secret_chests[0];
    assert(!visited.contains({secret.x,secret.z}));
    // World-space chunk mapping: includes unaligned negative coordinates.
    const int ox=-211+int(seed%27),oy=29+int(seed%13),oz=-183+int(seed%19);
    for(const auto& x:a.blocks){
        const int wx=ox+x.x,wy=oy+x.y,wz=oz+x.z;
        const int cx=Ocean_Regions::floor_div(wx,32),cy=Ocean_Regions::floor_div(wy,32),cz=Ocean_Regions::floor_div(wz,32);
        assert(wx>=cx*32&&wx<cx*32+32 && wy>=cy*32&&wy<cy*32+32 && wz>=cz*32&&wz<cz*32+32);
    }
}
}
int main(){
    for(uint32_t s=1;s<=128;++s){verify(s,false);verify(s,true);}
    size_t accepted=0;
    for(int cx=-24;cx<24;++cx)for(int cz=-18;cz<18;++cz){
        const auto a=Ocean_Regions::site(7864u,cx,cz,36,63),b=Ocean_Regions::site(7864u,cx,cz,36,63);
        assert(a.has_value()==b.has_value());
        if(a){
            ++accepted;
            assert(a->x==b->x&&a->z==b->z&&a->y==b->y&&a->layout_seed==b->layout_seed&&a->ruin==b->ruin);
            assert(Ocean_Regions::floor_div(a->x+24,Ocean_Regions::cell_size)==cx);
            assert(Ocean_Regions::floor_div(a->z+24,Ocean_Regions::cell_size)==cz);
            assert(!Ocean_Regions::site(7864u,cx,cz,48,63));
            assert(!Ocean_Regions::site(7864u,cx,cz,8,63));
            assert(a->y+a->layout_seed*0u+21<=62);
        }
    }
    assert(accepted>100);
    std::cout<<"ocean: 256 deterministic layouts, sealed air, drowned access, loot and negative chunks PASS\n";
}
