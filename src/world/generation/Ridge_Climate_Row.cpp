#include "world/generation/Climate_FP32.h"
#include <type_traits>
#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__))
#include <immintrin.h>
#include <cstdlib>
#define OC_CLIMATE_AVX2 1
namespace {
using F=__m256; using I=__m256i;
#define AV __attribute__((target("avx2")))
AV F fade8(F x){
    F a=_mm256_sub_ps(_mm256_mul_ps(x,_mm256_set1_ps(6.f)),_mm256_set1_ps(15.f));
    return _mm256_mul_ps(_mm256_mul_ps(_mm256_mul_ps(x,x),x),_mm256_add_ps(_mm256_mul_ps(x,a),_mm256_set1_ps(10.f)));
}
AV F blend8(F x,F y,F t){return _mm256_add_ps(x,_mm256_mul_ps(t,_mm256_sub_ps(y,x)));}
// Exact shared hash in same-lattice SIMD batches; no change to
// the binary32 dot or interpolation operation order.
inline unsigned gradientIndex(uint32_t h){
    h=(h^(h>>16u))*0x7feb352du;
    h=(h^(h>>15u))*0x846ca68bu;
    return h>>29u;
}
inline bool sharedGradients(){
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_SHARED_GRADIENT");return !v||v[0]!='0';}();
    return enabled;
}
AV F sharedDot8(uint32_t h,F x,F z){
    constexpr float d=oc::noise::RidgeNoise::diag;
    constexpr float gx[8]={1,-1,0,0,d,d,-d,-d},gz[8]={0,0,1,-1,d,-d,d,-d};
    const auto k=gradientIndex(h);
    return _mm256_add_ps(_mm256_mul_ps(x,_mm256_set1_ps(gx[k])),_mm256_mul_ps(z,_mm256_set1_ps(gz[k])));
}
AV F dot8(I h,F x,F z){
    h=_mm256_mullo_epi32(_mm256_xor_si256(h,_mm256_srli_epi32(h,16)),_mm256_set1_epi32(0x7feb352du));
    h=_mm256_mullo_epi32(_mm256_xor_si256(h,_mm256_srli_epi32(h,15)),_mm256_set1_epi32(0x846ca68bu));
    I index=_mm256_srli_epi32(h,29); // high three bits survive final xor>>16
    using R=oc::noise::RidgeNoise; constexpr float d=R::diag;
    const F gx=_mm256_permutevar8x32_ps(_mm256_setr_ps(1,-1,0,0,d,d,-d,-d),index);
    const F gz=_mm256_permutevar8x32_ps(_mm256_setr_ps(0,0,1,-1,d,-d,d,-d),index);
    return _mm256_add_ps(_mm256_mul_ps(x,gx),_mm256_mul_ps(z,gz));
}
template<bool ScaleOctave> AV F field8Impl(I seed,F worldX,F worldZ,float freq,int octaves){
    F sum=_mm256_setzero_ps(),one=_mm256_set1_ps(1.0f);float amp=1,weight=0;
    const I sx=_mm256_set1_epi32(0x9e3779b1u),sz=_mm256_set1_epi32(0x85ebca77u);
    const bool share=sharedGradients();
    F a,b;
    // The input world coordinates are integer-valued binary32, and all
    // frequencies/octave counts are bounded normal numbers. Scaling by
    // exactly two commutes with each rounded multiply/add/subtract.
    if constexpr(ScaleOctave){
        const F x=_mm256_mul_ps(worldX,_mm256_set1_ps(freq)),z=_mm256_mul_ps(worldZ,_mm256_set1_ps(freq));
        a=_mm256_sub_ps(_mm256_mul_ps(_mm256_set1_ps(.8f),x),_mm256_mul_ps(_mm256_set1_ps(.6f),z));
        b=_mm256_add_ps(_mm256_mul_ps(_mm256_set1_ps(.6f),x),_mm256_mul_ps(_mm256_set1_ps(.8f),z));
    }
    for(int oct=0;oct<octaves;++oct){
        if constexpr(!ScaleOctave){
        const F x=_mm256_mul_ps(worldX,_mm256_set1_ps(freq)),z=_mm256_mul_ps(worldZ,_mm256_set1_ps(freq));
        a=_mm256_sub_ps(_mm256_mul_ps(_mm256_set1_ps(.8f),x),_mm256_mul_ps(_mm256_set1_ps(.6f),z));
        b=_mm256_add_ps(_mm256_mul_ps(_mm256_set1_ps(.6f),x),_mm256_mul_ps(_mm256_set1_ps(.8f),z));
        }
        F i=_mm256_floor_ps(a),j=_mm256_floor_ps(b),dx=_mm256_sub_ps(a,i),dz=_mm256_sub_ps(b,j);
        F dx1=_mm256_sub_ps(dx,one),dz1=_mm256_sub_ps(dz,one),u=fade8(dx),v=fade8(dz);
        I p=_mm256_mullo_epi32(_mm256_cvttps_epi32(i),sx),q=_mm256_xor_si256(_mm256_mullo_epi32(_mm256_cvttps_epi32(j),sz),seed);
        I p1=_mm256_add_epi32(p,sx),q1=_mm256_xor_si256(_mm256_add_epi32(_mm256_xor_si256(q,seed),sz),seed);
        F n;
        const int p0=_mm_cvtsi128_si32(_mm256_castsi256_si128(p)),q0=_mm_cvtsi128_si32(_mm256_castsi256_si128(q));
        if(share&&_mm256_movemask_epi8(_mm256_cmpeq_epi32(p,_mm256_set1_epi32(p0)))==-1&&
            _mm256_movemask_epi8(_mm256_cmpeq_epi32(q,_mm256_set1_epi32(q0)))==-1){
            // Every caller broadcasts the seed, so p1 and q1 are shared too.
            const uint32_t a0=uint32_t(p0),b0=uint32_t(q0),a1=a0+0x9e3779b1u,b1=uint32_t(_mm_cvtsi128_si32(_mm256_castsi256_si128(q1)));
            n=_mm256_mul_ps(_mm256_set1_ps(1.94f),blend8(blend8(sharedDot8(a0^b0,dx,dz),sharedDot8(a1^b0,dx1,dz),u),
                blend8(sharedDot8(a0^b1,dx,dz1),sharedDot8(a1^b1,dx1,dz1),u),v));
        }else n=_mm256_mul_ps(_mm256_set1_ps(1.94f),blend8(blend8(dot8(_mm256_xor_si256(p,q),dx,dz),dot8(_mm256_xor_si256(p1,q),dx1,dz),u),
             blend8(dot8(_mm256_xor_si256(p,q1),dx,dz1),dot8(_mm256_xor_si256(p1,q1),dx1,dz1),u),v));
        sum=_mm256_add_ps(sum,_mm256_mul_ps(n,_mm256_set1_ps(amp)));weight+=amp;amp*=.5f;
        if constexpr(ScaleOctave){a=_mm256_add_ps(a,a);b=_mm256_add_ps(b,b);}
        else freq*=2.f;
    }
    return _mm256_div_ps(sum,_mm256_set1_ps(weight));
}

AV F field8(I seed,F worldX,F worldZ,float freq,int octaves){
    static const bool scaleOctave=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_SCALE_OCTAVE");return !v||v[0]!='0';}();
    if(scaleOctave)return field8Impl<true>(seed,worldX,worldZ,freq,octaves);
    return field8Impl<false>(seed,worldX,worldZ,freq,octaves);
}

// Exact binary32 terrain reconstruction in SIMD lanes. Same operation order
// and divisions as shared/Terrain_FP32.inl; no reciprocal approximation/FMA.
AV F clamp01_8(F x){return _mm256_min_ps(_mm256_max_ps(x,_mm256_setzero_ps()),_mm256_set1_ps(1.f));}
AV F smooth_8(F a,F b,F x){
    F t=clamp01_8(_mm256_div_ps(_mm256_sub_ps(x,a),_mm256_sub_ps(b,a)));
    return _mm256_mul_ps(_mm256_mul_ps(t,t),_mm256_sub_ps(_mm256_set1_ps(3.f),_mm256_mul_ps(_mm256_set1_ps(2.f),t)));
}
AV F height8(F rawC,F rawE,F rawHill,F rawDetail,F rawM,int low,int high){
    const F one=_mm256_set1_ps(1.f);
    const F c=_mm256_min_ps(_mm256_max_ps(rawC,_mm256_set1_ps(-1.f)),one);
    const F e=clamp01_8(_mm256_add_ps(_mm256_mul_ps(rawE,_mm256_set1_ps(.5f)),_mm256_set1_ps(.5f))),m=clamp01_8(_mm256_add_ps(_mm256_mul_ps(rawM,_mm256_set1_ps(.5f)),_mm256_set1_ps(.5f)));
    constexpr float knots[]={-1.f,-.62f,-.34f,-.17f,-.06f,.10f,.38f,.70f,1.f};
    constexpr float elev[]={17.f,33.f,50.f,59.5f,65.f,71.f,81.f,93.f,107.f};
    F a=_mm256_set1_ps(knots[0]),b=_mm256_set1_ps(knots[1]),l=_mm256_set1_ps(elev[0]),h=_mm256_set1_ps(elev[1]);
    for(int i=2;i<9;++i){
        const auto select=_mm256_cmp_ps(c,_mm256_set1_ps(knots[i-1]),_CMP_GT_OQ);
        a=_mm256_blendv_ps(a,_mm256_set1_ps(knots[i-1]),select);b=_mm256_blendv_ps(b,_mm256_set1_ps(knots[i]),select);
        l=_mm256_blendv_ps(l,_mm256_set1_ps(elev[i-1]),select);h=_mm256_blendv_ps(h,_mm256_set1_ps(elev[i]),select);
    }
    const F base=_mm256_add_ps(l,_mm256_mul_ps(_mm256_sub_ps(h,l),smooth_8(a,b,c)));
    const F land=smooth_8(_mm256_set1_ps(-.32f),_mm256_set1_ps(.02f),c),rugged=_mm256_sub_ps(one,smooth_8(_mm256_set1_ps(.35f),_mm256_set1_ps(.85f),e));
    const F dist=_mm256_div_ps(_mm256_sub_ps(base,_mm256_set1_ps(63.f)),_mm256_set1_ps(11.f));
    const F r=_mm256_div_ps(_mm256_mul_ps(_mm256_set1_ps(-1.f),_mm256_mul_ps(dist,dist)),_mm256_set1_ps(128.f));
    F term=one,sum=one;
    // Terrain base is in [17,107] (including float rounding), so dist²<18.
    // |r|<=18/128. The sixth term <1.1e-8 and all later terms decrease;
    // sum stays above 0.85, half a binary32 ULP >=2^-25. Every later
    // addition rounds to the same sum, preserving the canonical 16 steps.
    static const bool shortShore=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_SHORT_SHORE");return !v||v[0]!='0';}();
    const int shoreTerms=shortShore?5:16;
    for(int i=1;i<=shoreTerms;++i){term=_mm256_mul_ps(term,_mm256_div_ps(r,_mm256_set1_ps(float(i))));sum=_mm256_add_ps(sum,term);}
    for(int i=0;i<7;++i)sum=_mm256_mul_ps(sum,sum);
    const F shore=_mm256_add_ps(_mm256_set1_ps(.30f),_mm256_mul_ps(_mm256_set1_ps(.70f),clamp01_8(_mm256_sub_ps(one,sum))));
    const F hill=_mm256_mul_ps(_mm256_mul_ps(_mm256_add_ps(_mm256_set1_ps(9.f),_mm256_mul_ps(rugged,_mm256_set1_ps(34.f))),_mm256_add_ps(_mm256_set1_ps(.30f),_mm256_mul_ps(_mm256_set1_ps(.70f),land))),shore);
    const F gate=_mm256_mul_ps(_mm256_mul_ps(_mm256_mul_ps(smooth_8(_mm256_set1_ps(.50f),_mm256_set1_ps(.80f),m),rugged),land),shore);
    const F detail=_mm256_mul_ps(_mm256_add_ps(_mm256_set1_ps(2.5f),_mm256_mul_ps(rugged,_mm256_set1_ps(5.5f))),_mm256_add_ps(_mm256_set1_ps(.35f),_mm256_mul_ps(_mm256_set1_ps(.65f),land)));
    return _mm256_min_ps(_mm256_max_ps(_mm256_add_ps(_mm256_add_ps(_mm256_add_ps(base,_mm256_mul_ps(rawHill,hill)),_mm256_mul_ps(gate,_mm256_set1_ps(235.f))),_mm256_mul_ps(rawDetail,detail)),_mm256_set1_ps(float(low)+1.f)),_mm256_set1_ps(float(high)));
}

// Temperature/humidity use the proven shortened canonical binary32 spread; each lane
// preserves the scalar recurrence, including all divisions and rounding.
AV F spread8(F x){
    const F normalized=clamp01_8(_mm256_add_ps(_mm256_mul_ps(x,_mm256_set1_ps(.5f)),_mm256_set1_ps(.5f)));
    const F t=_mm256_div_ps(_mm256_sub_ps(normalized,_mm256_set1_ps(.5f)),_mm256_set1_ps(0.14f*1.41421356237f));
    const F negSquare=_mm256_mul_ps(_mm256_mul_ps(_mm256_set1_ps(-1.f),t),t);
    F term=t,sum=t;
    // Same proven FP32 tail bound as shared/Terrain_FP32.inl.
    static const bool shortSpread=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_SHORT_SPREAD");return !v||v[0]!='0';}();
    const int spreadTerms=shortSpread?27:48;
    for(int i=1;i<=spreadTerms;++i){term=_mm256_mul_ps(term,_mm256_div_ps(negSquare,_mm256_set1_ps(float(i))));sum=_mm256_add_ps(sum,_mm256_div_ps(term,_mm256_set1_ps(float(2*i+1))));}
    return clamp01_8(_mm256_mul_ps(_mm256_set1_ps(.5f),_mm256_add_ps(_mm256_set1_ps(1.f),_mm256_mul_ps(_mm256_set1_ps(1.1283791670955125739f),sum))));
}
AV void biome8(int x,int z,std::span<Worldgen_FP32::Climate::BiomeClimate,32> out,
               const std::array<uint32_t,8>& seeds,const float* frequencies,const int* octaves){
    const auto offsets=_mm256_setr_epi32(0,1,2,3,4,5,6,7);
    for(int first=0;first<32;first+=8){
        const F wx=_mm256_cvtepi32_ps(_mm256_add_epi32(_mm256_set1_epi32(x+first),offsets)),wz=_mm256_set1_ps(float(z));
        alignas(32) float t[8],h[8],w[8];
        _mm256_store_ps(t,spread8(field8(_mm256_set1_epi32(seeds[0]),wx,wz,frequencies[0],octaves[0])));
        _mm256_store_ps(h,spread8(field8(_mm256_set1_epi32(seeds[1]),wx,wz,frequencies[1],octaves[1])));
        _mm256_store_ps(w,clamp01_8(_mm256_add_ps(_mm256_mul_ps(field8(_mm256_set1_epi32(seeds[4]),wx,wz,frequencies[4],octaves[4]),_mm256_set1_ps(.5f)),_mm256_set1_ps(.5f))));
        for(int i=0;i<8;++i)out[first+i]={t[i],h[i],w[i]};
    }
}
template<bool Vertical=false,class Word=double> AV void rows(Worldgen_FP32::Climate& climate,int x,int z,int stride,int low,int high,std::span<Word> out,
             const std::array<uint32_t,8>& seeds,const float* frequencies,const int* octaves){
    const I offsets=_mm256_mullo_epi32(_mm256_set1_epi32(stride),_mm256_setr_epi32(0,1,2,3,4,5,6,7));
    size_t first=0;
    for(;first+8<=out.size();first+=8){
        const I baseX=_mm256_set1_epi32((Vertical?z:x)+int(first)*stride);
        const F varying=_mm256_cvtepi32_ps(_mm256_add_epi32(baseX,offsets));
        F wx=Vertical?_mm256_set1_ps(float(x)):varying,wz=Vertical?varying:_mm256_set1_ps(float(z));
        F values[8];for(int f:{2,3,5,6,7})
            values[f]=field8(_mm256_set1_epi32(seeds[f]),wx,wz,frequencies[f],octaves[f]);
        static const bool vectorHeight=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_VECTOR_HEIGHT");return !v||v[0]!='0';}();
        alignas(32) float lanes[8];
        if(vectorHeight){
            const F height=height8(values[2],values[3],values[5],values[6],values[7],low,high);
            static const bool vectorStore=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_VECTOR_STORE");return !v||v[0]!='0';}();
            if(vectorStore){
                // Height is finite and clamped. Convert to the same signed
                // integer as floor(float), then to exact binary64 in SIMD.
                const I rounded=_mm256_cvttps_epi32(_mm256_floor_ps(height));
                if constexpr(std::is_same_v<Word,int32_t>)
                    _mm256_storeu_si256(reinterpret_cast<__m256i*>(out.data()+first),rounded);
                else{
                    _mm256_storeu_pd(out.data()+first,_mm256_cvtepi32_pd(_mm256_castsi256_si128(rounded)));
                    _mm256_storeu_pd(out.data()+first+4,_mm256_cvtepi32_pd(_mm256_extracti128_si256(rounded,1)));
                }
            }else{
                _mm256_store_ps(lanes,height);
                for(unsigned lane=0;lane<8;++lane)out[first+lane]=int(std::floor(lanes[lane]));
            }
        }else{
            alignas(32) float scalar[8][8];
            for(int f:{2,3,5,6,7})_mm256_store_ps(scalar[f],values[f]);
            for(unsigned lane=0;lane<8;++lane){Worldgen_FP32::Climate::Raw r{};
                for(int f:{2,3,5,6,7})r.value[f]=scalar[f][lane];
                out[first+lane]=int(std::floor(climate.heightAt(r,low,high)));
            }
        }
    }
    for(;first<out.size();++first){Worldgen_FP32::Climate::Raw r{};for(int f:{2,3,5,6,7})
        r.value[f]=climate.sampleField(f,float(x+(Vertical?0:int(first)*stride)),float(z+(Vertical?int(first)*stride:0)));
        out[first]=int(std::floor(climate.heightAt(r,low,high)));}
}
// Wide Ridge batches retain the original operations and per-point height
// policy. Whole 16-lane groups only; the AVX2/scalar tail is unmodified.
using F16=__m512; using I16=__m512i;
#define AV16 __attribute__((target("avx512f")))
AV16 F16 fade16(F16 x){
    F16 a=_mm512_sub_ps(_mm512_mul_ps(x,_mm512_set1_ps(6.f)),_mm512_set1_ps(15.f));
    return _mm512_mul_ps(_mm512_mul_ps(_mm512_mul_ps(x,x),x),_mm512_add_ps(_mm512_mul_ps(x,a),_mm512_set1_ps(10.f)));
}
AV16 F16 blend16(F16 x,F16 y,F16 t){return _mm512_add_ps(x,_mm512_mul_ps(t,_mm512_sub_ps(y,x)));}
AV16 F16 sharedDot16(uint32_t h,F16 x,F16 z){
    constexpr float d=oc::noise::RidgeNoise::diag;
    constexpr float gx[8]={1,-1,0,0,d,d,-d,-d},gz[8]={0,0,1,-1,d,-d,d,-d};
    const auto k=gradientIndex(h);
    return _mm512_add_ps(_mm512_mul_ps(x,_mm512_set1_ps(gx[k])),_mm512_mul_ps(z,_mm512_set1_ps(gz[k])));
}
AV16 F16 dot16(I16 h,F16 x,F16 z){
    h=_mm512_mullo_epi32(_mm512_xor_si512(h,_mm512_srli_epi32(h,16)),_mm512_set1_epi32(0x7feb352du));
    h=_mm512_mullo_epi32(_mm512_xor_si512(h,_mm512_srli_epi32(h,15)),_mm512_set1_epi32(0x846ca68bu));
    I16 index=_mm512_srli_epi32(h,29); // high three bits survive final xor>>16
    using R=oc::noise::RidgeNoise; constexpr float d=R::diag;
    const F16 gx=_mm512_permutexvar_ps(index,_mm512_setr_ps(1,-1,0,0,d,d,-d,-d,1,-1,0,0,d,d,-d,-d));
    const F16 gz=_mm512_permutexvar_ps(index,_mm512_setr_ps(0,0,1,-1,d,-d,d,-d,0,0,1,-1,d,-d,d,-d));
    return _mm512_add_ps(_mm512_mul_ps(x,gx),_mm512_mul_ps(z,gz));
}
template<bool ScaleOctave> AV16 F16 field16Impl(I16 seed,F16 worldX,F16 worldZ,float freq,int octaves){
    F16 sum=_mm512_setzero_ps(),one=_mm512_set1_ps(1.0f);float amp=1,weight=0;
    const I16 sx=_mm512_set1_epi32(0x9e3779b1u),sz=_mm512_set1_epi32(0x85ebca77u);
    const bool share=sharedGradients();
    F16 a,b;
    // The input world coordinates are integer-valued binary32, and all
    // frequencies/octave counts are bounded normal numbers. Scaling by
    // exactly two commutes with each rounded multiply/add/subtract.
    if constexpr(ScaleOctave){
        const F16 x=_mm512_mul_ps(worldX,_mm512_set1_ps(freq)),z=_mm512_mul_ps(worldZ,_mm512_set1_ps(freq));
        a=_mm512_sub_ps(_mm512_mul_ps(_mm512_set1_ps(.8f),x),_mm512_mul_ps(_mm512_set1_ps(.6f),z));
        b=_mm512_add_ps(_mm512_mul_ps(_mm512_set1_ps(.6f),x),_mm512_mul_ps(_mm512_set1_ps(.8f),z));
    }
    for(int oct=0;oct<octaves;++oct){
        if constexpr(!ScaleOctave){
        const F16 x=_mm512_mul_ps(worldX,_mm512_set1_ps(freq)),z=_mm512_mul_ps(worldZ,_mm512_set1_ps(freq));
        a=_mm512_sub_ps(_mm512_mul_ps(_mm512_set1_ps(.8f),x),_mm512_mul_ps(_mm512_set1_ps(.6f),z));
        b=_mm512_add_ps(_mm512_mul_ps(_mm512_set1_ps(.6f),x),_mm512_mul_ps(_mm512_set1_ps(.8f),z));
        }
        F16 i=_mm512_floor_ps(a),j=_mm512_floor_ps(b),dx=_mm512_sub_ps(a,i),dz=_mm512_sub_ps(b,j);
        F16 dx1=_mm512_sub_ps(dx,one),dz1=_mm512_sub_ps(dz,one),u=fade16(dx),v=fade16(dz);
        I16 p=_mm512_mullo_epi32(_mm512_cvttps_epi32(i),sx),q=_mm512_xor_si512(_mm512_mullo_epi32(_mm512_cvttps_epi32(j),sz),seed);
        I16 p1=_mm512_add_epi32(p,sx),q1=_mm512_xor_si512(_mm512_add_epi32(_mm512_xor_si512(q,seed),sz),seed);
        F16 n;
        const int p0=_mm_cvtsi128_si32(_mm512_castsi512_si128(p)),q0=_mm_cvtsi128_si32(_mm512_castsi512_si128(q));
        if(share&&_mm512_cmpeq_epi32_mask(p,_mm512_set1_epi32(p0))==0xffffu&&
            _mm512_cmpeq_epi32_mask(q,_mm512_set1_epi32(q0))==0xffffu){
            const uint32_t a0=uint32_t(p0),b0=uint32_t(q0),a1=a0+0x9e3779b1u,b1=uint32_t(_mm_cvtsi128_si32(_mm512_castsi512_si128(q1)));
            n=_mm512_mul_ps(_mm512_set1_ps(1.94f),blend16(blend16(sharedDot16(a0^b0,dx,dz),sharedDot16(a1^b0,dx1,dz),u),
                blend16(sharedDot16(a0^b1,dx,dz1),sharedDot16(a1^b1,dx1,dz1),u),v));
        }else n=_mm512_mul_ps(_mm512_set1_ps(1.94f),blend16(blend16(dot16(_mm512_xor_si512(p,q),dx,dz),dot16(_mm512_xor_si512(p1,q),dx1,dz),u),
             blend16(dot16(_mm512_xor_si512(p,q1),dx,dz1),dot16(_mm512_xor_si512(p1,q1),dx1,dz1),u),v));
        sum=_mm512_add_ps(sum,_mm512_mul_ps(n,_mm512_set1_ps(amp)));weight+=amp;amp*=.5f;
        if constexpr(ScaleOctave){a=_mm512_add_ps(a,a);b=_mm512_add_ps(b,b);}
        else freq*=2.f;
    }
    return _mm512_div_ps(sum,_mm512_set1_ps(weight));
}

AV16 F16 field16(I16 seed,F16 worldX,F16 worldZ,float freq,int octaves){
    static const bool scaleOctave=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_SCALE_OCTAVE");return !v||v[0]!='0';}();
    if(scaleOctave)return field16Impl<true>(seed,worldX,worldZ,freq,octaves);
    return field16Impl<false>(seed,worldX,worldZ,freq,octaves);
}

// Exact binary32 terrain reconstruction in SIMD lanes. Same operation order
// and divisions as shared/Terrain_FP32.inl; no reciprocal approximation/FMA.
AV16 F16 clamp01_16(F16 x){return _mm512_min_ps(_mm512_max_ps(x,_mm512_setzero_ps()),_mm512_set1_ps(1.f));}
AV16 F16 smooth_16(F16 a,F16 b,F16 x){
    F16 t=clamp01_16(_mm512_div_ps(_mm512_sub_ps(x,a),_mm512_sub_ps(b,a)));
    return _mm512_mul_ps(_mm512_mul_ps(t,t),_mm512_sub_ps(_mm512_set1_ps(3.f),_mm512_mul_ps(_mm512_set1_ps(2.f),t)));
}
AV16 F16 height16(F16 rawC,F16 rawE,F16 rawHill,F16 rawDetail,F16 rawM,int low,int high){
    const F16 one=_mm512_set1_ps(1.f);
    const F16 c=_mm512_min_ps(_mm512_max_ps(rawC,_mm512_set1_ps(-1.f)),one);
    const F16 e=clamp01_16(_mm512_add_ps(_mm512_mul_ps(rawE,_mm512_set1_ps(.5f)),_mm512_set1_ps(.5f))),m=clamp01_16(_mm512_add_ps(_mm512_mul_ps(rawM,_mm512_set1_ps(.5f)),_mm512_set1_ps(.5f)));
    constexpr float knots[]={-1.f,-.62f,-.34f,-.17f,-.06f,.10f,.38f,.70f,1.f};
    constexpr float elev[]={17.f,33.f,50.f,59.5f,65.f,71.f,81.f,93.f,107.f};
    F16 a=_mm512_set1_ps(knots[0]),b=_mm512_set1_ps(knots[1]),l=_mm512_set1_ps(elev[0]),h=_mm512_set1_ps(elev[1]);
    for(int i=2;i<9;++i){
        const auto select=_mm512_cmp_ps_mask(c,_mm512_set1_ps(knots[i-1]),_CMP_GT_OQ);
        a=_mm512_mask_blend_ps(select,a,_mm512_set1_ps(knots[i-1]));b=_mm512_mask_blend_ps(select,b,_mm512_set1_ps(knots[i]));
        l=_mm512_mask_blend_ps(select,l,_mm512_set1_ps(elev[i-1]));h=_mm512_mask_blend_ps(select,h,_mm512_set1_ps(elev[i]));
    }
    const F16 base=_mm512_add_ps(l,_mm512_mul_ps(_mm512_sub_ps(h,l),smooth_16(a,b,c)));
    const F16 land=smooth_16(_mm512_set1_ps(-.32f),_mm512_set1_ps(.02f),c),rugged=_mm512_sub_ps(one,smooth_16(_mm512_set1_ps(.35f),_mm512_set1_ps(.85f),e));
    const F16 dist=_mm512_div_ps(_mm512_sub_ps(base,_mm512_set1_ps(63.f)),_mm512_set1_ps(11.f));
    const F16 r=_mm512_div_ps(_mm512_mul_ps(_mm512_set1_ps(-1.f),_mm512_mul_ps(dist,dist)),_mm512_set1_ps(128.f));
    F16 term=one,sum=one;
    // Same exact small-argument bound as the eight-lane reconstruction.
    static const bool shortShore=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_SHORT_SHORE");return !v||v[0]!='0';}();
    const int shoreTerms=shortShore?5:16;
    for(int i=1;i<=shoreTerms;++i){term=_mm512_mul_ps(term,_mm512_div_ps(r,_mm512_set1_ps(float(i))));sum=_mm512_add_ps(sum,term);}
    for(int i=0;i<7;++i)sum=_mm512_mul_ps(sum,sum);
    const F16 shore=_mm512_add_ps(_mm512_set1_ps(.30f),_mm512_mul_ps(_mm512_set1_ps(.70f),clamp01_16(_mm512_sub_ps(one,sum))));
    const F16 hill=_mm512_mul_ps(_mm512_mul_ps(_mm512_add_ps(_mm512_set1_ps(9.f),_mm512_mul_ps(rugged,_mm512_set1_ps(34.f))),_mm512_add_ps(_mm512_set1_ps(.30f),_mm512_mul_ps(_mm512_set1_ps(.70f),land))),shore);
    const F16 gate=_mm512_mul_ps(_mm512_mul_ps(_mm512_mul_ps(smooth_16(_mm512_set1_ps(.50f),_mm512_set1_ps(.80f),m),rugged),land),shore);
    const F16 detail=_mm512_mul_ps(_mm512_add_ps(_mm512_set1_ps(2.5f),_mm512_mul_ps(rugged,_mm512_set1_ps(5.5f))),_mm512_add_ps(_mm512_set1_ps(.35f),_mm512_mul_ps(_mm512_set1_ps(.65f),land)));
    return _mm512_min_ps(_mm512_max_ps(_mm512_add_ps(_mm512_add_ps(_mm512_add_ps(base,_mm512_mul_ps(rawHill,hill)),_mm512_mul_ps(gate,_mm512_set1_ps(235.f))),_mm512_mul_ps(rawDetail,detail)),_mm512_set1_ps(float(low)+1.f)),_mm512_set1_ps(float(high)));
}

// Temperature/humidity use the proven shortened canonical binary32 spread; each lane
// preserves the scalar recurrence, including all divisions and rounding.
AV16 F16 spread16(F16 x){
    const F16 normalized=clamp01_16(_mm512_add_ps(_mm512_mul_ps(x,_mm512_set1_ps(.5f)),_mm512_set1_ps(.5f)));
    const F16 t=_mm512_div_ps(_mm512_sub_ps(normalized,_mm512_set1_ps(.5f)),_mm512_set1_ps(0.14f*1.41421356237f));
    const F16 negSquare=_mm512_mul_ps(_mm512_mul_ps(_mm512_set1_ps(-1.f),t),t);
    F16 term=t,sum=t;
    static const bool shortSpread=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_SHORT_SPREAD");return !v||v[0]!='0';}();
    const int spreadTerms=shortSpread?27:48;
    for(int i=1;i<=spreadTerms;++i){term=_mm512_mul_ps(term,_mm512_div_ps(negSquare,_mm512_set1_ps(float(i))));sum=_mm512_add_ps(sum,_mm512_div_ps(term,_mm512_set1_ps(float(2*i+1))));}
    return clamp01_16(_mm512_mul_ps(_mm512_set1_ps(.5f),_mm512_add_ps(_mm512_set1_ps(1.f),_mm512_mul_ps(_mm512_set1_ps(1.1283791670955125739f),sum))));
}
AV16 void biome16(int x,int z,std::span<Worldgen_FP32::Climate::BiomeClimate,32> out,
               const std::array<uint32_t,8>& seeds,const float* frequencies,const int* octaves){
    const auto offsets=_mm512_setr_epi32(0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15);
    for(int first=0;first<32;first+=16){
        const F16 wx=_mm512_cvtepi32_ps(_mm512_add_epi32(_mm512_set1_epi32(x+first),offsets)),wz=_mm512_set1_ps(float(z));
        alignas(64) float t[16],h[16],w[16];
        _mm512_store_ps(t,spread16(field16(_mm512_set1_epi32(seeds[0]),wx,wz,frequencies[0],octaves[0])));
        _mm512_store_ps(h,spread16(field16(_mm512_set1_epi32(seeds[1]),wx,wz,frequencies[1],octaves[1])));
        _mm512_store_ps(w,clamp01_16(_mm512_add_ps(_mm512_mul_ps(field16(_mm512_set1_epi32(seeds[4]),wx,wz,frequencies[4],octaves[4]),_mm512_set1_ps(.5f)),_mm512_set1_ps(.5f))));
        for(int i=0;i<16;++i)out[first+i]={t[i],h[i],w[i]};
    }
}
template<bool Vertical=false,class Word=double> AV16 void rows16(Worldgen_FP32::Climate& climate,int x,int z,int stride,int low,int high,std::span<Word> out,
             const std::array<uint32_t,8>& seeds,const float* frequencies,const int* octaves){
    const I16 offsets=_mm512_mullo_epi32(_mm512_set1_epi32(stride),_mm512_setr_epi32(0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15));
    size_t first=0;
    for(;first+16<=out.size();first+=16){
        const I16 baseX=_mm512_set1_epi32((Vertical?z:x)+int(first)*stride);
        const F16 varying=_mm512_cvtepi32_ps(_mm512_add_epi32(baseX,offsets));
        F16 wx=Vertical?_mm512_set1_ps(float(x)):varying,wz=Vertical?varying:_mm512_set1_ps(float(z));
        F16 values[8];for(int f:{2,3,5,6,7})
            values[f]=field16(_mm512_set1_epi32(seeds[f]),wx,wz,frequencies[f],octaves[f]);
        static const bool vectorHeight=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_VECTOR_HEIGHT");return !v||v[0]!='0';}();
        alignas(64) float lanes[16];
        if(vectorHeight){
            const F16 height=height16(values[2],values[3],values[5],values[6],values[7],low,high);
            static const bool vectorStore=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_VECTOR_STORE");return !v||v[0]!='0';}();
            if(vectorStore){
                const I16 rounded=_mm512_cvt_roundps_epi32(height,_MM_FROUND_TO_NEG_INF|_MM_FROUND_NO_EXC);
                if constexpr(std::is_same_v<Word,int32_t>)
                    _mm512_storeu_si512(out.data()+first,rounded);
                else{
                    _mm512_storeu_pd(out.data()+first,_mm512_cvtepi32_pd(_mm512_castsi512_si256(rounded)));
                    _mm512_storeu_pd(out.data()+first+8,_mm512_cvtepi32_pd(_mm512_extracti64x4_epi64(rounded,1)));
                }
            }else{
                _mm512_store_ps(lanes,height);
                for(unsigned lane=0;lane<16;++lane)out[first+lane]=int(std::floor(lanes[lane]));
            }
        }else{
            alignas(64) float scalar[8][16];
            for(int f:{2,3,5,6,7})_mm512_store_ps(scalar[f],values[f]);
            for(unsigned lane=0;lane<16;++lane){Worldgen_FP32::Climate::Raw r{};
                for(int f:{2,3,5,6,7})r.value[f]=scalar[f][lane];
                out[first+lane]=int(std::floor(climate.heightAt(r,low,high)));
            }
        }
    }
}
#undef AV16

}
#endif
bool Worldgen_FP32::Climate::ridgeHeightRow(int x,int z,int stride,int low,int high,std::span<double> out){
#ifdef OC_CLIMATE_AVX2
    static const bool avx=__builtin_cpu_supports("avx2");
    if(avx && ridge_noise_ && !out.empty() && out.size()<=4096 && stride>=1 && stride<=32 &&
       int64_t(x)+int64_t(out.size()-1)*stride<=INT32_MAX){
        std::array<uint32_t,8> seeds{};for(int f:{2,3,5,6,7})
            seeds[f]=(uint32_t(permutation[f*2048])|(uint32_t(permutation[f*2048+1])<<11u))^(uint32_t(f)*0xb4b82e39u);
        static const bool wide=[]{
            const char* v=std::getenv("OPTICRAFT_RIDGE_HEIGHT_AVX512");
            return __builtin_cpu_supports("avx512f")&&(!v||v[0]!='0');
        }();
        const size_t prefix=wide?out.size()&~size_t(15):0;
        if(prefix)rows16(*this,x,z,stride,low,high,out.first(prefix),seeds,frequencies,octaves);
        if(prefix<out.size())rows(*this,x+int(prefix)*stride,z,stride,low,high,out.subspan(prefix),seeds,frequencies,octaves);
        return true;
    }
#endif
    return false;
}

