#include "world/generation/Gpu_Village_Tile_Submissions.h"
#include <cassert>
#include <iostream>
using Gpu_Village_Tile_Submissions::Coordinator;
static void upload(Coordinator& c,int x,int z,uint64_t epoch){
    assert(c.begin(x,z));assert(c.submitted(epoch));assert(c.completed(epoch,true,true));
}
int main(){
    Coordinator c(3);
    assert(!c.begin_reader(1));
    upload(c,8,1,1);upload(c,-2,1,2);
    auto s=c.begin_reader(3);
    assert(s&&s->tiles.size()==2&&s->atlas_capacity==3);
    assert(s->tiles[0].chunk_x==-2&&s->tiles[1].chunk_x==8);
    assert(!c.begin_reader(4)&&!c.begin(10,1));
    assert(!c.submit_reader(4));assert(c.submit_reader(3));
    assert(!c.submit_reader(3)&&!c.complete_reader(4));
    assert(!c.cancel_reader()&&!c.begin(10,1));
    assert(c.complete_reader(3)&&!c.has_reader());
    upload(c,10,1,4);
    // All 3 slots used. The oldest resident will be safely retired on request.
    auto second=c.begin_reader(5);
    assert(second&&second->tiles.size()==3);
    assert(!c.begin(11,1));
    assert(c.cancel_reader());
    assert(!c.has_reader()&&!c.submit_reader(5));
    assert(c.begin(11,1));assert(c.submitted(6));assert(c.completed(6,true,true));
    assert(c.resident_count()==3);
    // Pressure through 4000 successive complete reader fences, followed by writers.
    uint64_t epoch=6;
    for(int i=0;i<4000;++i){
        const auto view=c.begin_reader(++epoch);
        assert(view && view->tiles.size()==3);
        assert(!c.begin(i,2));
        if(i%7==0){assert(c.cancel_reader());}
        else {assert(c.submit_reader(epoch));assert(c.complete_reader(epoch));}
        assert(!c.has_reader());
        if(i%13==0){assert(c.begin(i,2));assert(c.submitted(++epoch));assert(c.completed(epoch,true,true));}
    }
    assert(c.resident_count()==3);
    std::cout<<"Stage167 snapshot, reader-fence validation, immutable sorted metadata and 4000 leases PASS\n";
}
