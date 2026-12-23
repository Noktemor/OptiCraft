#include "world/chunks/Orgasm_Resident_Memory.h"
#include <cassert>
#include <iostream>
int main(){
    using namespace Chunk_Residency;
    using H=HeapKind;
    ResidentCensus<8> census;
    int ids[8]{};
    ResidentMemory first;
    first.owned[size_t(H::Blocks)]=100;
    first.owned[size_t(H::Light)]=20;
    first.shared[0]={&ids[0],1000,H::Blocks};
    first.shared[1]={&ids[1],2000,H::Mesh};
    census.add(first);census.add(first);
    assert(census.bytes[size_t(H::Blocks)]==1200&&census.bytes[size_t(H::Light)]==40);
    assert(census.bytes[size_t(H::Mesh)]==2000&&census.duplicates==2&&census.unique==2);
    for(int i=2;i<8;++i){ResidentMemory p;p.shared[0]={&ids[i],16,H::Proof};census.add(p);}
    assert(census.unique==6&&census.unclassified==32&&census.bytes[size_t(H::Proof)]==64);
    first.shared[0].bytes=999;census.add(first);assert(census.unstable);
    census.reset();assert(census.records==0&&census.duplicates==0&&census.unclassified==0&&!census.unstable);
    std::cout<<"resident allocated capacity bounded census, shared deduplication, saturation and reset PASS\n";
}
