#!/usr/bin/env python3
"""Execute real manager registration/publication/lookup functions with a small table fixture.
The nine secondary stages are fault-injected stubs, not a running game.
"""
import argparse, os, subprocess, tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));p.add_argument('--glm-include',default='/usr/include');p.add_argument('--sanitize',action='store_true');p.add_argument('--promotion-only',action='store_true');a=p.parse_args()
root=a.project.resolve();c=(root/'src/world/chunks/Chunk_Manager.cpp').read_text();h=(root/'src/world/chunks/Chunk_Manager.h').read_text()
def body(text,signature):
    start=text.index(signature);return text[start:text.index('\n}',start)+2]
methods=[body(c,sig) for sig in ['bool Chunk_Manager::register_arrived_chunk(', 'bool Chunk_Manager::resume_chunk_arrival(', 'bool Chunk_Manager::is_chunk_loaded(', '\nChunk* Chunk_Manager::get_chunk(', '\nconst Chunk* Chunk_Manager::get_chunk(', 'const std::vector<Renderable_Chunk>& Chunk_Manager::get_vulkan_resident_chunks(']]
count=next(x.strip() for x in h.splitlines() if 'size_t get_loaded_count() const' in x)
traversal=h[h.index('    template<class Visitor>\n    void for_each_loaded_chunk_position'):h.index('    size_t gpu_visual_scan_count()')]
visible='bool chunk_visible(int cx,int cy,int cz) const noexcept {return m_chunk_arrival.visible({cx,cy,cz});}' if 'bool chunk_visible(' in h else ''
source=r'''
#include "world/chunks/Chunk_Arrival_Journal.h"
#include "utils/profiling/Mesh_Trace.h"
#include "world/chunks/Gpu_Promotion_Commit_Inbox.h"
#include <glm/glm.hpp>
#include <map>
#include <tuple>
#include <memory>
#include <vector>
#include <array>
#include <iostream>
#include <algorithm>
#include <cstdint>
#include <new>
#define OC_ZONE(x) ((void)0)
struct Chunk {bool has_blocks()const{return true;} int dirty=0; bool modified=false; void mark_modified(){modified=true;} void set_chunk_manager(void*){} void set_texture_atlas(void*){} uint64_t get_mesh_version()const{return 0;} void mark_mesh_dirty(){++dirty;} };
using Chunk_Ptr=std::unique_ptr<Chunk>;
struct Table {
 std::map<std::tuple<int,int,int>,Chunk_Ptr> values;
 bool contains(int x,int y,int z)const{return values.contains({x,y,z});}
 Chunk* find(int x,int y,int z){auto i=values.find({x,y,z});return i==values.end()?nullptr:i->second.get();}
 const Chunk* find(int x,int y,int z)const{auto i=values.find({x,y,z});return i==values.end()?nullptr:i->second.get();}
 void insert_or_assign(int x,int y,int z,Chunk_Ptr&& c){values.insert_or_assign({x,y,z},std::move(c));}
 size_t size()const{return values.size();}
 template<class F>void for_each(F f)const{for(auto& [k,v]:values){auto [x,y,z]=k;f(glm::ivec3{x,y,z},v);}}
};
struct Renderable_Chunk {glm::ivec3 position;void* meshes;uint64_t version;};
struct Chunk_Result{glm::ivec3 position;uint64_t generation;Chunk_Ptr chunk;};
class Chunk_Manager {public:
 struct Region {bool encoded=false; bool invalidate_recovery_snapshot(glm::ivec3){return encoded;}}; Region* m_gpu_persistence_region=nullptr;
 Table m_chunks; Chunk_Arrival_Journal<glm::ivec3,9> m_chunk_arrival;
 bool m_chunk_arrival_deferred=false,m_vulkan_primary=false;
 uint64_t m_gpu_arrival_ticket=0; OptiCraft::Gpu_Promotion_Commit_Inbox m_gpu_promotion_commit_inbox;
 uint64_t m_chunk_set_epoch=0,m_vulkan_resident_epoch=~0ull;
 void* m_texture_atlas=nullptr;std::vector<Renderable_Chunk> m_vulkan_resident_cache;
 int fault=-1; std::array<int,9> done{};bool capture_active()const{return false;}
 bool register_arrived_chunk(Chunk_Result&);bool resume_chunk_arrival()noexcept;
 bool is_chunk_loaded(int,int,int)const;Chunk* get_chunk(int,int,int);const Chunk* get_chunk(int,int,int)const;
 const std::vector<Renderable_Chunk>& get_vulkan_resident_chunks();
 void apply_chunk_arrival_stage(const glm::ivec3& p,size_t i){assert(m_chunks.contains(p.x,p.y,p.z));if(int(i)==fault)throw std::bad_alloc();++done[i];}
'''+count+'\n'+traversal+visible+'\n};\n'+'\n'.join(methods)+r'''
int main(){int ok=0,total=0;auto check=[&](bool b,const char* name,int stage){++total;ok+=b;std::cout<<(b?"PASS ":"FAIL ")<<name<<" stage="<<stage<<'\n';};
#ifndef PROMOTION_ONLY
 for(int i=0;i<9;++i){Chunk_Manager m;Chunk_Result old{{0,0,0},1,std::make_unique<Chunk>()};m.register_arrived_chunk(old);m.done={};auto epoch=m.m_chunk_set_epoch;auto* neighbor=m.get_chunk(0,0,0);m.get_vulkan_resident_chunks();
 m.fault=i;Chunk_Result incoming{{1,0,0},1,std::make_unique<Chunk>()};auto* original=incoming.chunk.get();check(m.register_arrived_chunk(incoming)&&!incoming.chunk,"authority transferred",i);
 check(m.m_chunks.find(1,0,0)==original,"private object retained",i);
 check(!m.get_chunk(1,0,0)&&!static_cast<const Chunk_Manager&>(m).get_chunk(1,0,0),"both public lookups hidden",i);
 check(!m.is_chunk_loaded(1,0,0)&&m.get_loaded_count()==1,"logical residency hidden",i);
 check(m.m_chunk_set_epoch==epoch,"epoch not published",i);
 int visited=0;m.for_each_loaded_chunk_position([&](auto p){if(p.x==1)visited++;});check(visited==0,"public traversal hidden",i);
 check(m.get_vulkan_resident_chunks().size()==1,"warm Vulkan list hidden",i);
 m.m_vulkan_resident_epoch=~0ull;check(m.get_vulkan_resident_chunks().size()==1,"cold Vulkan list hidden",i);
 check(m.get_chunk(0,0,0)==neighbor,"existing neighbor still visible",i);
 Chunk_Result duplicate{{1,0,0},1,std::make_unique<Chunk>()};check(!m.register_arrived_chunk(duplicate)&&duplicate.chunk,"duplicate rejected without moving",i);
 for(int k=0;k<3;++k)m.resume_chunk_arrival();check(m.m_chunk_arrival.pending()&&m.m_chunk_arrival.next()==size_t(i),"persistent failure retains stage",i);
 m.fault=-1;check(m.resume_chunk_arrival()&&m.get_chunk(1,0,0)==original&&m.get_loaded_count()==2,"retry publishes same object",i);
 check(m.m_chunk_set_epoch==epoch+1&&m.get_vulkan_resident_chunks().size()==2,"epoch and cache agree",i);
 check(std::all_of(m.done.begin(),m.done.end(),[](int n){return n==1;}),"stages completed exactly once",i);
 check(neighbor->dirty==1,"deferred publication invalidates neighbor",i);
 m.resume_chunk_arrival();check(m.m_chunk_set_epoch==epoch+1,"idle retry does not republish",i);
 }
 Chunk_Manager m;Chunk_Result r{{0,0,0},1,std::make_unique<Chunk>()};check(m.register_arrived_chunk(r)&&m.get_loaded_count()==1&&m.m_chunk_set_epoch==1,"normal publication",-1);
 Chunk_Manager recovered;Chunk_Manager::Region region{true};recovered.m_gpu_persistence_region=&region;Chunk_Result rr{{0,0,0},1,std::make_unique<Chunk>()};check(recovered.register_arrived_chunk(rr)&&recovered.get_chunk(0,0,0)->modified,"CPU acquisition schedules durable revocation",-1);
#else
 using Q=OptiCraft::Gpu_Promotion_Commit_Inbox;using S=Q::Status;
 auto payload=[](uint64_t t){return Q::Payload{t,100+t,1,0,0,1,{1},{2}};};
 for(int i=0;i<9;++i){Chunk_Manager m;m.fault=i;auto& q=m.m_gpu_promotion_commit_inbox;
 auto a=q.submit(payload(1));auto b=q.submit(payload(2));int applies=0;
 auto apply=[&](const Q::Payload& p){++applies;Chunk_Result incoming{{1,0,0},1,std::make_unique<Chunk>()};bool inserted=m.register_arrived_chunk(incoming);
#ifdef DEFERRED_PROMOTION
 if(!inserted)return Q::Apply_Result::Rejected;
 if(m.m_chunk_arrival.pending()){m.m_gpu_arrival_ticket=p.ticket;return Q::Apply_Result::Accepted;}
 return Q::Apply_Result::Committed;
#else
 return inserted;
#endif
 };
 check(q.drain(apply)==1&&applies==1,"one reconstruction",i);
 check(m.m_chunks.contains(1,0,0)&&!m.is_chunk_loaded(1,0,0),"authority private",i);
 check(a.status()!=S::Committed&&a.status()!=S::Rejected&&a.status()!=S::Canceled,"GPU source cannot retire",i);
 check(!a.cancel(),"cannot cancel accepted authority",i);
 q.invalidate(1);q.reset();
 check(b.status()==S::Canceled,"reset cancels only pending",i);
 check(a.status()!=S::Committed&&a.status()!=S::Canceled,"reset preserves deferred handoff",i);
 check(!q.submit(payload(1)),"duplicate accepted ticket rejected",i);
 for(int retry=0;retry<3;++retry)m.resume_chunk_arrival();
 check(m.m_chunk_arrival.pending()&&m.m_chunk_set_epoch==0&&applies==1,"no replay during repeated failure",i);
 check(a.status()!=S::Committed,"persistent failure cannot retire GPU",i);
#ifdef DEFERRED_PROMOTION
 check(!q.publish_accepted(2),"stale completion rejected",i);
#else
 check(false,"stale completion rejected",i);
#endif
 m.fault=-1;check(m.resume_chunk_arrival()&&m.is_chunk_loaded(1,0,0),"publish same chunk on retry",i);
 check(a.status()==S::Committed&&m.m_chunk_set_epoch==1&&applies==1,"ack only after visibility",i);
 check(bool(q.submit(payload(3))),"capacity restored",i);
 check(m.resume_chunk_arrival()&&m.m_chunk_set_epoch==1,"no duplicate publication",i);
 }
#endif
 std::cout<<ok<<'/'<<total<<'\n';return ok!=total;}
'''
with tempfile.TemporaryDirectory() as d:
    d=Path(d);(d/'main.cpp').write_text(source);flags=['-std=c++20','-O1','-g','-I'+str(root/'src'),'-I'+a.glm_include]
    if a.promotion_only:flags+=['-DPROMOTION_ONLY']
    if 'enum class Apply_Result' in (root/'src/world/chunks/Gpu_Promotion_Commit_Inbox.h').read_text():flags+=['-DDEFERRED_PROMOTION']
    if a.sanitize:flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']
    subprocess.run([os.environ.get('CXX','g++'),*flags,str(d/'main.cpp'),'-o',str(d/'test')],check=True)
    raise SystemExit(subprocess.run([str(d/'test')]).returncode)
