#!/usr/bin/env python3
"""Stage41: production overlay/direct-sky/packed-seed shader and grid adoption."""
import ctypes as C
from pathlib import Path
import random, subprocess, tempfile
root=Path(__file__).resolve().parents[2]
helper=Path(__file__).with_name('test_vulkan_stage38_overlay_packet.py').read_text()
exec(helper[helper.index('helper = '):helper.index('# Actual production C++ compiler')],globals())
rng=random.Random(41); guard=0xdeadbeef
N=32768; B=N//2; M=N//4; S=1024
for scene in range(10):
    emission=[0 if j%7 else j%15 for j in range(65536)]
    emission[0]=0; emission[65535]=14; emission[65534]=12
    transparent=[j%5!=1 for j in range(65536)]
    transparent[0]=True; transparent[65535]=False
    terrain=[0]*S if scene%3==0 else [32]*S if scene%3==1 else [rng.randrange(33) for _ in range(S)]
    ids=[0]*N if scene<3 else [rng.randrange(65536) for _ in range(N)]
    if scene in (3,4,5): ids=[65534]*(N//2)+[0]*(N//2)
    # Force source addition/removal in a single owner, including last block ID.
    ids[-4]=0; ids[-3]=65535
    ops=[((N-4)<<16)|65535, (N-3)<<16]
    expected=ids.copy(); expected[-4]=65535; expected[-3]=0
    mask=[0xffffffff,1,0x80000000,0,0x00ffff00][scene%5]
    bits=[sum(int(transparent[i+j])<<j for j in range(32)) for i in range(0,65536,32)]
    emits=[sum(emission[i+j]<<(j*4) for j in range(8)) for i in range(0,65536,8)]
    off=scene+3; moff=scene+2
    b=buffer(0,[guard]*off+[ids[i]|ids[i+1]<<16 for i in range(0,N,2)]+[guard]*5)
    m=buffer(1,[guard]*moff+[0]*M+[guard]*5)
    t=buffer(2,[M-1,0,2]); c=buffer(3,ops+[guard]*(131072-len(ops))+terrain+bits+emits+[mask]+[guard]*5)
    result=buffer(4,[guard]*(M+S+M+5))
    for name,value in [('taskCount',1),('blockBase',off),('metaBase',moff)]:u1ui(loc(prog,name.encode()),value)
    dispatch(1,1,1);barrier(0x2000)
    u1ui(loc(prog,b'taskCount'),0x80000000);dispatch(16,1,1);barrier(0x2000)
    u1ui(loc(prog,b'taskCount'),0x80000001);dispatch(129,1,1);barrier(0x2000|0x0200);assert err()==0
    cut=[max(terrain[i],max((y+1 for y in range(32) if not transparent[expected[y*S+i]]),default=0)) for i in range(S)]
    expected_light=[(240 if ((mask>>(i//S))&1) and i//S>=cut[i%S] else 0)|emission[id] for i,id in enumerate(expected)]
    words=[sum(expected_light[i+j]<<(j*8) for j in range(4)) for i in range(0,N,4)]
    out=read(result,M+S+M+5)
    assert out[0]==2 and out[1:M]==[guard]*(M-1) and out[M:M+S]==cut
    assert out[M+S:M+S+M]==words and out[-5:]==[guard]*5
    assert read(b,off+B+5)==[guard]*off+[expected[i]|expected[i+1]<<16 for i in range(0,N,2)]+[guard]*5
    assert read(m,moff+M+5)==[guard]*moff+[0]*M+[guard]*5
    for handle in (b,m,t,c,result):delete(1,C.byref(handle))
print('Stage41 EGL: 327680 packed seed bytes, 10240 direct-sky cutoffs, 10 scenes, offsets and guards PASS',flush=True)

h=(root/'src/world/chunks/Chunk.h').read_text()
grid=h[h.index('class Chunk_Light_Grid {'):h.index('using Chunk_Neighbor_Lookup')]
pre=r'''
#include "utils/configs/Config_World.h"
#include "world/generation/Generation_Sky.h"
#include "world/generation/Generation_Light_Propagation.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <random>
struct Chunk_Block_Grid {static constexpr size_t voxel_count=32768;};
'''
main=r'''
int main(){
 std::mt19937 rng(41);constexpr size_t N=32768,S=1024;
 std::array<uint8_t,65536> emission{};std::array<bool,65536> transparent{};
 for(size_t i=0;i<emission.size();++i){emission[i]=i%7==0?i%15:0;transparent[i]=i%5!=1;}
 emission[65535]=14;emission[65534]=12;
 size_t compared=0;
 for(int scene=0;scene<24;++scene){
    Chunk_Light_Grid g;std::array<uint32_t,S> cut{};std::array<int,S> terrain{};
    const int base=std::array<int,6>{-288,-256,0,992,1024,1056}[scene%6];
    for(size_t c=0;c<S;++c){cut[c]=scene%4==0?0:scene%4==1?32:rng()%33;terrain[c]=base+int(cut[c])-1;}
    std::vector<uint32_t> input;Generation_Sky::prepare(input,terrain.data(),base,-256,1024,transparent.data());
    Generation_Sky::prepare_seeds(input,emission.data(),base,-256,1024);
    assert(input.size()==Generation_Sky::seed_input_words);
    for(size_t id=0;id<emission.size();++id)assert(((input[Generation_Sky::input_words+id/8]>>(id%8*4))&15)==emission[id]);
    uint32_t mask=0;for(unsigned y=0;y<32;++y)if(base+int(y)>=-256&&base+int(y)<=1024)mask|=1u<<y;
    assert(input.back()==mask);
    g.set_initial_direct_sky(cut,base);g.compact();
    std::vector<uint32_t> blocks(N/2),words(N/4);std::array<uint8_t,N> expected{},before{},after{};
    g.unpack(before.data());
    for(size_t i=0;i<N;++i){uint16_t id=scene%4==0?0:scene%4==1?65535:uint16_t(rng());
        blocks[i/2]|=uint32_t(id)<<((i&1)*16);expected[i]=before[i]|emission[id];words[i/4]|=uint32_t(expected[i])<<((i&3)*8);}
    auto bad=words;bad.back()^=1u<<24;
    assert(!g.adopt_initial_seeds(bad,blocks,emission.data()));g.unpack(after.data());assert(after==before);
    bad=words;bad[0]^=0x10;assert(!g.adopt_initial_seeds(bad,blocks,emission.data()));g.unpack(after.data());assert(after==before);
    assert(!g.adopt_initial_seeds(std::span<const uint32_t>(words).first(words.size()-1),blocks,emission.data()));
    assert(g.adopt_initial_seeds(words,blocks,emission.data()));g.unpack(after.data());assert(after==expected);
    assert(g.is_uniform()==std::all_of(expected.begin(),expected.end(),[&](uint8_t n){return n==expected[0];}));
    compared+=N;
    // Never overwrite a grid that already contains propagated block light.
    g.set_block(31,31,31,3);g.unpack(before.data());assert(!g.adopt_initial_seeds(words,blocks,emission.data()));g.unpack(after.data());assert(after==before);
 }
 std::cout<<"Stage41 CPU: "<<compared<<" seed bytes, 24 full emission tables, bounds, uniform and atomic corruption rejection PASS\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    p=Path(td); f=p/'seeds.cpp';f.write_text(pre+grid+main)
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root/'src'),str(f),'-o',str(p/'seeds')],check=True)
    subprocess.run([str(p/'seeds')],check=True)
