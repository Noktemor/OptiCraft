#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/structures/Rift_Shrine.h"
#include "world/portals/Portal_Ignition.h"
#include <array>
#include <cassert>
#include <iostream>
#include <limits>
using namespace Rift_Shrine;

int main(){
    assert(!centre(1,std::numeric_limits<int>::min(),std::numeric_limits<int>::max()));
    assert(!cell(min_x-1,0,0)&&!cell(0,0,min_z-1)&&!cell(0,min_y-1,0));
    std::size_t candidates=0;
    for(uint32_t seed=0;seed<32;++seed)for(int rz=-9;rz<=9;++rz)for(int rx=-9;rx<=9;++rx){
        const auto at=centre(seed,rx,rz);
        assert(at==centre(seed,rx,rz));
        if(!at)continue;
        ++candidates;
        const auto local=[](int x){return x-Dungeon_Regions::floor_div(x,256)*256;};
        assert(local(at->first)+min_x-3>=0&&local(at->first)+max_x+3<256);
        assert(local(at->second)+min_z-3>=0&&local(at->second)+max_z+3<256);
    }
    assert(candidates>6200&&candidates<9200);
    const glm::ivec3 portal{portal_x,portal_y,portal_z};
    const auto read=[](glm::ivec3 p)->std::optional<B>{
        const auto item=cell(p.x,p.y,p.z);return item?std::optional{item->type}:std::nullopt;
    };
    unsigned frames=0, prefilled=0, active=0;
    for(int z=min_z;z<=max_z;++z)for(int x=min_x;x<=max_x;++x)for(int y=min_y;y<=max_y;++y){
        const auto b=read({x,y,z});
        if(b==B::End_Portal)++active;
        if(b==B::End_Portal_Frame||b==B::End_Portal_Frame_Filled){
            ++frames;
            if(b==B::End_Portal_Frame_Filled)++prefilled;
            assert(y==portal_y);
            assert(magnitude(x-portal_x)==2||magnitude(z-portal_z)==2);
        }
    }
    assert(frames==12&&prefilled==4&&active==0);
    unsigned unfilled=0;
    for(int z=-2;z<=2;++z)for(int x=-2;x<=2;++x){
        const auto p=portal+glm::ivec3{x,0,z};
        if(magnitude(x)==2&&magnitude(z)==2){assert(read(p)==B::Air);continue;}
        assert(read(p-glm::ivec3{0,1,0})==stone_masonry);
        assert(read(p+glm::ivec3{0,1,0})==B::Air);
        if(magnitude(x)<2&&magnitude(z)<2)assert(read(p)==B::Air);
        else {
            const auto c=cell(p.x,p.y,p.z);
            const uint8_t inward=magnitude(x)==2?(x<0?1:3):(z<0?2:0);
            assert(c&&c->meta==inward);
            if(read(p)==B::End_Portal_Frame)++unfilled;
        }
    }
    assert(unfilled==8&&!Portal_Ignition::end_ready(portal,read));
    const auto completed=[&](glm::ivec3 p)->std::optional<B>{
        const auto t=read(p);return t==B::End_Portal_Frame?B::End_Portal_Frame_Filled:t;
    };
    assert(Portal_Ignition::end_ready(portal,completed));

    // Every cross-section of the three-wide footpath has real collision floor,
    // headroom, at most half-block height change, and no exposed lava/pit.
    for(int x=-1;x<=1;++x){
        int previous_half_y=2; // outdoor landing solid floor y=0.
        for(int z=entrance_z;z>=portal_z+3;--z){
            if(z>=16){
                assert(read({x,0,z})==B::Stone&&read({x,1,z})==B::Air&&read({x,2,z})==B::Air);
            }else if(z>=8){
                const int tread=z-15;
                const auto stairs=cell(x,tread,z);
                assert(stairs&&stairs->type==B::Stone_Stairs&&stairs->meta==2);
                assert(read({x,tread-1,z})==B::Deep_Stone&&read({x,tread+1,z})==B::Air&&read({x,tread+2,z})==B::Air);
                assert(previous_half_y-2*(tread+1)<=1);
                previous_half_y=2*tread+1;
            }else{
                assert(read({x,-8,z}).has_value()&&read({x,-8,z})!=B::Air);
                assert(read({x,-7,z})==B::Air&&read({x,-6,z})==B::Air);
                assert(previous_half_y-2*portal_y<=1);
                previous_half_y=2*portal_y;
            }
        }
    }
    assert(read({-2,3,15})==B::Mossy_Stone&&read({0,4,15})==carved_stone_masonry);
    std::cout<<candidates<<" bounded deterministic sites; 12 frames / 4 filled; walkable half-step approach\n";
}
