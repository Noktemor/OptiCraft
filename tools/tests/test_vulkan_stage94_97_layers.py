#!/usr/bin/env python3
"""Mesa/EGL shader parity with extracted production CPU rules; not native Vulkan."""
import ctypes as C
import math, random, re, struct, subprocess, tempfile
from pathlib import Path
import test_vulkan_stage90_93_climate as gl
from test_vulkan_stage130_climate_merge import validate_merge
ROOT=gl.ROOT
wg=(ROOT/'src/world/generation/World_Generator.cpp').read_text()
hdr=(ROOT/'src/world/generation/World_Generator.h').read_text()
block=(ROOT/'src/world/blocks/Block_Types.h').read_text()
def enum_body(src,name):
    return re.search(r'enum class '+name+r'\s*:[^{]+\{.*?\};',src,re.S)[0]
ids=(ROOT/'src/world/generation/Gpu_Layer_Ids.h').read_text()
shader=(ROOT/'assets/vulkan_shaders/worldgen_layers.comp').read_text()
for prefix,name,n in re.findall(r'const uint ([BM])_(\w+)=(\d+)u;',shader):
    enum='Biome_Id' if prefix=='B' else 'Block_Types'
    assert f'static_assert(static_cast<uint32_t>({enum}::{name})=={n}u);' in ids
