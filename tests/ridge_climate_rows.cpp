#include "world/generation/Climate_FP32.h"
#include <bit>
#include <cstdio>
#include <memory>
#include <random>

// The legacy oracle must round each operation like the canonical kernel,
// including on -march=native builds where the compiler could fuse multiply/add.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-fast-math", "fp-contract=off")
#endif
int main(){
    std::mt19937 rng(8091);size_t samples=0,rows=0,lanes=0,biomes=0,columns=0,columnLanes=0;
    for(unsigned seed=0;seed<4;++seed){
        auto t=std::make_unique<Gpu_Climate_Tables>();
        for(auto& n:t->permutation)n=rng()%2048;
        auto k=std::make_unique<Worldgen_FP32::Climate>(*t);
        if(seed==0){
            // Preserve the old canonical formula as an independent oracle.
            auto legacyShore=[](float x){float r=-x/128.f,term=1.f,sum=1.f;
                for(int i=1;i<=16;++i){term*=r/float(i);sum+=term;}
                for(int i=0;i<7;++i)sum*=sum;return sum;};
            auto legacySpread=[&](float x){float q=(k->normalized(x)-.5f)/(.14f*1.41421356237f),term=q,sum=q;
                for(int i=1;i<=48;++i){term*=(-q*q)/float(i);sum+=term/float(2*i+1);}
                return k->clamp01(.5f*(1.f+1.1283791670955125739f*sum));};
            for(int i=0;i<=65536;++i){
                const float x=-1.f+float(i)/32768.f,shore=float(i)*(18.f/65536.f);
                if(std::bit_cast<uint32_t>(k->spread(x))!=std::bit_cast<uint32_t>(legacySpread(x)))return 8;
                if(std::bit_cast<uint32_t>(k->expNegative(shore))!=std::bit_cast<uint32_t>(legacyShore(shore)))return 9;
            }
            for(float x:{-0.f,18.0001f,20.f,80.f,128.f})
                if(std::bit_cast<uint32_t>(k->expNegative(x))!=std::bit_cast<uint32_t>(legacyShore(x)))return 10;
        }
        std::array<double,193> heights{};heights.fill(-23334);
        if(k->ridgeHeightRow(0,0,4,-256,511,heights)||heights[0]!=-23334||k->ridgeHeightColumn(0,0,4,-256,511,heights)||heights[0]!=-23334)return 1; // wrong algorithm
        std::array<Worldgen_FP32::Climate::BiomeClimate,32> biome{};
        if(k->ridgeBiomeRow(0,0,biome))return 4;
        k->useRidgeNoise(true);
        for(int i=0;i<80;++i){
            int x0=i==0?-32768:i==1?32760:i==2?-33:int(rng()%20000001)-10000000;
            int z=i==0?-1:int(rng()%20000001)-10000000,step=(i%2)?1:4;
            const size_t n=(i%3==0)?193u:(i%3==1)?32u:7u;
            const bool vectorized=k->ridgeHeightRow(x0,z,step,-256,511,std::span(heights).first(n));
            for(size_t j=0;j<n;++j){
                int x=x0+int(j)*step;Worldgen_FP32::Climate::Raw raw{};
                for(int f=0;f<8;++f){
                    float before=k->sampleFieldUncached(f,float(x),float(z));
                    float after=k->sampleField(f,float(x),float(z));++samples;
                    if(std::bit_cast<uint32_t>(before)!=std::bit_cast<uint32_t>(after))return 2;
                    raw.value[f]=before;
                }
                if(vectorized && heights[j]!=int(std::floor(k->heightAt(raw,-256,511))))return 3;
                lanes+=vectorized;
            }
            rows+=vectorized;
            const int startZ=i==0?-90000000:i==1?90000000:z;
            const int startX=i==0?90000000:i==1?-90000000:x0;
            const size_t ncol=(i%4==0)?193u:(i%4==1)?64u:(i%4==2)?192u:7u;
            heights.fill(-23334);
            if(k->ridgeHeightColumn(startX,startZ,step,-256,511,std::span(heights).first(ncol))){
                ++columns;
                for(size_t j=0;j<ncol;++j){Worldgen_FP32::Climate::Raw raw{};
                    for(int f:{2,3,5,6,7})raw.value[f]=k->sampleFieldUncached(f,float(startX),float(startZ+int(j)*step));
                    if(heights[j]!=int(std::floor(k->heightAt(raw,-256,511))))return 6;
                    ++columnLanes;
                }
            }else if(heights[0]!=-23334)return 7;
            if(k->ridgeBiomeRow(x0,z,biome))
                for(size_t j=0;j<biome.size();++j){
                    const float x=float(x0+int(j)),zz=float(z);
                    const float expected[]={k->spread(k->sampleFieldUncached(0,x,zz)),k->spread(k->sampleFieldUncached(1,x,zz)),k->normalized(k->sampleFieldUncached(4,x,zz))};
                    const float actual[]={biome[j].temperature,biome[j].humidity,biome[j].weirdness};
                    for(int f=0;f<3;++f){if(std::bit_cast<uint32_t>(expected[f])!=std::bit_cast<uint32_t>(actual[f]))return 5;++biomes;}
                }
        }
    }
    std::printf("exact climate field comparisons %zu; certified vector rows %zu (%zu terrain heights), exact biome fields %zu; certified vector columns %zu (%zu terrain heights)\n",samples,rows,lanes,biomes,columns,columnLanes);
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
