#!/usr/bin/env python3
"""Stage162: real Mesa/EGL site shader vs production Structure_Placement.cpp.
Height/rivers are explicitly supplied from deterministic synthetic fields, not
live Vulkan terrain/hydrology. No production GPU submission is claimed.
"""
import ctypes as C
import random
import struct
import subprocess
import tempfile
from pathlib import Path
import test_vulkan_stage90_93_climate as gl
ROOT=gl.ROOT
MASK=(1<<64)-1

def mix(h):
    h=(h+0x9e3779b97f4a7c15)&MASK
    h=((h^(h>>30))*0xbf58476d1ce4e5b9)&MASK
    h=((h^(h>>27))*0x94d049bb133111eb)&MASK
    return h^(h>>31)
def hash3(seed,x,z,salt):
    h=mix(seed^salt);h=mix(h^(x&0xffffffff));return mix(h^(((z&0xffffffff)<<1)&MASK))
def candidate(c):
    x,z,seed,sea,mode=c
    if (hash3(seed,x,z,0xca11)>>11)/(1<<53) >=0.6: return None
    span=192
    # CPU uses IEEE-754 double multiplication. Python's float reproduces it.
    cx=x*320+64+int(((hash3(seed,x,z,0x7001)>>11)/(1<<53))*span)
    cz=z*320+64+int(((hash3(seed,x,z,0x7002)>>11)/(1<<53))*span)
    radius=60+int(((hash3(seed,x,z,0x7003)>>11)/(1<<53))*60)
    return (cx,cz,radius)