assert len(re.findall(r'const uint [BM]_\w+=\d+u;',shader))==ids.count('static_assert(')
constants=wg[wg.index('    constexpr int kSeaLevel'):wg.index('    uint64_t hash_position')]
hashfn=wg[wg.index('    uint64_t hash_position'):wg.index('    // Размещение деревьев')]
smooth=wg[wg.index('double World_Generator::clamp01'):wg.index('double World_Generator::normalize_noise')]
classify=wg[wg.index('Biome_Id World_Generator::surface_biome_for_column'):wg.index('Biome_Id World_Generator::biome_at')]
materials=wg[wg.index('Block_Types World_Generator::surface_block_for'):wg.index('\n}',wg.index('if (ore > 0.70 && column.biome'))+2]
export=wg[wg.index('bool World_Generator::export_gpu_layer_push'):]
cpp=r'''
#include "world/generation/Gpu_Layer_Data.h"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>
using Block_ID=uint16_t;
'''+enum_body(hdr,'Biome_Id')+'\n'+enum_body(block,'Block_Types')+'\n#include "world/generation/Gpu_Layer_Ids.h"\n'+constants+hashfn+r'''
enum class Terrain_Mode {Noise,Flat};
struct Dimension {Terrain_Mode terrain=Terrain_Mode::Noise; bool ground=true,single_biome=false;};
class World_Generator {
public:
    using D=Gpu_Layer_Dispatch;
    struct Column {double surface_height,slope,temperature,humidity,continentalness,erosion,weirdness,mountainness;int height;bool near_ocean;Biome_Id biome;};
    struct Subsurface_Coordinates {double ore_x,ore_z;};
    struct Noise {double noise3(double,double,double)const {assert(false && "unexpected ore lookup");return 0;}} m_caves;
    bool m_noise_environment=true;Dimension dim;Dimension* m_dimension=&dim;
    uint32_t m_seed=0;Biome_Id m_biome=Biome_Id::Plains;
    int ox=0,oz=0;std::array<Gpu_Climate_Dispatch::Terrain,D::columns> input;
    static double clamp01(double);static double smoothstep(double,double,double);
    static double normalize_noise(double x){return clamp01(x*0.5+0.5);}
    Biome_Id surface_biome_for_column(const Column&)const;
    Block_Types surface_block_for(int,int,const Column&)const;
    Block_Types subsurface_block_for(int,int,int,const Column&,const Subsurface_Coordinates* =nullptr,double=0)const;
    Column build_column(int wx,int wz)const {
        assert(wx>=ox && wx<ox+32 && wz>=oz && wz<oz+32);
        const auto& t=input[(wz-oz)*32+wx-ox];
        Column c{t.height,t.slope,t.temperature,t.humidity,t.continental,t.erosion,t.weirdness,t.mountain,int(std::floor(t.height)),t.height<69 || t.continental<-.14,Biome_Id::Plains};
        c.biome=surface_biome_for_column(c);return c;
    }
    bool export_gpu_layer_push(int,int,D::Push&)const;
    bool export_gpu_layer_reference(int,int,std::array<D::Layer,D::columns>&)const;
};
'''+smooth+classify+materials+export+r'''
int main(int argc,char**argv) {
    assert(argc==7);using D=Gpu_Layer_Dispatch;
    constexpr auto BC=uint32_t(Biome_Id::Count),MC=uint32_t(Block_Types::Count);
    World_Generator g;g.m_seed=std::stoul(argv[1]);int cx=std::stoi(argv[2]),cz=std::stoi(argv[3]);
    int forced=std::stoi(argv[4]);g.dim.single_biome=forced>=0;g.m_biome=forced>=0?Biome_Id(forced):Biome_Id::Plains;
    D::Push p{};assert(g.export_gpu_layer_push(cx,cz,p));g.ox=p.origin_x;g.oz=p.origin_z;
    assert(p.seed==g.m_seed && p.single_biome==g.dim.single_biome && p.selected_biome==uint32_t(g.m_biome));
    D::Push sentinel=p;assert(!g.export_gpu_layer_push(INT32_MAX,cz,p));assert(p.origin_x==sentinel.origin_x);
    assert(!D::make(cx,cz,g.m_seed,true,BC,BC,p));
    std::ifstream in(argv[5],std::ios::binary);in.read(reinterpret_cast<char*>(g.input.data()),sizeof(g.input));assert(in.gcount()==sizeof(g.input));
    std::array<D::Layer,D::columns> expected{};assert(g.export_gpu_layer_reference(cx,cz,expected));
    std::ofstream out(argv[6],std::ios::binary);out.write(reinterpret_cast<const char*>(expected.data()),sizeof(expected));
    for(int z=0;z<32;++z)for(int x=0;x<32;++x){uint32_t r=deterministic_roll(g.ox+x,g.oz+z,g.m_seed,1,100);out.write(reinterpret_cast<char*>(&r),sizeof(r));}
    assert(D::matches(expected,expected,BC,MC));auto bad=expected;
    bad[0].biome=BC;assert(!D::matches(bad,expected,BC,MC));bad=expected;
    bad[0].packed_layers^=1;assert(!D::matches(bad,expected,BC,MC));bad=expected;
    bad[0].height=std::numeric_limits<double>::quiet_NaN();assert(!D::matches(bad,expected,BC,MC));
    bad=expected;bad[0].height=70;auto edge=bad;edge[0].height=std::nextafter(70.0,71.0);
    assert(!D::matches(bad,edge,BC,MC));assert(!D::matches(bad,{},BC,MC));assert(!D::matches(bad,bad,BC,MC,1));
    g.dim.ground=false;assert(!g.export_gpu_layer_reference(cx,cz,expected));g.dim.ground=true;
    g.dim.terrain=Terrain_Mode::Flat;assert(!g.export_gpu_layer_reference(cx,cz,expected));
}
'''
def compile_roll():
    code=shader.replace('surface|(mantleBlock(c,biome)<<16u)','uint(surfaceRoll(origin_x+int(i%32u),origin_z+int(i/32u),seed))')
    code=re.sub(r'layout\(push_constant\) uniform Params \{.*?\};','uniform int origin_x,origin_z; uniform uint seed,single_biome,selected_biome;',code,flags=re.S)
    sh=gl.create(0x91B9);raw=C.c_char_p(code.encode());gl.source(sh,1,C.byref(raw),None);gl.compile_(sh)
    ok=gl.i();gl.getsh(sh,0x8B81,C.byref(ok))
    if not ok.value:
        log=C.create_string_buffer(8192);gl.getlog(sh,len(log),None,log);raise RuntimeError(log.value.decode())
    p=gl.newprog();gl.attach(p,sh);gl.link(p);gl.getpr(p,0x8B82,C.byref(ok));assert ok.value;return p
