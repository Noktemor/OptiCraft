#!/usr/bin/env python3
"""Actual Cave_Network CPU implementation vs Mesa/EGL compute, not Vulkan runtime."""
import ctypes as C
import pathlib, struct, subprocess, tempfile, collections
import test_vulkan_stage90_93_climate as gl
ROOT=gl.ROOT
cpp=r'''
#include "world/generation/Cave_Network.h"
#include <cassert>
#include <fstream>
#include <array>
int main(int argc,char**argv) {
 using D=Gpu_Cave_Dispatch;
 uint32_t seed=std::stoul(argv[1]);int cx=std::stoi(argv[2]),cz=std::stoi(argv[3]);
 int sea=std::stoi(argv[4]);
 Cave_Network n(seed,[](int x,int z){return 58+(x%19+19)%19-(z%23+23)%23;},sea);
 D::Packet p;assert(n.export_gpu_cave_packet(cx,cz,p));assert(p.valid_for(cx,cz));assert(!p.valid_for(cx+1,cz));assert(!n.region_ready_at(cx*32,cz*32));
 D::PackPush pack;assert(D::make_pack(-5,0,9,pack));assert(!D::make_pack(0,9,9,pack));assert(!D::make_pack(INT32_MAX,0,1,pack));
 auto old=p.push;assert(!n.export_gpu_cave_packet(INT32_MAX,cz,p));assert(p.push.count==old.count);
 std::vector<uint32_t> kinds(D::kind_words);
 for(int z=0;z<32;++z)for(int x=0;x<32;++x){
    std::array<Cave_Kind,D::height> k{};
    n.fill_column_kinds(cx*32+x,cz*32+z,D::min_y,D::height,k.data());
    for(int y=0;y<D::height;++y) kinds[(y*32+z)*4+x/8]|=uint32_t(k[y])<<((x%8)*4);
 }
 assert(D::matches(kinds,kinds));auto wrong=kinds;wrong[0]^=1;assert(!D::matches(wrong,kinds));
 wrong[0]=15;assert(!D::matches(wrong,wrong));assert(!D::matches({},kinds));
 std::ofstream f(argv[5],std::ios::binary);auto w=[&](const auto& v){f.write(reinterpret_cast<const char*>(&v),sizeof(v));};
 w(p.push);w(p.heights);w(p.tables.permutation);w(p.tables.gradient);w(p.tables.lattice);
 f.write(reinterpret_cast<const char*>(p.stamps.data()),p.stamps.size()*sizeof(D::Stamp));
 f.write(reinterpret_cast<const char*>(kinds.data()),kinds.size()*4);
}
'''
def read_uint(b,n):
    a=(C.c_uint*n)();gl.bind(0x90D2,b);gl.getsub(0x90D2,0,C.sizeof(a),a);return list(a)
