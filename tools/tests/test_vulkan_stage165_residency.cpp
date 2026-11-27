#include "world/generation/Gpu_Village_Tile_Residency.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>
namespace V=Gpu_Village_Tile_Residency;
int main(){
    try{V::Atlas invalid(0);assert(false);}catch(const std::invalid_argument&){}
    try{V::Atlas invalid(4097);assert(false);}catch(const std::invalid_argument&){}
    V::Atlas a(3);
    auto t0=a.request(-1,-1);assert(t0 && t0->slot==0);
    auto t1=a.request(3,2);assert(t1 && t1->slot==1);
    assert(!a.request(3,2)); // no duplicate pending writer
    assert(!a.request(3125000,0)); // outside allowed world coordinates
    assert(!a.submit_upload(*t0,0) && a.submit_upload(*t0,2));
    assert(a.submit_upload(*t1,4));
    assert(a.advance(1));assert(a.resident_count()==0);
    assert(a.advance(2));assert(!a.ready(-1,-1));
    assert(!a.certify(*t1,true));assert(a.certify(*t0,true));assert(a.ready(-1,-1));assert(!a.ready(3,2));
    auto snapshot=a.snapshot(8);assert(snapshot && snapshot->tiles.size()==1 && snapshot->tiles[0].slot==0);
    assert(!a.snapshot(2));
    // Replacement never mutates the slot held by the first reader.
    auto replacement=a.request(-1,-1);assert(replacement && replacement->slot==2);
    assert(a.submit_upload(*replacement,5));assert(a.advance(5));
    assert(a.certify(*t1,true));assert(a.certify(*replacement,true));
    assert(a.ready(-1,-1) && a.ready(3,2));
    auto s=a.snapshot(10);assert(s && s->tiles.size()==2 && s->tiles[0].slot==2 && s->tiles[1].slot==1);
    assert(Gpu_Village_Terrain_Bridge::valid_tiles(s->tiles,s->atlas_capacity));
    assert(!a.request(10,10)); // old slot is pinned by reader 8
    assert(!a.advance(4));assert(a.advance(8));
    auto t_free=a.request(10,10);assert(t_free && t_free->slot==0); // retired slot reused
    auto t2=a.request(12,12);assert(!t2); // only 3 slots, still consumed
    assert(a.evict(10,10)); // cancels reserved slot immediately
    t2=a.request(12,12);assert(t2 && t2->slot==0);
    assert(!a.submit_upload(*t0,11)); // generation checked after reuse
    assert(a.submit_upload(*t2,14));
    assert(a.evict(12,12)); // in-flight upload must not be recycled early
    assert(!a.request(12,12)); // no safe free slot until fence 14
    assert(a.advance(13));assert(!a.request(12,12));
    assert(a.advance(14));t2=a.request(12,12);assert(t2 && t2->slot==0);
    assert(a.submit_upload(*t2,17));assert(a.advance(17));assert(a.certify(*t2,true));
    assert(a.evict(3,2)); // slot 1 pinned by reader 10, already complete
    assert(a.evict(-1,-1));
    assert(a.advance(17));
    auto vacant=a.snapshot(18);assert(vacant && vacant->tiles.size()==1 && vacant->tiles[0].slot==0);
    assert(a.evict(12,12));assert(a.advance(18));
    auto empty=a.snapshot(19);assert(empty && empty->tiles.empty());
    auto ext=a.request(-3125000,-3125000);assert(ext); // negative exact boundary
    assert(a.evict(-3125000,-3125000));
    // Failed GPU Status.flags certificate cannot replace a valid tile.
    V::Atlas c(2);
    auto original=c.request(4,-4);assert(original && c.submit_upload(*original,2));
    assert(c.advance(2));assert(!c.ready(4,-4)); // no implicit publication
    assert(c.certify(*original,true));
    auto failed=c.request(4,-4);assert(failed && failed->slot!=original->slot);
    assert(c.submit_upload(*failed,5));assert(c.advance(5));
    assert(c.ready(4,-4));assert(c.certify(*failed,false));
    assert(c.ready(4,-4));
    auto rollback=c.snapshot(6);assert(rollback && rollback->tiles.size()==1);
    assert(rollback->tiles[0].slot==original->slot);
    assert(!c.certify(*failed,true));
    // Randomized pressure: mixed updates, cancellations, read snapshots, fences.
    V::Atlas b(64);uint64_t clock=0;uint32_t seen=0;
    for(int round=0;round<6000;++round){
        int x=(round*37)%101-50,z=(round*53)%101-50;
        auto t=b.request(x,z);
        if(t){
            ++seen;assert(b.submit_upload(*t,++clock));
            if(round%11==0)assert(b.evict(x,z));
        }
        if(round%3==0){assert(b.advance(clock));auto snap=b.snapshot(++clock);assert(snap);
            assert(Gpu_Village_Terrain_Bridge::valid_tiles(snap->tiles,b.capacity()));
            for(auto v:snap->tiles)assert(v.slot<b.capacity());
        }
        if(round%2==0)assert(b.advance(clock));
        assert(b.advance(clock));
        if(t) b.certify(*t,round%17!=0);
        if(round%2==0)b.evict(x,z);
    }
    assert(b.advance(clock));assert(seen>100);
    std::cout<<"Stage165 residency: 3-slot fence reuse, replacement, ABA, cancellation, sparse slots, 6000 pressure steps PASS\n";
}
