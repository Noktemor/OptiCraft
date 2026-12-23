#include "Ridge_Ore_Row.h"
#include "RidgeNoise.hpp"
#include "Ore_Heights_Ridge.h"

#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__))
#include <immintrin.h>
#include <cstdlib>
#define OC_RIDGE_AVX2 1
#endif

namespace Ridge_Ore_Heights {
    // Adjacent voxel queries share a row of samples for each vein field.
    // Hash and interpolation order within each lane match scalar noise3.
    struct OreRow {
        std::uint32_t seed{};
        int start{}, y{}, z{};
        bool valid{};
        float value[8]{};
    };
#ifdef OC_RIDGE_AVX2
    // Eight adjacent X coordinates, exact binary32 operation order from RidgeNoise::noise3.
    // Runtime dispatch remains safe on CPUs without AVX2; no FMA or fast-math.
    template<bool normalize=true>
    __attribute__((target("avx2"),always_inline)) static inline __m256 noise8(uint32_t seed,int start,float py,float pz,
                                                       float frequency,float ox) noexcept {
        using F=__m256; using I=__m256i;
        const F x=_mm256_add_ps(_mm256_mul_ps(_mm256_cvtepi32_ps(_mm256_add_epi32(
            _mm256_set1_epi32(start),_mm256_setr_epi32(0,1,2,3,4,5,6,7))),_mm256_set1_ps(frequency)),_mm256_set1_ps(ox));
        const F z=_mm256_set1_ps(pz),y=_mm256_set1_ps(py),c8=_mm256_set1_ps(.8f),c6=_mm256_set1_ps(.6f);
        const F a=_mm256_sub_ps(_mm256_mul_ps(c8,x),_mm256_mul_ps(c6,z));
        const F r=_mm256_add_ps(_mm256_mul_ps(c6,x),_mm256_mul_ps(c8,z));
        const F b=_mm256_sub_ps(_mm256_mul_ps(c8,y),_mm256_mul_ps(c6,r));
        const F c=_mm256_add_ps(_mm256_mul_ps(c6,y),_mm256_mul_ps(c8,r));
        const F fi=_mm256_floor_ps(a),fj=_mm256_floor_ps(b),fk=_mm256_floor_ps(c);
        const F dx=_mm256_sub_ps(a,fi),dy=_mm256_sub_ps(b,fj),dz=_mm256_sub_ps(c,fk),one=_mm256_set1_ps(1.f);
        const F dx1=_mm256_sub_ps(dx,one),dy1=_mm256_sub_ps(dy,one),dz1=_mm256_sub_ps(dz,one);
        const auto fade=[&](F x) __attribute__((target("avx2"))) {
            return _mm256_mul_ps(_mm256_mul_ps(_mm256_mul_ps(x,x),x),_mm256_add_ps(_mm256_mul_ps(x,
                _mm256_sub_ps(_mm256_mul_ps(x,_mm256_set1_ps(6.f)),_mm256_set1_ps(15.f))),_mm256_set1_ps(10.f)));
        };
        const auto blend=[&](F a,F b,F t) __attribute__((target("avx2"))) {
            return _mm256_add_ps(a,_mm256_mul_ps(t,_mm256_sub_ps(b,a)));
        };
        const I sx=_mm256_set1_epi32(0x9e3779b1u),sy=_mm256_set1_epi32(0x85ebca77u),sz=_mm256_set1_epi32(0xc2b2ae3du);
        const I hx=_mm256_mullo_epi32(_mm256_cvttps_epi32(fi),sx),hy=_mm256_mullo_epi32(_mm256_cvttps_epi32(fj),sy),
                hz=_mm256_mullo_epi32(_mm256_cvttps_epi32(fk),sz);
        const I hx1=_mm256_add_epi32(hx,sx),hy1=_mm256_add_epi32(hy,sy),hz1=_mm256_add_epi32(hz,sz);
        const F u=fade(dx),v=fade(dy),w=fade(dz);
        const auto grad=[&](I h,F x,F y,F z) __attribute__((target("avx2"))) {
            h=_mm256_mullo_epi32(_mm256_xor_si256(h,_mm256_srli_epi32(h,16)),_mm256_set1_epi32(0x7feb352du));
            h=_mm256_mullo_epi32(_mm256_xor_si256(h,_mm256_srli_epi32(h,15)),_mm256_set1_epi32(0x846ca68bu));
            const I g=_mm256_srli_epi32(h,27); // last xor with h>>16 cannot change top five bits
            // Hash selects one of 32 signed gradients. Extract membership/sign from bitsets
            // in registers instead of doing 24 gathers per eight samples.
            static constexpr auto masks=[] {
                std::array<std::array<uint32_t,2>,3> m{};
                for(unsigned i=0;i<32;++i){const auto h=oc::noise::RidgeNoise::gradients3[i];
                    unsigned axis=0;for(float c:{h.x,h.y,h.z}){if(c!=0)m[axis][0]|=1u<<i;if(c<0)m[axis][1]|=1u<<i;++axis;}}
                return m;
            }();
            const I b=_mm256_sub_epi32(_mm256_set1_epi32(31),g);
            const F mag=_mm256_blendv_ps(_mm256_set1_ps(1.f),_mm256_set1_ps(oc::noise::RidgeNoise::c),
                _mm256_castsi256_ps(_mm256_cmpgt_epi32(g,_mm256_set1_epi32(23))));
            const auto coefficient=[&](unsigned axis) __attribute__((target("avx2"))) {
                const I active=_mm256_srai_epi32(_mm256_sllv_epi32(_mm256_set1_epi32(masks[axis][0]),b),31);
                const I sign=_mm256_and_si256(_mm256_set1_epi32(int(0x80000000u)),
                    _mm256_sllv_epi32(_mm256_set1_epi32(masks[axis][1]),b));
                return _mm256_castsi256_ps(_mm256_or_si256(sign,_mm256_and_si256(active,_mm256_castps_si256(mag))));
            };
            return _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(coefficient(0),x),_mm256_mul_ps(coefficient(1),y)),
                _mm256_mul_ps(coefficient(2),z));
        };
        const auto row=[&](I hy,I hz,F yy,F zz) __attribute__((target("avx2"))) {
            const I prefix=_mm256_xor_si256(_mm256_set1_epi32(seed),_mm256_xor_si256(hy,hz));
            return blend(grad(_mm256_xor_si256(prefix,hx),dx,yy,zz),grad(_mm256_xor_si256(prefix,hx1),dx1,yy,zz),u);
        };
        const F f=blend(blend(row(hy,hz,dy,dz),row(hy1,hz,dy1,dz),v),blend(row(hy,hz1,dy,dz1),row(hy1,hz1,dy1,dz1),v),w);
        const auto n=_mm256_mul_ps(_mm256_set1_ps(1.32f),f);
        if constexpr(normalize)return _mm256_add_ps(_mm256_mul_ps(n,_mm256_set1_ps(.5f)),_mm256_set1_ps(.5f));
        else return n;
    }
    __attribute__((target("avx2"))) static void fill8(float* out,uint32_t seed,int start,float py,float pz,
                                                       float frequency,float ox) noexcept {
        _mm256_storeu_ps(out,noise8(seed,start,py,pz,frequency,ox));
    }
    __attribute__((target("avx2"),always_inline)) static inline __m256i lane_bits(unsigned bits) {
        const auto lane=_mm256_setr_epi32(1,2,4,8,16,32,64,128);
        return _mm256_cmpgt_epi32(_mm256_and_si256(_mm256_set1_epi32(int(bits)),lane),_mm256_setzero_si256());
    }
    __attribute__((target("avx2"))) static void row32_avx(uint32_t seed,int x,int y,int z,const int* heights,
                     uint32_t badlands,uint32_t forest,uint16_t pending,const std::array<uint32_t,10>& ids,uint16_t* output) {
        using F=__m256;
        const auto& band=profiles[std::size_t(y-Config::world_min_y)];
        const F one=_mm256_set1_ps(1.f);
        for(int i=0;i<32;i+=8){
            const auto original=_mm256_cvtepu16_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(output+i)));
            const auto todo=_mm256_cmpeq_epi32(original,_mm256_set1_epi32(pending));
            auto remaining=unsigned(_mm256_movemask_ps(_mm256_castsi256_ps(todo)));
            if(!remaining)continue;
            const auto h=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(heights+i));
            const auto depth=_mm256_sub_epi32(h,_mm256_set1_epi32(y));
            const auto deep=_mm256_cmpgt_epi32(depth,_mm256_set1_epi32(249));
            auto chosen=_mm256_blendv_epi8(_mm256_set1_epi32(ids[0]),_mm256_set1_epi32(ids[1]),deep);
            const unsigned moss=((forest>>i)&255u) & unsigned(_mm256_movemask_ps(_mm256_castsi256_ps(
                     _mm256_cmpgt_epi32(_mm256_set1_epi32(90),depth))));
            const unsigned desert=(badlands>>i)&255u;
            const auto gold=_mm256_blendv_ps(_mm256_set1_ps(band.gold),_mm256_set1_ps(band.badlands_gold),
                                               _mm256_castsi256_ps(lane_bits(desert)));
            const bool need_core=band.iron<2.f||band.rare<2.f||band.diamond<2.f||(moss&remaining)||
                        (band.gold<2.f&&(remaining&~desert))||(band.badlands_gold<2.f&&(remaining&desert));
            const F core=need_core?noise8(seed,x+i,float(y)*.11f,float(z)*.11f,.11f,0.f):_mm256_set1_ps(.5f);
            const auto gt=[](F a,float b) __attribute__((target("avx2"))) {
                return unsigned(_mm256_movemask_ps(_mm256_cmp_ps(a,_mm256_set1_ps(b),_CMP_GT_OQ)));
            };
            const auto apply=[&](unsigned matching,uint32_t id) __attribute__((target("avx2"))) {
                matching&=remaining;
                if(matching){chosen=_mm256_blendv_epi8(chosen,_mm256_set1_epi32(id),lane_bits(matching));remaining^=matching;}
            };
            if(band.rare<2.f)apply(gt(core,band.rare),ids[2]);
            if(band.diamond<2.f)apply(gt(core,band.diamond),ids[3]);
            if(band.gold<2.f || band.badlands_gold<2.f)
                apply(unsigned(_mm256_movemask_ps(_mm256_cmp_ps(_mm256_sub_ps(one,core),gold,_CMP_GT_OQ))),ids[4]);
            if(remaining && band.copper<2.f)apply(gt(noise8(seed,x+i,float(y)*.13f-4.2f,float(z)*.13f+9.9f,.13f,31.7f),band.copper),ids[5]);
            if(remaining && band.lapis<2.f)apply(gt(noise8(seed,x+i,float(y)*.13f-12.3f,float(z)*.13f+7.4f,.13f,43.1f),band.lapis),ids[6]);
            if(remaining && band.coal<2.f)apply(gt(noise8(seed,x+i,float(y)*.13f+12.6f,float(z)*.13f+5.1f,.13f,-17.3f),band.coal),ids[7]);
            if(band.iron<2.f)apply(gt(core,band.iron),ids[8]);
            if(moss&remaining)apply(gt(core,.68855f)&moss,ids[9]);
            const auto result=_mm256_blendv_epi8(original,chosen,todo);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(output+i),
                _mm_packus_epi32(_mm256_castsi256_si128(result),_mm256_extracti128_si256(result,1)));
        }
    }
    template<bool normalize=true>
    __attribute__((target("avx512f"),always_inline)) static inline __m512 noise16(uint32_t seed,int start,float py,float pz,
                                                       float frequency,float ox) noexcept {
        using F=__m512; using I=__m512i;
        const F x=_mm512_add_ps(_mm512_mul_ps(_mm512_cvtepi32_ps(_mm512_add_epi32(
            _mm512_set1_epi32(start),_mm512_setr_epi32(0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15))),_mm512_set1_ps(frequency)),_mm512_set1_ps(ox));
        const F z=_mm512_set1_ps(pz),y=_mm512_set1_ps(py),c8=_mm512_set1_ps(.8f),c6=_mm512_set1_ps(.6f);
        const F a=_mm512_sub_ps(_mm512_mul_ps(c8,x),_mm512_mul_ps(c6,z));
        const F r=_mm512_add_ps(_mm512_mul_ps(c6,x),_mm512_mul_ps(c8,z));
        const F b=_mm512_sub_ps(_mm512_mul_ps(c8,y),_mm512_mul_ps(c6,r));
        const F c=_mm512_add_ps(_mm512_mul_ps(c6,y),_mm512_mul_ps(c8,r));
        const F fi=_mm512_floor_ps(a),fj=_mm512_floor_ps(b),fk=_mm512_floor_ps(c);
        const F dx=_mm512_sub_ps(a,fi),dy=_mm512_sub_ps(b,fj),dz=_mm512_sub_ps(c,fk),one=_mm512_set1_ps(1.f);
        const F dx1=_mm512_sub_ps(dx,one),dy1=_mm512_sub_ps(dy,one),dz1=_mm512_sub_ps(dz,one);
        const auto fade=[&](F x) __attribute__((target("avx512f"))) {
            return _mm512_mul_ps(_mm512_mul_ps(_mm512_mul_ps(x,x),x),_mm512_add_ps(_mm512_mul_ps(x,
                _mm512_sub_ps(_mm512_mul_ps(x,_mm512_set1_ps(6.f)),_mm512_set1_ps(15.f))),_mm512_set1_ps(10.f)));
        };
        const auto blend=[&](F a,F b,F t) __attribute__((target("avx512f"))) {
            return _mm512_add_ps(a,_mm512_mul_ps(t,_mm512_sub_ps(b,a)));
        };
        const I sx=_mm512_set1_epi32(0x9e3779b1u),sy=_mm512_set1_epi32(0x85ebca77u),sz=_mm512_set1_epi32(0xc2b2ae3du);
        const I hx=_mm512_mullo_epi32(_mm512_cvttps_epi32(fi),sx),hy=_mm512_mullo_epi32(_mm512_cvttps_epi32(fj),sy),
                hz=_mm512_mullo_epi32(_mm512_cvttps_epi32(fk),sz);
        const I hx1=_mm512_add_epi32(hx,sx),hy1=_mm512_add_epi32(hy,sy),hz1=_mm512_add_epi32(hz,sz);
        const F u=fade(dx),v=fade(dy),w=fade(dz);
        const auto grad=[&](I h,F x,F y,F z) __attribute__((target("avx512f"))) {
            h=_mm512_mullo_epi32(_mm512_xor_si512(h,_mm512_srli_epi32(h,16)),_mm512_set1_epi32(0x7feb352du));
            h=_mm512_mullo_epi32(_mm512_xor_si512(h,_mm512_srli_epi32(h,15)),_mm512_set1_epi32(0x846ca68bu));
            const I g=_mm512_srli_epi32(h,27); // last xor with h>>16 cannot change top five bits
            // Two 16-entry vectors implement the exact 32-way gradient table.
            // AVX-512F register lookup avoids gathers and preserves coefficients.
            static constexpr auto table=[] {
                std::array<std::array<float,32>,3> out{};
                for(unsigned i=0;i<32;++i){const auto g=oc::noise::RidgeNoise::gradients3[i];out[0][i]=g.x;out[1][i]=g.y;out[2][i]=g.z;}
                return out;
            }();
            const auto coeff=[&](unsigned axis) __attribute__((target("avx512f"))) {
                return _mm512_permutex2var_ps(_mm512_loadu_ps(table[axis].data()),g,_mm512_loadu_ps(table[axis].data()+16));
            };
            return _mm512_add_ps(_mm512_add_ps(_mm512_mul_ps(coeff(0),x),_mm512_mul_ps(coeff(1),y)),_mm512_mul_ps(coeff(2),z));
        };
        const auto row=[&](I hy,I hz,F yy,F zz) __attribute__((target("avx512f"))) {
            const I prefix=_mm512_xor_si512(_mm512_set1_epi32(seed),_mm512_xor_si512(hy,hz));
            return blend(grad(_mm512_xor_si512(prefix,hx),dx,yy,zz),grad(_mm512_xor_si512(prefix,hx1),dx1,yy,zz),u);
        };
        const F f=blend(blend(row(hy,hz,dy,dz),row(hy1,hz,dy1,dz),v),blend(row(hy,hz1,dy,dz1),row(hy1,hz1,dy1,dz1),v),w);
        const auto n=_mm512_mul_ps(_mm512_set1_ps(1.32f),f);
        if constexpr(normalize)return _mm512_add_ps(_mm512_mul_ps(n,_mm512_set1_ps(.5f)),_mm512_set1_ps(.5f));
        else return n;
    }
    __attribute__((target("avx512f"))) static void row32_avx512(uint32_t seed,int x,int y,int z,const int* heights,
                     uint32_t badlands,uint32_t forest,uint16_t pending,const std::array<uint32_t,10>& ids,uint16_t* output) {
        using F=__m512;
        const auto& band=profiles[std::size_t(y-Config::world_min_y)];
        const F one=_mm512_set1_ps(1.f);
        for(int i=0;i<32;i+=16){
            const auto original=_mm512_cvtepu16_epi32(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(output+i)));
            const auto todo=_mm512_cmpeq_epi32_mask(original,_mm512_set1_epi32(pending));
            auto remaining=unsigned(todo);
            if(!remaining)continue;
            const auto h=_mm512_loadu_si512(reinterpret_cast<const __m512i*>(heights+i));
            const auto depth=_mm512_sub_epi32(h,_mm512_set1_epi32(y));
            const auto deep=_mm512_cmpgt_epi32_mask(depth,_mm512_set1_epi32(249));
            auto chosen=_mm512_mask_blend_epi32(deep,_mm512_set1_epi32(ids[0]),_mm512_set1_epi32(ids[1]));
            const unsigned moss=((forest>>i)&65535u) & unsigned(_mm512_cmpgt_epi32_mask(_mm512_set1_epi32(90),depth));
            const unsigned desert=(badlands>>i)&65535u;
            const auto gold=_mm512_mask_blend_ps(__mmask16(desert),_mm512_set1_ps(band.gold),_mm512_set1_ps(band.badlands_gold));
            const bool need_core=band.iron<2.f||band.rare<2.f||band.diamond<2.f||(moss&remaining)||
                        (band.gold<2.f&&(remaining&~desert))||(band.badlands_gold<2.f&&(remaining&desert));
            const F core=need_core?noise16(seed,x+i,float(y)*.11f,float(z)*.11f,.11f,0.f):_mm512_set1_ps(.5f);
            const auto gt=[](F a,float b) __attribute__((target("avx512f"))) {
                return unsigned(_mm512_cmp_ps_mask(a,_mm512_set1_ps(b),_CMP_GT_OQ));
            };
            const auto apply=[&](unsigned matching,uint32_t id) __attribute__((target("avx512f"))) {
                matching&=remaining;
                if(matching){chosen=_mm512_mask_mov_epi32(chosen,__mmask16(matching),_mm512_set1_epi32(id));remaining^=matching;}
            };
            if(band.rare<2.f)apply(gt(core,band.rare),ids[2]);
            if(band.diamond<2.f)apply(gt(core,band.diamond),ids[3]);
            if(band.gold<2.f || band.badlands_gold<2.f)
                apply(unsigned(_mm512_cmp_ps_mask(_mm512_sub_ps(one,core),gold,_CMP_GT_OQ)),ids[4]);
            if(remaining && band.copper<2.f)apply(gt(noise16(seed,x+i,float(y)*.13f-4.2f,float(z)*.13f+9.9f,.13f,31.7f),band.copper),ids[5]);
            if(remaining && band.lapis<2.f)apply(gt(noise16(seed,x+i,float(y)*.13f-12.3f,float(z)*.13f+7.4f,.13f,43.1f),band.lapis),ids[6]);
            if(remaining && band.coal<2.f)apply(gt(noise16(seed,x+i,float(y)*.13f+12.6f,float(z)*.13f+5.1f,.13f,-17.3f),band.coal),ids[7]);
            if(band.iron<2.f)apply(gt(core,band.iron),ids[8]);
            if(moss&remaining)apply(gt(core,.68855f)&moss,ids[9]);
            const auto result=_mm512_mask_blend_epi32(todo,original,chosen);
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(output+i),_mm512_cvtusepi32_epi16(result));
        }
    }
