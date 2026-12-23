#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <algorithm>

namespace Chunk_Residency {
enum class HeapKind:uint8_t{Blocks,Light,Height,Mesh,Proof,Count};
struct SharedHeap {
    const void* identity=nullptr;
    size_t bytes=0;
    HeapKind kind=HeapKind::Blocks;
};
struct ResidentMemory {
    std::array<size_t,size_t(HeapKind::Count)> owned{};
    std::array<SharedHeap,4> shared{};
};

// Bounded census of allocated capacities, not logical vector size or RSS.
// Count shared allocation identities once. At saturation retain a lower
// bound and a separate upper amount for unclassified references.
template<size_t Capacity=16384>
class ResidentCensus {
    static_assert(Capacity&&!(Capacity&(Capacity-1)));
    struct Seen{const void* key=nullptr;size_t bytes=0;};
    std::array<Seen,Capacity> seen_{};
    static size_t hash(const void* p)noexcept {
        uint64_t v=uint64_t(reinterpret_cast<uintptr_t>(p));
        v^=v>>30;v*=0xbf58476d1ce4e5b9ULL;v^=v>>27;v*=0x94d049bb133111ebULL;v^=v>>31;
        return size_t(v)&(Capacity-1);
    }
public:
    std::array<uint64_t,size_t(HeapKind::Count)> bytes{};
    uint64_t unclassified=0,duplicates=0,unique=0,records=0;
    bool unstable=false;
    void reset()noexcept{seen_={};bytes={};unclassified=duplicates=unique=records=0;unstable=false;}
    void add(const ResidentMemory& p)noexcept{
        ++records;
        for(size_t i=0;i<bytes.size();++i)bytes[i]+=p.owned[i];
        for(auto ref:p.shared){
            if(!ref.identity||!ref.bytes)continue;
            size_t slot=hash(ref.identity);bool found=false;
            for(size_t n=0;n<Capacity;++n,slot=(slot+1)&(Capacity-1)){
                auto& s=seen_[slot];
                if(s.key==ref.identity){
                    ++duplicates;found=true;
                    if(s.bytes!=ref.bytes)unstable=true;
                    break;
                }
                if(!s.key){
                    if(unique>=Capacity*3/4)break;
                    s={ref.identity,ref.bytes};++unique;bytes[size_t(ref.kind)]+=ref.bytes;found=true;break;
                }
            }
            if(!found)unclassified+=ref.bytes;
        }
    }
};
}
