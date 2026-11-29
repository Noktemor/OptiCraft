#!/usr/bin/env python3
"""Regional CPU path cache and multi-column compute parity via Mesa/EGL."""
import ctypes as C
import pathlib, struct, subprocess, tempfile
import test_vulkan_stage90_93_climate as gl
ROOT=gl.ROOT
cpp=r'''
#include "world/generation/Cave_Network.h"
#include <cassert>
#include <fstream>
#include <atomic>
#include <future>
#include <cstring>
#include <iostream>
int main(int argc,char**argv) {
 using D=Gpu_Cave_Dispatch;
 std::atomic<size_t> calls{0};
 Cave_Network n(42,[&](int x,int z){++calls;return 58+(x%19+19)%19-(z%23+23)%23;},63);
 std::array<D::Coord,8> coords{{{-1,-1},{-2,-1},{-1,-2},{0,-1},{0,0},{1,0},{7,7},{8,7}}};
 D::Packet a,b;assert(!n.gpu_stamp_region_ready_at(-32,-32));
 assert(n.export_gpu_cave_packet(-1,-1,a));auto cold=calls.exchange(0);
 assert(n.gpu_stamp_region_ready_at(-32,-32));assert(!n.region_ready_at(-32,-32));
 assert(n.export_gpu_cave_packet(-2,-1,b));assert(calls.exchange(0)==1156);assert(cold>1156);
 n.clear_cache();assert(!n.gpu_stamp_region_ready_at(-32,-32));
 auto f=std::async(std::launch::async,[&]{D::Packet p;assert(n.export_gpu_cave_packet(-1,-1,p));return p;});
 auto g=std::async(std::launch::async,[&]{D::Packet p;assert(n.export_gpu_cave_packet(-2,-1,p));return p;});
 auto x=f.get(),y=g.get();assert(calls.exchange(0)==cold+1156);
 auto eq=[](const auto& l,const auto& r){return l.size()==r.size() && (l.empty() || !std::memcmp(l.data(),r.data(),l.size()*sizeof(l[0])));};
 assert(eq(a.stamps,x.stamps)&&eq(b.stamps,y.stamps));
 D::BatchLevels levels{};assert(D::set_batch_level(levels,8,7,8,-5));assert(levels[71].enabled==1 && levels[71].chunk_y==-5);
 assert(!D::set_batch_level(levels,8,8,0,0));assert(!D::set_batch_level(levels,8,0,9,0));assert(!D::set_batch_level(levels,8,0,0,INT32_MAX));
 D::Batch batch;assert(n.export_gpu_cave_batch(coords,batch));assert(batch.valid());
 std::array<D::Coord,2> dup{{{1,1},{1,1}}};assert(!n.export_gpu_cave_batch(dup,batch));assert(batch.columns.size()==8);
 auto bad=batch;bad.columns[1].first_stamp++;assert(!bad.valid());bad=batch;bad.heights.pop_back();assert(!bad.valid());
 std::ofstream out(argv[1],std::ios::binary);auto w=[&](const auto& v){out.write(reinterpret_cast<const char*>(&v),sizeof(v));};
 auto vec=[&](const auto& v){out.write(reinterpret_cast<const char*>(v.data()),v.size()*sizeof(v[0]));};
 w(batch.carve_groups);w(batch.tables.permutation);w(batch.tables.gradient);w(batch.tables.lattice);vec(batch.columns);vec(batch.heights);vec(batch.stamps);
 for(size_t i=0;i<coords.size();++i){auto c=coords[i];D::Packet p;assert(n.export_gpu_cave_packet(c.x,c.z,p));auto q=batch.columns[i];assert(q.count==p.stamps.size());assert(!q.count || !std::memcmp(p.stamps.data(),batch.stamps.data()+q.first_stamp,q.count*sizeof(D::Stamp)));assert(std::equal(p.heights.begin(),p.heights.end(),batch.heights.begin()+i*1156));
 assert(!n.region_ready_at(c.x*32,c.z*32));}
 for(auto c:coords){std::vector<uint32_t> ref(D::kind_words);for(int z=0;z<32;++z)for(int x=0;x<32;++x){std::array<Cave_Kind,D::height> k{};n.fill_column_kinds(c.x*32+x,c.z*32+z,D::min_y,D::height,k.data());for(int y=0;y<D::height;++y)ref[(y*32+z)*4+x/8]|=uint32_t(k[y])<<((x%8)*4);}vec(ref);}
 std::cout<<"cold height calls="<<cold<<", warm=1156; concurrent same-region single build, cache reset, packet ordering PASS\n";
}
'''
def read(b,n):
    a=(C.c_uint*n)();gl.bind(0x90D2,b);gl.getsub(0x90D2,0,C.sizeof(a),a);return list(a)