layerprog=gl.program('worldgen_layers.comp',b'uniform int origin_x,origin_z; uniform uint seed,single_biome,selected_biome;')
rollprog=compile_roll()
u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u]);delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])
rows=0;hashes=0;seen=set();max_error=0
with tempfile.TemporaryDirectory() as tmp:
    d=Path(tmp);(d/'test.cpp').write_text(cpp)
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=undefined','-I'+str(ROOT/'src'),'-I'+str(ROOT/'external/opensimplex'),str(d/'test.cpp'),'-o',str(d/'test')],check=True)
    def run(seed,cx,cz,terrain,forced=-1,gpu_input=None):
        global rows,hashes,max_error
        inp=struct.pack('<8192d',*terrain);(d/'in').write_bytes(inp)
        subprocess.run([str(d/'test'),str(seed),str(cx),str(cz),str(forced),str(d/'in'),str(d/'out')],check=True)
        ref=(d/'out').read_bytes();assert len(ref)==1024*20
        src=gl.buffer(0,inp) if gpu_input is None else gpu_input
        gl.bbase(0x90D2,0,src)
        guard=b'\xa5'*16;out=gl.buffer(1,bytes(1024*16)+guard)
        def execute(prog):
            gl.use(prog);gl.set_int(prog,'origin_x',cx*32);gl.set_int(prog,'origin_z',cz*32)
            for name,v in [('seed',seed),('single_biome',int(forced>=0)),('selected_biome',forced if forced>=0 else 3)]:u1ui(gl.loc(prog,name.encode()),v)
            gl.dispatch(17,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
            raw=C.create_string_buffer(1025*16);gl.bind(0x90D2,out);gl.getsub(0x90D2,0,len(raw),raw);assert gl.err()==0 and raw.raw[-16:]==guard
            return list(struct.iter_unpack('<dII',raw.raw[:-16]))
        gpu=execute(layerprog);cpu=list(struct.iter_unpack('<dII',ref[:1024*16]))
        for index,(a,b) in enumerate(zip(gpu,cpu)):
            assert a[1:]==b[1:],(seed,cx,cz,forced,index,a,b)
            assert math.isfinite(a[0]) and abs(a[0]-b[0])<=1e-9 and math.floor(a[0])==math.floor(b[0]) and math.ceil(a[0]-4)==math.ceil(b[0]-4),(a,b)
            max_error=max(max_error,abs(a[0]-b[0]));seen.add(a[1])
        if gpu_input is not None:
            accepted=validate_merge(cpu,gpu,3,layerbuffer=out,runbase=True)
            assert accepted>1000
            print(f'Live climate merge seed={seed} chunk=({cx},{cz}): {accepted}/1024, 98304 exact Base IDs')
            gl.bbase(0x90D2,0,src);gl.bbase(0x90D2,1,out)
        rows+=1024
        roll=execute(rollprog);expected=struct.unpack('<1024I',ref[1024*16:]);assert [v[2] for v in roll]==list(expected);hashes+=1024
        delete(1,C.byref(out))
        if gpu_input is None:delete(1,C.byref(src))
    gl.run_climate_tests(lambda seed,cx,cz,ref,tout:run(seed,cx,cz,ref,gpu_input=tout))
    rng=random.Random(0x9497)
    def make_case(boundaries):
        values=[]
        for i in range(1024):
            row=[rng.uniform(10,220),rng.uniform(0,9),rng.random(),rng.random(),rng.uniform(-1,1),rng.random(),rng.random(),rng.random()]
            if boundaries:
                axes=[[29,33,47,49,58,62,63,66,69,77,78,80,92,103,118,150,175],[1.7,1.8,2.6,6],[.12,.24,.25,.28,.30,.32,.40,.42,.47,.55,.58,.62,.64,.66,.67,.70,.72,.78,.95],[.28,.30,.34,.36,.38,.39,.40,.43,.48,.51,.54,.56,.57,.59,.60,.66,.67,.70,.73,.74,.78,.80],[-.14,.30],[.35,.40,.75,.85],[.45,.48,.58,.70,.84],[.35,.52,.55]]
                axis=i%8;v=rng.choice(axes[axis]);row[axis]=[math.nextafter(v,-math.inf),v,math.nextafter(v,math.inf)][(i//8)%3]
            values.extend(row)
        return values
    for i in range(48):run(rng.getrandbits(32),rng.randrange(-3124999,3124999),rng.randrange(-3124999,3124999),make_case(i%2==0))
    for forced in range(39):run(4294967295,-321,123,make_case(True),forced)
    assert len(seen)==39
print(f'{rows} column classifications and surface/mantle pairs; {hashes} exact hashes; {len(seen)} forced+natural biome IDs; max height error={max_error:.3g}; guards and CPU parity UBSan PASS')
