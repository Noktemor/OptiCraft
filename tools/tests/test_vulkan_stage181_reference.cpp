#include "world/generation/Gpu_Village_Parity_Reference.h"
#include <cassert>
#include <iostream>
#include <vector>
using namespace Gpu_Village_Parity_Reference;
int main(){
    std::vector<uint16_t> blocks(voxels,0);
    std::vector<uint8_t> meta(voxels,0);
    blocks[0]=5;blocks[1]=65000;blocks[voxels-1]=33;
    meta[0]=7;meta[3]=255;meta[voxels-1]=128;
    assert(world_token(123,77,1)!=world_token(123,78,1));
    assert(world_token(123,77,1)!=world_token(124,77,1));
    assert(world_token(123,77,1)!=world_token(123,77,2));
    Reference r;r.chunk={-11,2,-7};r.sourceTicket=19;r.worldEpoch=255;r.cpuFinalized=true;
    assert(pack(blocks,meta,r));
    assert(r.packed[0]==(uint32_t(65000)<<16|5u));
    assert(r.packed[blockWords-1]>>16==33);
    assert(r.packed[blockWords]==(255u<<24|7u));
    assert(r.packed.back()>>24==128);
    assert(r.validFor({-11,2,-7},19,255));
    assert(!r.validFor({-12,2,-7},19,255));
    assert(!r.validFor({-11,2,-7},20,255));
    assert(!r.validFor({-11,2,-7},19,254));
    r.cpuFinalized=false;assert(!r.validFor({-11,2,-7},19,255));
    Packed output{};
    assert(!pack(std::span<const uint16_t>(blocks).first(voxels-1),meta,output));
    assert(!pack(blocks,std::span<const uint8_t>(meta).first(voxels-1),output));
    std::cout << "Stage181: packed CPU parity oracle and stale-chunk guards PASS\n";
}
