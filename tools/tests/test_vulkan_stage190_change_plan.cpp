#include "world/generation/Gpu_Village_Change_Plan.h"
#include <cassert>
#include <climits>
#include <iostream>
using namespace Gpu_Village_Change_Plan;
using namespace Gpu_Village_Change_Propagation;
int main(){
    Footprint blank;
    auto empty=make({0,0,0},blank,-16,16);
    assert(empty && !empty->count && !empty->rescan_skylight_below);
    Footprint nearCorner{1,1,0,1,0,x_minus|y_minus|z_plus,
                         x_minus|y_minus|z_plus,1u};
    auto plan=make({100,0,-100},nearCorner,-2,2);
    assert(plan && plan->count>=8 && plan->rescan_skylight_below);
    assert(plan->remesh_count==8);
    auto found=[&](int x,int y,int z,bool geometry){
        for(uint32_t i=0;i<plan->count;++i){
            const auto& n=plan->near[i];
            if(n.chunk==ChunkKey{x,y,z})return n.remesh==geometry;
        }
        return !geometry;
    };
    assert(found(99,-1,-99,true));
    assert(found(100,0,-100,true));
    assert(found(101,0,-100,false));
    // At coordinate limits, impossible neighbouring chunk IDs are skipped.
    auto edge=make({INT_MIN,-16,INT_MAX},nearCorner,-16,16);
    assert(edge && edge->count<=27);
    for(uint32_t i=0;i<edge->count;++i)
        assert(edge->near[i].chunk.y>=-16&&edge->near[i].chunk.y<=16);
    assert(!make({0,1000,0},nearCorner,-16,16));
    assert(!make({0,0,0},nearCorner,2,-2));
    Footprint onlyMeta{1,0,1,0,1,0,0,1u<<15};
    auto mid=make({0,0,0},onlyMeta,-1,1);
    assert(mid && mid->count==2);
    assert((mid->near[0].chunk==ChunkKey{0,-1,0} && mid->near[0].skylight));
    assert(!mid->near[0].remesh && !mid->near[0].blocklight);
    assert((mid->near[1].chunk==ChunkKey{0,0,0} &&
           mid->near[1].remesh && mid->near[1].blocklight));
    assert(mid->rescan_skylight_below);
    std::cout<<"Stage190: bounded dirty-neighbour plan, lower skylight, negative/extreme coordinates PASS\n";
}
