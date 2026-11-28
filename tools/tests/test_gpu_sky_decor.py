#!/usr/bin/env python3
"""Exact seeded sky intervals on CPU/compute, including solid islands."""
import ctypes as C
from pathlib import Path
import struct,subprocess,tempfile
import test_vulkan_stage90_93_climate as gl
root=gl.ROOT
cpp=r'''
#include "world/generation/Sky_FP32.h"
#include <fstream>
#include <memory>
#include <iostream>
#include <algorithm>
int main(int argc,char** argv){
 auto env=initOpenSimplex();std::array<const OpenSimplexGradients*,8> fields{};
 unsigned seed=std::stoul(argv[1]);bool ground=std::stoi(argv[2]);
 for(int i=0;i<8;++i)fields[i]=newOpenSimplexGradients(env,seed+i*314159);
 auto tables=std::make_unique<Gpu_Climate_Tables>();if(!Gpu_Climate_Tables::build(env,fields,*tables))return 1;
 auto climate=std::make_unique<Worldgen_FP32::Climate>(*tables);Worldgen_FP32::Sky sky(*climate,-256,1024);
 int x0=0,z0=0;bool found=false;
 for(int z=-12000;z<=12000&&!found;z+=192)for(int x=-12000;x<=12000;x+=192){auto c=sky.skyColumn(x,z,seed,1024,ground);for(auto r:c.ranges)if(r.x<=r.y){x0=x/32*32;z0=z/32*32;found=true;break;}if(found)break;}
 if(!found)return 2;
 std::ofstream out(argv[3],std::ios::binary);out.write(reinterpret_cast<char*>(tables.get()),sizeof(*tables));out.write(reinterpret_cast<char*>(&x0),4);out.write(reinterpret_cast<char*>(&z0),4);
 int active=0;
 auto div=[](int x,int d){return x/d-int(x<0&&x%d!=0);};
 auto hash=[&](int x,int z,uint32_t salt){auto h=sky.skyHash(x,z,seed,salt);return uint64_t(h.x)|(uint64_t(h.y)<<32);};
 auto mix=[](uint64_t h){h=(h^(h>>30))*0xbf58476d1ce4e5b9ULL;h=(h^(h>>27))*0x94d049bb133111ebULL;return h^(h>>31);};
 for(int z=-8;z<40;++z)for(int x=-8;x<40;++x){int wx=x0+x,wz=z0+z,gx=div(wx,13),gz=div(wz,13);uint64_t h=hash(gx,gz,0x5a71);
  std::array<glm::ivec4,4> records;records.fill(glm::ivec4(1,0,0,0));
  if((h>>40)%100<62&&wx==gx*13+6+int((h>>8)%7)-3&&wz==gz*13+6+int((h>>24)%7)-3){
   auto c=sky.skyColumn(wx,wz,seed,1024,ground);int count=0,begin=0;bool inside=false;
   int cx=div(wx,16),cz=div(wz,16),tx=div(cx,6),tz=div(cz,6);
   auto vh=mix(uint64_t(seed)^(uint64_t(11)<<48));vh=mix(vh^(uint64_t(int64_t(tx))*0x9e3779b185ebca87ULL));vh=mix(vh^(uint64_t(int64_t(tz))*0xc2b2ae3d27d4eb4fULL));
   int handle=396+(uint32_t((cz-tz*6)*6+cx-tx*6)+uint32_t(vh%36))%36;
   uint64_t vine=hash(wx,wz,0x5a75);uint32_t flags=uint32_t(hash(wx,wz,0x5a74)%5==0);if(vine%100<58)flags|=(3+uint32_t((vine>>12)%10))<<8;
   for(int y=200;y<=1025;++y){bool solid=y<=1024&&sky.skySolid(c,y);if(solid&&!inside){begin=y;inside=true;}if(!solid&&inside){if(count<4){records[count++]={begin,y-1,handle,int(flags)};++active;}inside=false;}}
  }
  out.write(reinterpret_cast<char*>(records.data()),64);
 }
 std::cerr<<"Seed "<<seed<<": "<<active<<" nonempty sky decoration segments\n";if(!active)return 3;

}
'''
p=gl.program('worldgen_sky_decor.comp',b'uniform int origin_x,origin_z,min_y,max_y;uniform uint seed,ground;')
with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'test.cpp').write_text(cpp)
 subprocess.run(['cc','-O2','-c',str(root/'external/opensimplex/OpenSimplex2S.c'),'-o',str(d/'noise.o')],check=True)
 subprocess.run(['c++','-std=c++20','-O3','-march=native','-ffp-contract=fast','-I'+str(root/'src'),'-I'+str(root/'external/opensimplex'),str(d/'test.cpp'),str(d/'noise.o'),'-o',str(d/'test')],check=True)
 for seed,ground in [(1,1),(42,1),(4202026,1),(777,1),(123,0),(777,0)]:
  subprocess.run([str(d/'test'),str(seed),str(ground),str(d/'data')],check=True)
  data=(d/'data').read_bytes();off=0;buffers=[]
  for slot,size in enumerate([8*2048*4,8*2048*16,32*32]):buffers.append(gl.buffer(slot,data[off:off+size]));off+=size
  x,z=struct.unpack('<2i',data[off:off+8]);off+=8;expected=data[off:];guard=b'\xa5'*32;out=gl.buffer(3,bytes(len(expected))+guard)
  gl.use(p)
  for name,value in [('origin_x',x),('origin_z',z),('min_y',-256),('max_y',1024)]:gl.set_int(p,name,value)
  for name,value in [('seed',seed),('ground',ground)]:gl.u1v(gl.loc(p,name.encode()),1,(gl.u*1)(value))
  gl.dispatch(36,1,1);gl.barrier(0x2000);actual=C.create_string_buffer(len(expected)+32);gl.bind(0x90D2,out);gl.getsub(0x90D2,0,len(actual),actual)
  if actual.raw[:-32]!=expected:
   a=list(struct.iter_unpack('<2i',actual.raw[:-32]));b=list(struct.iter_unpack('<2i',expected));bad=[(i,x,y) for i,(x,y) in enumerate(zip(a,b)) if x!=y];raise AssertionError((seed,x,z,len(bad),bad[:8]))
  assert actual.raw[-32:]==guard
  solids=sum(lo<=hi for lo,hi,handle,flags in struct.iter_unpack('<4i',expected));assert solids>0
  print(f'Seed {seed}, ground={ground}, origin={x},{z}: 9216 exact decoration segments; {solids} nonempty',flush=True)