bool Worldgen_FP32::Climate::ridgeHeightRowInt(int x,int z,int stride,int low,int high,std::span<int32_t> out){
#ifdef OC_CLIMATE_AVX2
    static const bool avx=__builtin_cpu_supports("avx2");
    if(avx && ridge_noise_ && !out.empty() && out.size()<=4096 && stride>=1 && stride<=32 &&
       int64_t(x)+int64_t(out.size()-1)*stride<=INT32_MAX){
        std::array<uint32_t,8> seeds{};for(int f:{2,3,5,6,7})
            seeds[f]=(uint32_t(permutation[f*2048])|(uint32_t(permutation[f*2048+1])<<11u))^(uint32_t(f)*0xb4b82e39u);
        static const bool wide=[]{
            const char* v=std::getenv("OPTICRAFT_RIDGE_HEIGHT_AVX512");
            return __builtin_cpu_supports("avx512f")&&(!v||v[0]!='0');
        }();
        const size_t prefix=wide?out.size()&~size_t(15):0;
        if(prefix)rows16(*this,x,z,stride,low,high,out.first(prefix),seeds,frequencies,octaves);
        if(prefix<out.size())rows(*this,x+int(prefix)*stride,z,stride,low,high,out.subspan(prefix),seeds,frequencies,octaves);
        return true;
    }
#endif
    return false;
}

