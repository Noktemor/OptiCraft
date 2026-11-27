#include "world/generation/Gpu_Village_Preview_Target.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <limits>
int main(){
    using namespace Gpu_Village_Preview_Target;
    for(int32_t x=-3500;x<=3500;++x){
        for(int32_t z=-300;z<=300;z+=7){
            const auto c=Gpu_Village_Batch_Plan::near_chunk(x,z,123,63);
            assert(c.size==1);
            assert(matches(x,z,c.cells[0].cell_x,c.cells[0].cell_z));
            if(x%10==0 && x)assert(!matches(x-1,z,c.cells[0].cell_x,c.cells[0].cell_z));
            if(x%10==9)assert(!matches(x+1,z,c.cells[0].cell_x,c.cells[0].cell_z));
        }
    }
    for(int32_t x:{INT32_MIN,INT32_MIN+1,-11,-10,-1,0,9,10,11,INT32_MAX-1,INT32_MAX}){
        auto b=Gpu_Village_Batch_Plan::near_chunk(x,x,7,63);
        if(b.size==1)assert(matches(x,x,b.cells[0].cell_x,b.cells[0].cell_z));
    }
    // Stage188 source admission: a wrong/unpublished/stale buffer must not
    // initiate GPU village execution even if its 320x320 cell matches.
    using Gpu_Village_Parity_Reference::ChunkKey;
    constexpr ChunkKey key{-11,2,7};
    assert(witness_eligible(key,key,true,1,5,true));
    assert(!witness_eligible(key,key,false,1,5,true));
    assert(!witness_eligible(key,key,true,0,5,true));
    assert(!witness_eligible(key,key,true,1,0,true));
    assert(!witness_eligible(key,key,true,1,5,false));
    assert(!witness_eligible(key,{-12,2,7},true,1,5,true));
    assert(!witness_eligible(key,{-11,3,7},true,1,5,true));
    std::cout<<"Stage179/188 preview source, cell and resident witness gates PASS\n";
}