#endif
    static void fillRow(OreRow& row,const oc::noise::RidgeNoise& noise,int start,int y,int z,
                        float frequency,float ox,float oy,float oz) noexcept {
        row.valid=true;
        row.start=start;
        row.y=y;
        row.z=z;
        row.seed=noise.seed;
        const float py=float(y)*frequency+oy, pz=float(z)*frequency+oz;
#ifdef OC_RIDGE_AVX2
        static const bool avx=__builtin_cpu_supports("avx2");
        if(avx){fill8(row.value,noise.seed,start,py,pz,frequency,ox);return;}
#endif
        for(int i=0;i<8;++i){
            const float px=float(start+i)*frequency+ox;
            row.value[i]=noise.noise3(px,py,pz)*.5f+.5f;
        }
    }
    template<int Field>
    inline float oreContent(const oc::noise::RidgeNoise& noise,int x,int y,int z) noexcept {
        static_assert(Field>=0 && Field<4);
        static constexpr float frequency=Field==0 ? .11f : .13f;
        static constexpr float ox[]={0.f,31.7f,43.1f,-17.3f};
        static constexpr float oy[]={0.f,-4.2f,-12.3f,12.6f};
        static constexpr float oz[]={0.f,9.9f,7.4f,5.1f};
        static thread_local OreRow row;
        const int start=x & ~7;
        if(!row.valid || row.start!=start || row.y!=y || row.z!=z || row.seed!=noise.seed){
            fillRow(row,noise,start,y,z,frequency,ox[Field],oy[Field],oz[Field]);
        }
        return row.value[x-start];
    }
    uint32_t layeredMaterial(std::uint32_t seed,int x,int y,int z,int depth,bool badlands,bool forest,
                                     const std::array<uint32_t,10>& ids) {
        const oc::noise::RidgeNoise noise{seed};
        const auto stone=ids[depth>=250?1:0];
        if(y<Config::world_min_y || y>Config::world_max_y)return stone;
        const auto& bands=Ridge_Ore_Heights::profiles[std::size_t(y-Config::world_min_y)];
        const float gold=badlands?bands.badlands_gold:bands.gold;
        const bool mossy=forest && depth<90;
        // Main field is shared by iron, precious ores and mossy stone.
        // Different veins remain spatially coherent at all chunk borders.
        const bool need_core=bands.iron<2.f || gold<2.f || bands.diamond<2.f || bands.rare<2.f || mossy;
        const float core=need_core ? oreContent<0>(noise,x,y,z) : 0.5f;
        if(core>bands.rare)return ids[2];
        if(core>bands.diamond)return ids[3];
        // Use the opposite tail so overlapping diamond and gold bands do not
        // erase gold. It costs no extra noise sample.
        if(1.f-core>gold)return ids[4];
        if(bands.copper<2.f && oreContent<1>(noise,x,y,z)>bands.copper)return ids[5];
        if(bands.lapis<2.f && oreContent<2>(noise,x,y,z)>bands.lapis)return ids[6];
        if(bands.coal<2.f && oreContent<3>(noise,x,y,z)>bands.coal)return ids[7];
        if(core>bands.iron)return ids[8];
        return mossy && core>0.68855f ? ids[9] : stone;
    }

    bool row32_fast() noexcept {
#ifdef OC_RIDGE_AVX2
        static const bool avx=__builtin_cpu_supports("avx2");
        return avx;
#else
        return false;
#endif
    }
    void layeredRow32(uint32_t seed,int x,int y,int z,const int* heights,
                     uint32_t badlands,uint32_t forest,uint16_t pending,const std::array<uint32_t,10>& ids,uint16_t* output) {
#ifdef OC_RIDGE_AVX2
        if(row32_fast()&&y>=Config::world_min_y&&y<=Config::world_max_y){
            static const bool wide=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_ORE_AVX512");return __builtin_cpu_supports("avx512f")&&(!v||v[0]!='0');}();
            if(wide)row32_avx512(seed,x,y,z,heights,badlands,forest,pending,ids,output);
            else row32_avx(seed,x,y,z,heights,badlands,forest,pending,ids,output);
            return;
        }
#endif
        for(int i=0;i<32;++i)if(output[i]==pending)output[i]=uint16_t(layeredMaterial(seed,x+i,y,z,heights[i]-y,
                      (badlands>>i)&1u,(forest>>i)&1u,ids));
    }

#ifdef OC_RIDGE_AVX2
    __attribute__((target("avx2"))) static void nether32_avx(float* out,uint32_t large,uint32_t detail,int x,int y,int z) {
        const float fy=float(y);
        const float boundary=std::max(0.0f,(24.0f-fy)*.033333335f)+std::max(0.0f,(fy-485.0f)*.045454547f);
        for(int i=0;i<32;i+=8){
            const auto a=noise8<false>(large,x+i,fy*.028f,float(z)*.027f,.027f,0.f);
            const auto b=noise8<false>(detail,x+i,fy*.075f,float(z)*.075f,.075f,0.f);
            const auto d=_mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(a,_mm256_set1_ps(.78f)),
                _mm256_mul_ps(b,_mm256_set1_ps(.22f))),_mm256_set1_ps(boundary*.70f));
            _mm256_storeu_ps(out+i,d);
        }
    }
#endif
    bool netherDensity32(float* out,uint32_t large,uint32_t detail,int x,int y,int z) {
#ifdef OC_RIDGE_AVX2
        if(row32_fast()){nether32_avx(out,large,detail,x,y,z);return true;}
#endif
        return false;
    }
}
