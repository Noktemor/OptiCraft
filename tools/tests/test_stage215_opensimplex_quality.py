#!/usr/bin/env python3
"""Stage215: production CPU ore selection, V1 vs V3, with real OpenSimplex2S.

Uses the *unmodified production function body* extracted from World_Generator.cpp,
compiled against the actual OpenSimplex2S C implementation. This is a focused
material parity regression, not a complete saved-world/renderer integration test.
"""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / 'src/world/generation/World_Generator.cpp').read_text()
start = source.index('Block_Types World_Generator::subsurface_block_for(')
end = source.index('Block_Types World_Generator::block_in_column(', start)
production = source[start:end]
block_header = (ROOT / 'src/world/blocks/Block_Types.h').read_text()
block_enum = block_header[block_header.index('enum class Block_Types :'):block_header.index('};',block_header.index('enum class Block_Types :'))+2]
biome_header = (ROOT / 'src/world/generation/World_Generator.h').read_text()
biome_enum = biome_header[biome_header.index('enum class Biome_Id :'):biome_header.index('};',biome_header.index('enum class Biome_Id :'))+2]
assert 'm_generation_algorithm==2' in production and 'm_caves.noise3(' in production
assert 'm_generation_algorithm!=2' in source
assert 'generation_algorithm = 4' in (ROOT/'src/core/game/Game.cpp').read_text()
assert '&& *algorithm != 3u' in (ROOT/'src/world/storage/World_File.cpp').read_text()

cpp = r'''
#include <cstdint>
#include <array>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <cstdio>
#include <random>
#include "OpenSimplex2S.h"
#include "world/generation/Fixed_Worldgen_Material.h"
#include "world/generation/OpenSimplex_FP32.h"
using Block_ID=uint16_t;
''' + block_enum + '\n' + biome_enum + r'''
class World_Generator {
public:
    struct Column {double surface_height; int height; Biome_Id biome;};
    struct Subsurface_Coordinates {double ore_x,ore_z;};
    struct Noise_Field {
        OpenSimplexEnv* env; OpenSimplexGradients* grad;
        double noise3(double x,double y,double z) const {return noise3_XZBeforeY(env,grad,x,y,z);}
    } m_caves;
    uint32_t m_generation_algorithm=1, m_seed=0;
    Worldgen_FP32::Kernel m_fp32_material;
    static double normalize_noise(double v){return std::clamp(v*0.5+0.5,0.,1.);}
    Block_Types subsurface_block_for(int,int,int,const Column&,
        const Subsurface_Coordinates* = nullptr,double = 0.0)const;
};
constexpr int kSeaLevel=63;
''' + production + r'''
int main(){
    OpenSimplexEnv *env=initOpenSimplex();assert(env);
    // Reproducible cross-seed / all-height / all-biome / negative/world-border cases.
    constexpr uint32_t seeds[]={1u,1779417321u,0x7fffffffu,0xffffffffu};
    std::mt19937 rng(0x7AB005u);
    uint64_t checked=0, hash=1469598103934665603ULL, differencesFromV2=0;
    for(uint32_t seed:seeds){
        OpenSimplexGradients* grad=newOpenSimplexGradients(env,static_cast<long>(seed));assert(grad);
        World_Generator g;g.m_seed=seed;g.m_caves={env,grad};
        for(int i=0;i<32768;++i){
            // Limits chosen below GPU coordinate-multiplication overflow boundaries.
            int x=(i%23==0?-980000:(i%23==1?980000:int(rng()%120001)-60000));
            int z=(i%19==0?600000:(i%19==1?-600000:int(rng()%120001)-60000));
            int y=int(rng()%1152)-256;
            int h=(i%11==0?int(y+4):(i%11==1?int(y+90):(i%11==2?int(y+250):int(rng()%850)-160)));
            double surface=double(h)+(.125*(i%7));
            auto biome=static_cast<Biome_Id>(i%uint32_t(Biome_Id::Count));
            World_Generator::Column col{surface,h,biome};
            World_Generator::Subsurface_Coordinates prepared{double(x)*.11,double(z)*.11};
            double oy=double(y)*.11;
            g.m_generation_algorithm=1;
            auto v1=g.subsurface_block_for(x,y,z,col,&prepared,oy);
            g.m_generation_algorithm=3;
            auto v3=g.subsurface_block_for(x,y,z,col,&prepared,oy);
            if(v1!=v3){std::fprintf(stderr,"V1/V3 mismatch seed=%u x=%d y=%d z=%d\n",seed,x,y,z);return 2;}
            // Also check both paths when no prepared coordinates were supplied.
            if((i&7)==0){
                g.m_generation_algorithm=1;auto a=g.subsurface_block_for(x,y,z,col);
                g.m_generation_algorithm=3;auto b=g.subsurface_block_for(x,y,z,col);
                assert(a==b);
            }
            hash ^= static_cast<uint16_t>(v1); hash*=1099511628211ULL;
            ++checked;
            if((i%97)==0){g.m_generation_algorithm=2;
                differencesFromV2+=g.subsurface_block_for(x,y,z,col,&prepared,oy)!=v1;}
        }
    }
    assert(checked==131072 && differencesFromV2>0);
    // Golden hash from the original OpenSimplex2S production path in Stage 214.
    assert(hash==0x2951190e6477d3e5ULL);
    std::printf("OpenSimplex2S v1/v3: %llu material decisions EXACT; v2 remains distinct (%llu sampled differences); hash=%016llx PASS\n",
        (unsigned long long)checked,(unsigned long long)differencesFromV2,(unsigned long long)hash);
}
'''
with tempfile.TemporaryDirectory() as directory:
    d = Path(directory)
    (d/'check.cpp').write_text(cpp)
    subprocess.run(['cc','-O2','-Iexternal/opensimplex','-c','external/opensimplex/OpenSimplex2S.c','-o',str(d/'noise.o')],cwd=ROOT,check=True)
    subprocess.run(['c++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all',
                    '-Iexternal/opensimplex','-Isrc',str(d/'check.cpp'),str(d/'noise.o'),'-o',str(d/'check')],cwd=ROOT,check=True)
    subprocess.run([str(d/'check')],cwd=ROOT,check=True)