def field(mode,x,z,sea):
    n=((x&0xffffffff)*17+(z&0xffffffff)*23+mode*113)&0xffffffff
    return [80,sea+2,199,200,72+((n//7)%3),72+n%27,63+n%37,80][mode]
def river(mode,x,z):
    n=((x&0xffffffff)*31+(z&0xffffffff)*19+mode*71)&0xffffffff
    return int(n%37==0)
def raw(a):return struct.pack('<%di'%len(a),*a)
def read(b,n):
    a=(C.c_int32*n)();gl.bind(0x90D2,b);gl.getsub(0x90D2,0,C.sizeof(a),a);return list(a)

CPP=r'''
#include "world/generation/Gpu_Village_Sites.h"
#include "world/generation/Gpu_Village_Layout.h"
#include "world/generation/Structure_Placement.h"
#include "world/generation/River_Network.h"
#include <cassert>
#include <iostream>
#include <vector>
using namespace Gpu_Village_Sites;
static int mode=0;
River_Network::River_Network(uint32_t seed, Height_Fn height, int sea):m_seed(seed),m_sea_level(sea),m_height(std::move(height)){}
River_Network::~River_Network()=default;
River_Network::Column River_Network::column_at(int x,int z) const {
  uint32_t n=uint32_t(x)*31u+uint32_t(z)*19u+uint32_t(mode)*71u;
  Column c{};c.river=n%37u==0;return c;
}
int main(){
 static_assert(sizeof(Site)==sizeof(Gpu_Village_Layout::Site));
 int n;std::cin>>n;std::vector<Cell> cells(n);std::vector<int> modes(n);
 for(int i=0;i<n;++i)std::cin>>cells[i].cell_x>>cells[i].cell_z>>cells[i].seed>>cells[i].sea_level>>modes[i];
 Push p{};std::span<Cell> first(cells.data(),std::min<size_t>(cells.size(),max_cells));
 assert(prepare(first,query_phase,p)&&p.count==first.size()&&p.phase==0);
 assert(prepare(first,resolve_phase,p)&&p.phase==1);
 assert(!prepare(first,2,p));assert(!prepare({},0,p));
 Cell invalid{min_cell-1,0,0,63};assert(!prepare(std::span(&invalid,1),0,p));
 invalid={max_cell+1,0,0,63};assert(!prepare(std::span(&invalid,1),0,p));
 invalid={0,0,0,1025};assert(!prepare(std::span(&invalid,1),0,p));
 std::vector<Cell> oversized(max_cells+1,Cell{0,0,0,63});assert(!prepare(oversized,0,p));
 assert(groups(1)==1&&groups(64)==1&&groups(65)==2&&groups(max_cells)==16);
 for(int i=0;i<n;++i){
  auto c=cells[i];mode=modes[i];
  auto height=[&](int x,int z){uint32_t u=uint32_t(x)*17u+uint32_t(z)*23u+uint32_t(mode)*113u;
    switch(mode){case 0:return 80;case 1:return c.sea_level+2;case 2:return 199;
      case 3:return 200;case 4:return 72+int((u/7u)%3u);case 5:return 72+int(u%27u);
      case 6:return 63+int(u%37u);default:return 80;}};
  River_Network r(c.seed,height,c.sea_level);
  Structure_Placement p(c.seed,height,&r,c.sea_level);
  auto s=p.village_in_cell(c.cell_x,c.cell_z);
  auto second=p.village_in_cell(c.cell_x,c.cell_z);assert(s.has_value()==second.has_value());
  if(s)assert(p.village_center_at(s->x,s->z));
  if(s)std::cout<<s->x<<' '<<s->z<<' '<<s->radius<<' '<<c.seed<<'\n';
  else std::cout<<"0 0 0 0\n";
 }
}
'''

def run():
    rng=random.Random(162)
    cases=[]
    for k in range(4096):
        x,z=rng.randrange(-2000000,2000000),rng.randrange(-2000000,2000000)
        if k<32:
            x=[-6710886,6710885,-1,0][k%4]
            z=[6710885,-6710886,0,-1][k%4]
        cases.append((x,z,rng.getrandbits(32),[63,74,83,101,0,-200][k%6],k%8))
    with tempfile.TemporaryDirectory() as d:
        p=Path(d);(p/'ref.cpp').write_text(CPP)
        (p/'glm').mkdir();(p/'glm/glm.hpp').write_text('#pragma once\nnamespace glm {struct vec4{float x,y,z,w;constexpr vec4(float a=0):x(a),y(a),z(a),w(a){} };}\n')
        subprocess.run(['g++','-std=c++20','-O2','-UNDEBUG','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(p),'-I',str(ROOT/'src'),str(p/'ref.cpp'),str(ROOT/'src/world/generation/Structure_Placement.cpp'),str(ROOT/'src/world/generation/Village_Layout.cpp'),'-pthread','-o',str(p/'ref')],check=True)
        inp=str(len(cases))+'\n'+'\n'.join(' '.join(map(str,c)) for c in cases)+'\n'
        ref=[tuple(map(int,s.split())) for s in subprocess.check_output([str(p/'ref')],input=inp.encode()).decode().splitlines()]
    assert len(ref)==len(cases)
    program=gl.program('worldgen_village_sites.comp',b'uniform uint count,phase;')
    u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u]);delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])
    naccepted=0;npossible=0;nriver=0;sentinel=0x12345678
    ring=[(0,0),(10,0),(-10,0),(0,10),(0,-10),(10,10),(-10,10),(10,-10),(-10,-10)]
    guard=raw([sentinel]*16)
    for start in range(0,len(cases),256):
        batch=cases[start:start+256];n=len(batch)
        inputs=gl.buffer(0,b''.join(struct.pack('<iiIi',*c[:4]) for c in batch))
        cand=gl.buffer(1,bytes(n*16)+guard)
        queries=gl.buffer(2,bytes(n*9*16)+guard)
        resp=gl.buffer(3,bytes(n*9*8))
        out=gl.buffer(4,bytes(n*16)+guard)
        gl.use(program);u1ui(gl.loc(program,b'count'),n);u1ui(gl.loc(program,b'phase'),0)
        gl.dispatch((n+63)//64,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
        cs=read(cand,n*4+16);qs=read(queries,n*9*4+16)
        assert cs[-16:]==[sentinel]*16 and qs[-16:]==[sentinel]*16
        rs=[]
        for i,c in enumerate(batch):
            computed=candidate(c);actual=tuple(cs[i*4:i*4+4])
            expected=(*computed,1) if computed else (0,0,0,0)
            assert actual==expected,(start+i,c,actual,expected)
            npossible+=computed is not None
            for k,(dx,dz) in enumerate(ring):
                x,z=qs[(i*9+k)*4:(i*9+k)*4+2]
                assert qs[(i*9+k)*4+2:(i*9+k)*4+4]==[0,0]
                if not computed:assert (x,z)==(0,0);rs.extend([0,0]);continue
                assert (x,z)==(computed[0]+dx,computed[1]+dz),(c,k,x,z,computed)
                rs.extend([field(c[4],x,z,c[3]),river(c[4],x,z)])
                nriver+=rs[-1]
        mem=C.create_string_buffer(raw(rs));gl.bind(0x90D2,resp);gl.bdata(0x90D2,len(rs)*4,mem,0x88E8)
        u1ui(gl.loc(program,b'phase'),1);gl.dispatch((n+63)//64,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
        result=read(out,n*4+16);assert result[-16:]==[sentinel]*16
        for i,c in enumerate(batch):
            got=tuple(result[4*i:4*i+3])+(result[4*i+3]&0xffffffff,);expected=ref[start+i]
            assert got==expected,(start+i,c,got,expected)
            naccepted+=bool(got[2])
        for b in [inputs,cand,queries,resp,out]:delete(1,C.byref(b))
    print(f'Stage162: {len(cases)} cells, {npossible} candidate sites, {naccepted} accepted, {nriver} synthetic river samples; exact production CPU vs GLSL Mesa/EGL + UBSan, buffer guards PASS')
if __name__=='__main__':run()
