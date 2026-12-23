#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#if defined(__AVX2__) || defined(__SSE4_1__)
#include <immintrin.h>
#endif
namespace River_Detail {
// Exact modulo representation of signed integer heights. The caller must
// check the accumulated sampled extrema against its certified domain
// before interpreting any rank. Strides are in elements, never bytes.
inline void normalize_anchor_rect(const int32_t* src,size_t srcStride,uint16_t* dst,size_t dstStride,
        size_t width,size_t rows,int32_t base,int& minimum,int& maximum) noexcept {
#if defined(__AVX2__)
    const auto vb=_mm256_set1_epi32(base),vmask=_mm256_set1_epi32(65535);
    auto lo=_mm256_set1_epi32(minimum),hi=_mm256_set1_epi32(maximum);
#elif defined(__SSE4_1__)
    const auto vb=_mm_set1_epi32(base),vmask=_mm_set1_epi32(65535);
    auto lo=_mm_set1_epi32(minimum),hi=_mm_set1_epi32(maximum);
#endif
    for(size_t row=0;row<rows;++row){
        const auto* in=src+row*srcStride;auto* out=dst+row*dstStride;
        size_t x=0;
#if defined(__AVX2__)
        for(;x+16<=width;x+=16){
            auto a=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(in+x));
            auto b=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(in+x+8));
            lo=_mm256_min_epi32(lo,_mm256_min_epi32(a,b));hi=_mm256_max_epi32(hi,_mm256_max_epi32(a,b));
            a=_mm256_and_si256(_mm256_sub_epi32(a,vb),vmask);b=_mm256_and_si256(_mm256_sub_epi32(b,vb),vmask);
            const auto packed=_mm256_permute4x64_epi64(_mm256_packus_epi32(a,b),0xd8);
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(out+x),packed);
        }
#elif defined(__SSE4_1__)
        for(;x+8<=width;x+=8){
            auto a=_mm_loadu_si128(reinterpret_cast<const __m128i*>(in+x));
            auto b=_mm_loadu_si128(reinterpret_cast<const __m128i*>(in+x+4));
            lo=_mm_min_epi32(lo,_mm_min_epi32(a,b));hi=_mm_max_epi32(hi,_mm_max_epi32(a,b));
            a=_mm_and_si128(_mm_sub_epi32(a,vb),vmask);b=_mm_and_si128(_mm_sub_epi32(b,vb),vmask);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(out+x),_mm_packus_epi32(a,b));
        }
#endif
        for(;x<width;++x){
            const int v=in[x];minimum=std::min(minimum,v);maximum=std::max(maximum,v);
            out[x]=uint16_t(uint32_t(v)-uint32_t(base));
        }
    }
#if defined(__AVX2__)
    alignas(32) int lows[8],highs[8];
    _mm256_store_si256(reinterpret_cast<__m256i*>(lows),lo);_mm256_store_si256(reinterpret_cast<__m256i*>(highs),hi);
    for(int i=0;i<8;++i){minimum=std::min(minimum,lows[i]);maximum=std::max(maximum,highs[i]);}
#elif defined(__SSE4_1__)
    alignas(16) int lows[4],highs[4];
    _mm_store_si128(reinterpret_cast<__m128i*>(lows),lo);_mm_store_si128(reinterpret_cast<__m128i*>(highs),hi);
    for(int i=0;i<4;++i){minimum=std::min(minimum,lows[i]);maximum=std::max(maximum,highs[i]);}
#endif
}
}