with tempfile.TemporaryDirectory() as d:
    d=pathlib.Path(d);(d/'test.cpp').write_text(cpp)
    subprocess.run(['cc','-O2','-c',str(gl.SRC),'-o',str(d/'noise.o')],check=True)
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=undefined','-pthread','-I'+str(ROOT/'src'),'-I'+str(gl.SRC.parent),str(d/'test.cpp'),str(ROOT/'src/world/generation/Cave_Network.cpp'),str(d/'noise.o'),'-o',str(d/'test')],check=True)
    subprocess.run([str(d/'test'),str(d/'data')],check=True)
    data=(d/'data').read_bytes();off=0
    def take(n):
        global off
        v=data[off:off+n];off+=n;assert len(v)==n;return v
    groups,=struct.unpack('<I',take(4))
    for slot,size in [(0,8192),(1,32768),(2,1024)]:gl.buffer(slot,take(size))
    cols=take(8*20);n=sum(c[3] for c in struct.iter_unpack('<iiiII',cols));gl.buffer(8,cols)
    gl.buffer(4,take(8*1156*4));gl.buffer(3,take(n*48) or bytes(48))
    guard=struct.pack('<I',0xdeadbeef)*4
    masks=gl.buffer(5,bytes(8*17984*4)+guard);out=gl.buffer(6,bytes(8*35968*4)+guard)
    ref=list(struct.unpack('<'+str(8*35968)+'I',take(8*35968*4)));assert off==len(data)
    for shader,dx in [('worldgen_cave_batch_carve.comp',groups),('worldgen_cave_batch_resolve.comp',562)]:
        p=gl.program(shader,b'uniform uint columns;');gl.use(p);gl.u1v(gl.loc(p,b'columns'),1,C.byref(C.c_uint(8)))
        if dx:gl.dispatch(dx,9,1)
        gl.barrier(0x2000|0x0200);assert gl.err()==0
    got=read(out,8*35968+4);assert got[:-4]==ref;assert got[-4:]==[0xdeadbeef]*4
    assert read(masks,8*17984+4)[-4:]==[0xdeadbeef]*4
    print(f'{8*35968*8} exact Cave_Kind classifications; {n} stamps; 8 columns; guards PASS (EGL + UBSan)')
    # Separate material regions, sparse Y requests and guard words.
    marker=0xdeadbeef;stride=22539
    levels=[(cy,1 if (c+l)%3!=0 else 0) for c in range(8) for l,cy in enumerate([-5,-4,-3,-2,-1,0,1,2,4])]
    gl.buffer(9,b''.join(struct.pack('<iI',*v) for v in levels))
    material=gl.buffer(7,struct.pack('<I',marker)*(8*stride+4))
    p=gl.program('worldgen_cave_batch_pack.comp',b'uniform uint columns;');gl.use(p);gl.u1v(gl.loc(p,b'columns'),1,C.byref(C.c_uint(8)))
    gl.dispatch(33,73,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
    got=read(material,8*stride+4);assert got[-4:]==[marker]*4
    voxels=0
    for c in range(8):
        assert got[c*stride:c*stride+4107]==[marker]*4107
        for l in range(9):
            cy,enabled=levels[c*9+l];start=c*stride+4107+l*2048;actual=got[start:start+2048]
            if not enabled:assert actual==[marker]*2048;continue
            expected=[]
            for i in range(2048):
                y=cy*32+i//64;v=0
                if -150<=y<=130:
                    r=c*35968+(y+150)*128+(i%64)*2
                    for j in range(16):
                        k=(ref[r+j//8]>>((j%8)*4))&15
                        v|=(1 if k in (1,3) else 2 if k in (2,4) else 0)<<(j*2)
                expected.append(v)
            assert actual==expected;voxels+=32768
    print(f'{voxels} packed voxels exact; disabled levels, headers and guards unchanged')
