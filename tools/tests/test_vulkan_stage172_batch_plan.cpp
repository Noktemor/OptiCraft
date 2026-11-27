#include "world/generation/Gpu_Village_Batch_Plan.h"
#include <cassert>
#include <iostream>
#include <limits>
#include <set>
using namespace Gpu_Village_Batch_Plan;
int main(){
    static_assert(floor_div(-1,320)==-1 && floor_div(-320,320)==-1 && floor_div(-321,320)==-2);
    for(int cx=-1000;cx<=1000;cx+=59){
        for(int cz=-1000;cz<=1000;cz+=53){
            auto batch=near_chunk(cx,cz,0x1234,63,5);
            assert(batch.size==121);
            std::set<std::pair<int,int>> unique;
            for(auto c:batch.view()){
                assert(Gpu_Village_Sites::valid(c));
                assert(unique.emplace(c.cell_x,c.cell_z).second);
            }
            assert(batch.cells[0].cell_x==floor_div(int64_t(cx)*32,320));
            assert(batch.cells[0].cell_z==floor_div(int64_t(cz)*32,320));
            assert(batch.cells[1].cell_x==batch.cells[0].cell_x-1);
            assert(batch.cells[1].cell_z==batch.cells[0].cell_z-1);
        }
    }
    assert(near_chunk(-320,100,42,63).size==1);
    auto large=near_chunk(-400000,400000,50,63,20);
    assert(large.size==maximum);
    assert(near_chunk(0,0,10,63,-1).size==0);
    assert(near_chunk(0,0,10,3000).size==0);
    assert(near_chunk(INT32_MAX,INT32_MIN,123,63).size<=maximum);
    std::cout<<"Stage172 village GPU cell batch planning: square rings, negative floor division, 128 cap, unique cells PASS\n";
}
