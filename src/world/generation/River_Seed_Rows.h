#pragma once
#include <array>
#include <bit>
#include <cstdint>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

// The seed set is the union of every boundary cell and every sea cell.
// Only non-boundary seeds entirely surrounded by sea can omit queue insertion.
// Iterate row-major, matching the scalar priority-flood initialization exactly.
template<int Side> class River_Seed_Rows {
    static constexpr int Words=(Side+63)/64;
    static constexpr uint64_t Last=Side%64 ? (uint64_t{1}<<(Side%64))-1 : ~uint64_t{0};
    using Row=std::array<uint64_t,Words+2>;
    std::array<Row,Side+2> sea_{};
    static uint64_t mask(const uint16_t* p,int n,int64_t threshold){
        if(threshold<0)return 0;
        if(threshold>=65535)return n==64?~uint64_t{0}:(uint64_t{1}<<n)-1;
        uint64_t bits=0;int x=0;
#if defined(__SSE2__)
        const auto sign=_mm_set1_epi16(static_cast<int16_t>(-32768));
        const auto limit=_mm_set1_epi16(static_cast<int16_t>(uint16_t(threshold)^0x8000u));
        for(;x+16<=n;x+=16){
            const auto a=_mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p+x)),sign);
            const auto b=_mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p+x+8)),sign);
            const auto gt=_mm_packs_epi16(_mm_cmpgt_epi16(a,limit),_mm_cmpgt_epi16(b,limit));
            bits|=uint64_t(unsigned(~_mm_movemask_epi8(gt))&0xffffu)<<x;
        }
#endif
        for(;x<n;++x)bits|=uint64_t(p[x]<=threshold)<<x;
        return bits;
    }
    static uint64_t surrounded_row(const Row& r,int w){
        return (r[w]<<1 | r[w-1]>>63)&r[w]&(r[w]>>1 | r[w+1]<<63);
    }
public:
    River_Seed_Rows(const uint16_t* rank,int64_t threshold){
        for(int z=0;z<Side;++z)for(int w=0;w<Words;++w)
            sea_[z+1][w+1]=mask(rank+z*Side+w*64,w+1==Words?(Side-1)%64+1:64,threshold);
    }
    template<class F,class Claim> void for_each(F&& f,Claim&& claim)const{
        for(int z=0;z<Side;++z)for(int w=1;w<=Words;++w){
            const auto valid=w==Words?Last:~uint64_t{0};
            const uint64_t boundary=(z==0||z==Side-1)?valid:
                ((w==1?1u:0u)|(w==Words?uint64_t{1}<<((Side-1)%64):0u));
            uint64_t seeds=sea_[z+1][w]|boundary;
            if(!seeds)continue;
            claim(z,w-1,seeds);
            const uint64_t interior=surrounded_row(sea_[z],w)&surrounded_row(sea_[z+1],w)&surrounded_row(sea_[z+2],w)&~boundary;
            while(seeds){const unsigned bit=std::countr_zero(seeds);seeds&=seeds-1;
                f((w-1)*64+int(bit),z,((interior>>bit)&1u)!=0);}
        }
    }
};
