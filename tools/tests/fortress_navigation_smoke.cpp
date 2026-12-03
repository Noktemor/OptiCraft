#include "world/structures/Fortress_Layout.h"
#include "world/structures/Fortress_Loot.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <queue>
#include <vector>

namespace {
constexpr int W=65, H=37;
constexpr int none=-1;
constexpr int dx[4]={1,-1,0,0},dz[4]={0,0,1,-1};
int index(int x,int y,int z){return (y*W+z)*W+x;}
void verify(uint32_t seed,bool ruined){
    const auto layout=make_fortress_layout(seed,ruined);
    std::vector<int> grid(W*W*H,none);
    for(const auto& b:layout.blocks){
        const int id=index(b.x,b.y,b.z);
        assert(grid[id]==none); // A tile must never issue two conflicting writes.
        grid[id]=int(b.type);
    }
    auto at=[&](int x,int y,int z)->int {
        if(x<0||x>=W||y<0||y>=H||z<0||z>=W)return none;
        return grid[index(x,y,z)];
    };
    const auto air=[&](int x,int y,int z){return at(x,y,z)==int(Block_Types::Air);};
    const auto support=[&](int x,int y,int z){
        const int b=at(x,y,z);
        return b==int(Block_Types::Stone) || b==int(Block_Types::Stone_Slab) ||
               b==int(Block_Types::Deep_Stone) || b==int(Block_Types::Mossy_Stone);
    };
    const auto walkable=[&](int x,int y,int z){
        return y>=2&&y<H-1&&air(x,y,z)&&air(x,y+1,z)&&support(x,y-1,z);
    };
    // Two-high avatar with a 1-block climbing/jumping allowance; no flying,
    // crawling through walls or teleporting between vertically stacked floors.
    constexpr int start_x=32,start_y=6,start_z=55;
    assert(walkable(start_x,start_y,start_z));
    std::vector<uint8_t> seen(grid.size(),0);
    std::queue<std::array<int,3>> queue;
    auto push=[&](int x,int y,int z){
        if(!walkable(x,y,z))return;
        const int k=index(x,y,z);
        if(seen[size_t(k)])return;
        seen[size_t(k)]=1;queue.push({x,y,z});
    };
    push(start_x,start_y,start_z);
    size_t visited=0;
    while(!queue.empty()){
        auto [x,y,z]=queue.front();queue.pop();++visited;
        for(int d=0;d<4;++d){
            const int nx=x+dx[d],nz=z+dz[d];
            // Try staying level, climbing a step, then descending a step.
            for(int ny : {y,y+1,y-1})push(nx,ny,nz);
        }
    }
    auto reached=[&](int x,int y,int z){
        return x>=0&&x<W&&y>=0&&y<H&&z>=0&&z<W&&seen[size_t(index(x,y,z))];
    };
    assert(visited>250);
    // Gate -> courtyard -> three accessible levels of the keep.
    assert(reached(32,7,42));
    assert(reached(32,18,30));
    assert(reached(32,29,30));
    // Each tower's upper-floor gallery must join the perimeter battlement.
    for(int cx:{15,49})for(int cz:{15,49}){
        assert(reached(cx,19,cz));
        assert(reached(cx<32?9:55,19,cz));
        // Discover the variable roof height from its central support column.
        int roof=0;
        for(int h=28;h<=32;++h)if(support(cx,h,cz))roof=h;
        assert(roof>=28);
        assert(reached(cx,roof+1,cz));
    }
    // Basement is reachable by stairs from the south-west tower's entrance.
    assert(reached(16,2,38));
    for(const auto& chest:layout.chests){
        assert(at(chest.x,chest.y,chest.z)==int(Block_Types::Chest));
        bool accessible=false;
        for(int d=0;d<4;++d)accessible|=reached(chest.x+dx[d],chest.y,chest.z+dz[d]);
        assert(accessible);
        auto e=Block_Entity::make(Block_Entity_Type::Chest);
        auto again=Block_Entity::make(Block_Entity_Type::Chest);
        Fortress_Loot::fill(e,seed,chest.x-100,chest.y+72,chest.z-100);
        Fortress_Loot::fill(again,seed,chest.x-100,chest.y+72,chest.z-100);
        int occupied=0;
        for(size_t i=0;i<e.slots.size();++i){
            assert(e.slots[i].type==again.slots[i].type);
            assert(e.slots[i].count==again.slots[i].count);
            occupied+=!e.slots[i].is_empty();
        }
        assert(occupied>=4&&occupied<=8);
    }
}
}
int main(){
    for(uint32_t seed=1;seed<=32;++seed){verify(seed*0x85ebca6bu,false);verify(seed*0x85ebca6bu,true);}
    std::cout<<"fortress: 64 3D-navigation, accessible 4 chests, upper wall and deterministic loot PASS\n";
}
