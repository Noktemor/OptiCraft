#include "world/generation/Gpu_Village_Tile_Submissions.h"
#include <cassert>
#include <iostream>
namespace V=Gpu_Village_Tile_Submissions;
int main(){
    V::Coordinator c(3);
    assert(c.begin(-2,3));assert(c.has_recording());assert(!c.begin(1,1));
    assert(!c.submitted(0));assert(c.submitted(1));assert(!c.begin(1,1));
    assert(!c.completed(2,true,true));assert(!c.ready(-2,3));
    assert(c.completed(1,true,true));assert(c.ready(-2,3));
    assert(!c.begin(-2,3));
    assert(c.begin(8,9));assert(c.submitted(2));assert(c.completed(2,true,false));
    assert(!c.ready(8,9));assert(c.begin(8,9));assert(c.submitted(3));
    assert(c.completed(3,false,true));assert(!c.ready(8,9));
    assert(c.begin(8,9));assert(c.submitted(4));assert(c.completed(4,true,true));
    assert(c.ready(8,9));
    assert(c.begin(10,11));assert(c.submitted(5));assert(c.completed(5,true,true));
    assert(c.resident_count()==3);
    assert(c.begin(12,13)); // LRU retires oldest (-2,3)
    assert(!c.ready(-2,3));assert(c.resident_count()==2);
    assert(c.submitted(6));assert(c.completed(6,true,true));
    assert(c.ready(12,13));assert(c.resident_count()==3);
    assert(c.begin(20,21));c.cancel();assert(!c.ready(20,21));
    assert(c.begin(20,21));assert(!c.submitted(6));assert(c.submitted(7));
    assert(c.completed(7,true,true));assert(c.ready(20,21));
    assert(!c.begin(3125000,0)); // invalid positive bound
    // Pressure test: render queue/fence order, refreshes and evictions.
    V::Coordinator d(32);uint64_t epoch=100;
    for(int i=0;i<8000;++i){
        const int x=(i*37)%71-35,z=(i*23)%79-39;
        if(d.begin(x,z)){
            if(i%19==0){d.cancel();continue;}
            assert(d.submitted(++epoch));
            assert(!d.completed(epoch+1,true,true));
            assert(d.completed(epoch,i%13!=0,i%11!=0));
        }
        assert(d.resident_count()<=d.capacity());
    }
    std::cout<<"Stage166 Vulkan fence epochs, rejected writes, LRU, cancellation, 8000 operations PASS\n";
}