bool Worldgen_FP32::Climate::ridgeHeightColumn(int x,int z,int stride,int low,int high,std::span<double> out){
#ifdef OC_CLIMATE_AVX2
    static const bool avx=__builtin_cpu_supports("avx2");
    if(avx && ridge_noise_ && !out.empty() && out.size()<=4096 && stride>=1 && stride<=32 &&
       int64_t(z)+int64_t(out.size()-1)*stride<=INT32_MAX){
        std::array<uint32_t,8> seeds{};for(int f:{2,3,5,6,7})
            seeds[f]=(uint32_t(permutation[f*2048])|(uint32_t(permutation[f*2048+1])<<11u))^(uint32_t(f)*0xb4b82e39u);
        static const bool wide=[]{
            const char* v=std::getenv("OPTICRAFT_RIDGE_HEIGHT_AVX512");
            return __builtin_cpu_supports("avx512f")&&(!v||v[0]!='0');
        }();
        const size_t prefix=wide?out.size()&~size_t(15):0;
        if(prefix)rows16<true>(*this,x,z,stride,low,high,out.first(prefix),seeds,frequencies,octaves);
        if(prefix<out.size())rows<true>(*this,x,z+int(prefix)*stride,stride,low,high,out.subspan(prefix),seeds,frequencies,octaves);
        return true;
    }
#endif
    return false;
}

bool Worldgen_FP32::Climate::ridgeBiomeRow(int x,int z,std::span<BiomeClimate,32> out){
#ifdef OC_CLIMATE_AVX2
    static const bool enable=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_VECTOR_BIOME");return !v||v[0]!='0';}();
    static const bool avx=__builtin_cpu_supports("avx2");
    if(enable&&avx&&ridge_noise_&&int64_t(x)+31<=INT32_MAX){
        std::array<uint32_t,8> seeds{};for(int f:{0,1,4})
            seeds[f]=(uint32_t(permutation[f*2048])|(uint32_t(permutation[f*2048+1])<<11u))^(uint32_t(f)*0xb4b82e39u);
        static const bool wide=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_HEIGHT_AVX512");return __builtin_cpu_supports("avx512f")&&(!v||v[0]!='0');}();
        if(wide)biome16(x,z,out,seeds,frequencies,octaves);
        else biome8(x,z,out,seeds,frequencies,octaves);
        return true;
    }
#endif
    return false;
}
