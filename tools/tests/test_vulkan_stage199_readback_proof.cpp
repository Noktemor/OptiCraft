#include "world/generation/Gpu_Village_Readback_Proof.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <vector>
using namespace Gpu_Village_Readback_Proof;
int main(){
    Reference ref;
    ref.chunk={-37,2,144}; ref.sourceTicket=41; ref.worldEpoch=7;
    ref.cpuFinalized=true;
    for(size_t i=0;i<ref.packed.size();++i)
        ref.packed[i]=static_cast<uint32_t>((i*26771u)^(i>>1u)^0xA672E452u);
    // Must check all 24 576 words, including every metadata word.
    std::vector<uint32_t> result(ref.packed.begin(),ref.packed.end());
    auto proof=verify(ref,43,result);
    assert(proof && proof->validFor(ref.chunk,41,43,7));
    assert(!proof->validFor(ref.chunk,41,44,7));
    assert(!proof->validFor(ref.chunk,41,43,8));
    assert(!proof->validFor({ref.chunk.x+1,ref.chunk.y,ref.chunk.z},41,43,7));
    assert(!verify(ref,41,result));
    assert(!verify(ref,0,result));
    assert(!verify(ref,43,std::span<const uint32_t>(result.data(),result.size()-1)));
    for(size_t i=0;i<result.size();++i){
        auto old=result[i];result[i]^=0x80000001u;
        assert(!verify(ref,43,result));
        result[i]=old;
    }
    // Reuse old proof is forbidden after target revision, source, or world reset.
    assert(std::equal(proof->packed.begin(),proof->packed.end(),result.begin()));
    ref.cpuFinalized=false;assert(!verify(ref,43,result));
    ref.cpuFinalized=true;ref.sourceTicket=0;assert(!verify(ref,43,result));
    ref.sourceTicket=41;ref.worldEpoch=0;assert(!verify(ref,43,result));
    return 0;
}
