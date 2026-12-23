#pragma once
#include <bit>
#include <cstddef>
#include <cstdint>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace River_Detail {
// Classify the exact integral depression predicate, emitting row-major
// candidates while a bounded sparse list remains worthwhile. The full
// classification remains valid after the caller switches to dense traversal.
template<class Mark>
void classify_basin_seeds(const uint16_t* ground,const uint16_t* filled,uint16_t* basin,
        size_t count,int64_t sea,bool& sparse,Mark mark) {
    constexpr uint16_t noBasin=UINT16_MAX,notDepression=UINT16_MAX-1;
    size_t i=0;
#if defined(__SSE2__)
    const auto sign=_mm_set1_epi16(static_cast<int16_t>(-32768));
    const auto seaLimit=_mm_set1_epi16(static_cast<int16_t>(uint16_t(sea)^0x8000u));
    const auto notDep=_mm_set1_epi16(-2),all=_mm_set1_epi16(-1),zero=_mm_setzero_si128();
    for(;i+16<=count;i+=16){
        const auto dep=[&](size_t n){
            auto g=_mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(ground+n)),sign);
            auto f=_mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(filled+n)),sign);
            auto above=sea<0?all:sea>=65535?zero:_mm_cmpgt_epi16(g,seaLimit);
            return _mm_and_si128(above,_mm_cmpgt_epi16(f,g));
        };
        const auto a=dep(i),b=dep(i+8);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(basin+i),_mm_or_si128(a,notDep));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(basin+i+8),_mm_or_si128(b,notDep));
        unsigned bits=unsigned(_mm_movemask_epi8(_mm_packs_epi16(a,b)));
        while(sparse&&bits){auto bit=std::countr_zero(bits);bits&=bits-1;mark(i+bit);}
    }
#endif
    for(;i<count;++i){
        bool dep=ground[i]>sea&&filled[i]>ground[i];
        basin[i]=dep?noBasin:notDepression;
        if(sparse&&dep)mark(i);
    }
}
}
