#!/usr/bin/env python3
"""Production light grid, streaming seam scheduler and BFS with isolated mock chunks.
No real Vulkan device or full game runtime is required."""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[2]
h=(root/'src/world/chunks/Chunk.h').read_text()
cpp=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
grid=h[h.index('class Chunk_Light_Grid {'):h.index('using Chunk_Neighbor_Lookup')]
bfs=cpp[cpp.index('    struct Light_BFS_Node {'):cpp.index('    // Ставит узел источника')]
seam=cpp[cpp.index('void Chunk_Manager::relight_block_light_new_chunks('):cpp.index('\n\nnamespace {\n// Отсечение укрытий',cpp.index('void Chunk_Manager::relight_block_light_new_chunks('))]
pre=r'''
#include "utils/configs/Config_World.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include <array>
#include <cassert>
#include <cstring>
#include <deque>
#include <iostream>
#include <map>
#include <set>
#include <tuple>
#include <random>
#define OC_ZONE(x) ((void)0)
struct Chunk_Block_Grid {static constexpr size_t voxel_count=32768;};
'''
stub=r'''
namespace glm {struct ivec3 {int x,y,z; auto operator<=>(const ivec3&) const=default;};}
using Block_ID=uint16_t;
using namespace Generation_Light_Propagation;
static constexpr int k_dx6[6]={1,-1,0,0,0,0},k_dy6[6]={0,0,1,-1,0,0},k_dz6[6]={0,0,0,0,1,-1};
template<class T> using Flat_Queue=std::queue<T>;
struct Block_Registry {
 std::array<bool,65536> trans{};std::array<uint8_t,65536> emission{};
 static Block_Registry& get_instance(){static Block_Registry r;return r;}
 const bool* sky_transparent_table()const{return trans.data();}
 const uint8_t* light_emission_table()const{return emission.data();}
};
struct Chunk {
 Chunk_Light_Grid grid; std::array<Block_ID,voxels> ids{}; unsigned dirty=0;
 Block_ID get_block(int x,int y,int z)const{return ids[y*1024+z*32+x];}
 uint8_t get_light(int x,int y,int z)const{return grid.get_block(x,y,z);}
 void set_light(int x,int y,int z,uint8_t n){grid.set_block(x,y,z,n);}
 void mark_light_dirty(){++dirty;}void compact_light(){grid.compact();}
};
struct Chunk_Manager {
 std::map<glm::ivec3,Chunk> chunks;
 std::map<glm::ivec3,std::vector<uint16_t>> m_light_sources;
 std::vector<glm::ivec3> m_chunks_pending_block_light;
 Chunk* get_chunk(int x,int y,int z){auto it=chunks.find({x,y,z});return it==chunks.end()?nullptr:&it->second;}
 void relight_block_light_new_chunks(size_t);
};
struct Voxel_Cursor {int cx,cy,cz,lx,ly,lz;Chunk* chunk;};
Voxel_Cursor step_cursor(Voxel_Cursor c,int dx,int dy,int dz,Chunk_Manager& m){
 c.lx+=dx;c.ly+=dy;c.lz+=dz;
 auto shift=[](int& i,int& j){if(i<0){i+=32;--j;}else if(i>=32){i-=32;++j;}};
 shift(c.lx,c.cx);shift(c.ly,c.cy);shift(c.lz,c.cz);c.chunk=m.get_chunk(c.cx,c.cy,c.cz);return c;
}
glm::ivec3 light_source_local(uint16_t i){return {int(i&31),int(i>>10),int((i>>5)&31)};}
struct Light_Dirty_Set {std::set<glm::ivec3> chunks;void note(int x,int y,int z,int,int,int){chunks.insert({x,y,z});}};
'''
main=r'''
using Field=std::array<uint8_t,voxels>;
std::vector<uint32_t> pack(const Field& a){std::vector<uint32_t> w(light_words);for(size_t i=0;i<voxels;++i)w[i/4]|=uint32_t(a[i])<<((i&3)*8);return w;}
std::vector<uint32_t> blocks(const Chunk& c){std::vector<uint32_t> w(block_words);for(size_t i=0;i<voxels;++i)w[i/2]|=uint32_t(c.ids[i])<<((i&1)*16);return w;}
// Independent scalar local BFS over one channel at a time.
Field local(const Chunk& c,Field field){
 const auto& tr=Block_Registry::get_instance().trans;
 for(unsigned shift:{0u,4u}){
  std::deque<size_t> q;for(size_t i=0;i<voxels;++i)if(((field[i]>>shift)&15)>1)q.push_back(i);
  while(!q.empty()){
   auto i=q.front();q.pop_front();auto level=(field[i]>>shift)&15;if(level<=1)continue;
   auto p=light_source_local(i);
   for(int d=0;d<6;++d){int x=p.x+k_dx6[d],y=p.y+k_dy6[d],z=p.z+k_dz6[d];if(x<0||x>=32||y<0||y>=32||z<0||z>=32)continue;
    size_t j=y*1024+z*32+x;if(tr[c.ids[j]]&&((field[j]>>shift)&15)<level-1){field[j]=(field[j]&~(15u<<shift))|((level-1)<<shift);q.push_back(j);}}
  }
 }
 return field;
}
int main(){
 auto& reg=Block_Registry::get_instance();reg.trans[0]=true;reg.trans[3]=true;reg.emission[1]=14;reg.emission[3]=10;
 // Conservative admission must ignore metadata writes and detect high halfwords.
 Gpu_Overlay_Work w;std::vector<uint32_t> base(block_words);uint32_t op=0x80000001u;
 assert(w.prepare(0,base,std::span(&op,1))&&!w.may_emit(reg.emission.data()));
 op=1;assert(w.prepare(0,base,std::span(&op,1))&&w.may_emit(reg.emission.data()));
 base.back()=1u<<16;op=0x80000001u;assert(w.prepare(0,base,std::span(&op,1))&&w.may_emit(reg.emission.data()));
 size_t checked=0;
 for(unsigned face=0;face<6;++face)for(unsigned mode=0;mode<4;++mode){
  Chunk_Manager m;glm::ivec3 p{0,0,0},r{k_dx6[face^1],k_dy6[face^1],k_dz6[face^1]};
  // face order is -X,+X,-Y,+Y,-Z,+Z.
  auto& a=m.chunks[p];auto& b=m.chunks[r];
  size_t ia=0,ib=0,n=0;
  for_each_face_pair(face,[&](size_t i,size_t j){if(n++==16*32+16){ia=i;ib=j;}});
  auto stride=face/2==0?1:face/2==1?1024:32;
  ia=(face&1)?ia-4*stride:ia+4*stride;ib=(face&1)?ib+6*stride:ib-6*stride;
  a.ids[ia]=1;b.ids[ib]=3;
  m.m_light_sources[p]={uint16_t(ia)};m.m_light_sources[r]={uint16_t(ib)};
  // Isolated CPU reference per chunk, and seed a roof shadow in high nibble.
  for(auto [pos,c]:std::array<std::pair<glm::ivec3,Chunk*>,2>{{{p,&a},{r,&b}}}){
   Field seed{};for(size_t i=0;i<voxels;++i){seed[i]=reg.emission[c->ids[i]];if(i>>10>=29){seed[i]|=240;auto q=light_source_local(i);c->grid.set_sky(q.x,q.y,q.z,15);}}
   auto light=local(*c,seed);for(size_t i=0;i<voxels;++i) light[i]=(light[i]&15)|(seed[i]&240);
   auto sw=pack(seed),lw=pack(light),bw=blocks(*c);
   bool prelit=(pos==p)?(mode!=2):(mode!=1);
   if(prelit){assert(c->grid.adopt_initial_seeds(sw,bw,reg.emission.data()));auto corrupt=lw;corrupt.back()^=1;assert(!c->grid.adopt_local_block_light(sw,corrupt,bw,reg.trans.data()));Field after{};c->grid.unpack(after.data());assert(after==seed);
    assert(c->grid.adopt_local_block_light(sw,lw,bw,reg.trans.data()));c->grid.unpack(after.data());for(size_t i=0;i<voxels;++i)assert(after[i]==((seed[i]&240)|(light[i]&15)));}
  }
  // Seed the prelit/new chunks in either order and one per frame. Use a scalar
  // global BFS from both emitters as reference, including all seams.
  std::map<glm::ivec3,Field> ref;ref[p][ia]=14;ref[r][ib]=10;
  std::deque<std::pair<glm::ivec3,size_t>> q{{p,ia},{r,ib}};
  while(!q.empty()){
   auto [key,i]=q.front();q.pop_front();auto v=ref[key][i];if(v<=1)continue;auto l=light_source_local(i);
   for(int d=0;d<6;++d){int x=l.x+k_dx6[d],y=l.y+k_dy6[d],z=l.z+k_dz6[d];glm::ivec3 dst=key;
    if(x<0){--dst.x;x+=32;}if(x>=32){++dst.x;x-=32;}if(y<0){--dst.y;y+=32;}if(y>=32){++dst.y;y-=32;}if(z<0){--dst.z;z+=32;}if(z>=32){++dst.z;z-=32;}
    auto c=m.get_chunk(dst.x,dst.y,dst.z);if(!c)continue;size_t j=y*1024+z*32+x;
    if(reg.trans[c->ids[j]]&&ref[dst][j]<v-1){ref[dst][j]=v-1;q.push_back({dst,j});}}
  }
  m.m_chunks_pending_block_light=(mode&1)?std::vector<glm::ivec3>{p,r}:std::vector<glm::ivec3>{r,p};
  m.relight_block_light_new_chunks(1);assert(m.m_chunks_pending_block_light.size()==1);m.relight_block_light_new_chunks(1);
  for(auto& [key,c]:m.chunks){Field after{};c.grid.unpack(after.data());for(size_t i=0;i<voxels;++i){assert((after[i]&15)==ref[key][i]);assert((after[i]&240)==(i>>10>=29?240:0));++checked;}}
 }
 std::cout<<"Stage43: "<<checked<<" streaming light bytes, 24 seam/order/mixed cases, seed adoption, corruption fallback and unchanged skylight PASS\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    p=Path(td); f=p/'handoff.cpp';f.write_text(pre+'\n#include <queue>\n'+grid+stub+bfs+seam+main)
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root/'src'),str(f),'-o',str(p/'handoff')],check=True)
    subprocess.run([str(p/'handoff')],check=True)