carve=gl.program('worldgen_cave_carve.comp',b'uniform int origin_x,origin_z,sea; uniform uint count;')
resolve=gl.program('worldgen_cave_resolve.comp',b'uniform int origin_x,origin_z,sea; uniform uint count;')
pack=gl.program('worldgen_cave_pack.comp',b'uniform int chunk_y; uniform uint level;')
merge=gl.program('worldgen_cave_column_merge.comp',b'uniform uint count;')
counts=collections.Counter(); total=0; packed=0
with tempfile.TemporaryDirectory() as d:
    d=pathlib.Path(d);(d/'test.cpp').write_text(cpp)
    subprocess.run(['cc','-O2','-c',str(gl.SRC),'-o',str(d/'noise.o')],check=True)
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=undefined','-pthread','-I'+str(ROOT/'src'),'-I'+str(gl.SRC.parent),str(d/'test.cpp'),str(ROOT/'src/world/generation/Cave_Network.cpp'),str(d/'noise.o'),'-o',str(d/'test')],check=True)
    for seed,cx,cz,sea in [(1,0,0,63),(1,-1,0,63),(1,0,-1,63),(42,7,7,63),(42,8,7,63),(4294967295,-123,456,63),(14594,3124950,-3124950,63),(123,2,2,-100),(123,3,3,100),(1,2,2,63)]:
        subprocess.run([str(d/'test'),str(seed),str(cx),str(cz),str(sea),str(d/'data')],check=True)
        data=(d/'data').read_bytes();off=0
        def take(n):
            global off
            a=data[off:off+n];off+=n;assert len(a)==n;return a
        ox,oz,sy,n=struct.unpack('<iiiI',take(16));h=take(34*34*4)
        for slot,size in [(0,2048*4),(1,2048*16),(2,32*32)]:gl.buffer(slot,take(size))
        stamps=take(n*48);gl.buffer(3,stamps or bytes(48));gl.buffer(4,h)
        guard=struct.pack('<I',0xdeadbeef)*4
        masks=gl.buffer(5,bytes(8992*2*4)+guard);out=gl.buffer(6,bytes(35968*4)+guard)
        ref=list(struct.unpack('<35968I',take(35968*4)));assert off==len(data)
        gl.use(carve)
        for name,val in [('origin_x',ox),('origin_z',oz),('sea',sy)]:gl.set_int(carve,name,val)
        gl.u1v(gl.loc(carve,b'count'),1,C.byref(C.c_uint(n)))
        gl.dispatch(n+1,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
        gl.use(resolve);gl.set_int(resolve,'sea',sy)
        gl.dispatch(563,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
        got=read_uint(out,35972);assert got[-4:]==[0xdeadbeef]*4
        assert read_uint(masks,17988)[-4:]==[0xdeadbeef]*4
        assert got[:-4]==ref, (seed,cx,cz,sum(a!=b for a,b in zip(got,ref)))
        # Pack all nine independent Y levels directly into the existing material input.
        # Header/profiles and tail guards must remain unchanged.
        marker=0xdeadbeef
        material=gl.buffer(7,struct.pack('<I',marker)*(4107+9*2048+4))
        gl.use(pack)
        for level,cy in enumerate([-5,-4,-3,-2,-1,0,1,2,4]):
            gl.set_int(pack,'chunk_y',cy);gl.u1v(gl.loc(pack,b'level'),1,C.byref(C.c_uint(level)))
            gl.dispatch(33,1,1)
        gl.barrier(0x2000|0x0200);assert gl.err()==0
        result=read_uint(material,4107+9*2048+4)
        assert result[:4107]==[marker]*4107 and result[-4:]==[marker]*4
        expected=[]
        for cy in [-5,-4,-3,-2,-1,0,1,2,4]:
            for i in range(2048):
                y=cy*32+i//64;v=0
                if -150<=y<=130:
                    r=(y+150)*128+(i%64)*2
                    for j in range(16):
                        k=(ref[r+j//8]>>((j%8)*4))&15
                        v|=(1 if k in (1,3) else 2 if k in (2,4) else 0)<<(j*2)
                expected.append(v)
        assert result[4107:-4]==expected
        # Merge using GPU-generated kinds and the CPU's packed ABI. Deliberate
        # mismatches must retain reference; untouched header/guard stay intact.
        ys=[-5,-4,-3,-2,-1,0,1,2,4];header=[v&0xffffffff for v in ys]+[marker]*(4107-9)
        refwords=expected.copy();refwords[2048+7]^=1;refwords[-1]^=2
        def words(a):return struct.pack('<'+'I'*len(a),*a)
        refbuf=gl.buffer(1,words(header+refwords+[marker]*4))
        dest=gl.buffer(2,words(header+[0]*len(expected)+[marker]*4))
        stats=gl.buffer(3,bytes(4));gl.bbase(0x90D2,0,out)
        gl.use(merge);gl.u1v(gl.loc(merge,b'count'),1,C.byref(C.c_uint(9)))
        gl.dispatch(33,10,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
        assert read_uint(dest,4107+9*2048+4)==header+refwords+[marker]*4
        assert read_uint(stats,1)==[9*2048-2]
        assert read_uint(refbuf,4107+9*2048+4)==header+refwords+[marker]*4
        # No work for invalid count; reuse after clearing stats.
        gl.use(merge);gl.u1v(gl.loc(merge,b'count'),1,C.byref(C.c_uint(10)))
        gl.dispatch(32,9,1);gl.barrier(0x2000|0x0200);assert read_uint(stats,1)==[9*2048-2]
        packed+=9*32768
        for a in ref:
            for k in range(8):counts[(a>>(4*k))&15]+=1
        total+=281*1024
        print(f'seed={seed} chunk=({cx},{cz}) sea={sy}: {n} stamps exact cave kinds, guards PASS',flush=True)
assert set(counts)=={0,1,2,3,4},counts
print(f'{total} voxel classifications exact; counts={dict(counts)}; {packed} packed material mask voxels; guarded merge parity, two intentional mismatches per column, CPU UBSan + EGL PASS')
