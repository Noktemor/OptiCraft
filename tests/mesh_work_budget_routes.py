"""Extract and run the actual result collector, and check admission integration.
Synthetic queues/chunks are used, not a GPU benchmark. Optional baseline root.
"""
from pathlib import Path
import subprocess, sys, tempfile, os
here=Path(__file__).resolve().parents[1]
root=Path(sys.argv[1]) if len(sys.argv)>1 else here
c=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
def body(a,b): return c.split(a,1)[1].split(b,1)[0]
collector='void Chunk_Manager::collect_finished_mesh_jobs()'+body('void Chunk_Manager::collect_finished_mesh_jobs()','void Chunk_Manager::rebuild_dirty_chunks()')
flush='void Chunk_Manager::flush_urgent_mesh_rebuilds()'+body('void Chunk_Manager::flush_urgent_mesh_rebuilds()','int Chunk_Manager::first_incomplete_ring()')
planning=body('void Chunk_Manager::capture_finish_planning()','void Chunk_Manager::pump_capture_region()')
pump=body('void Chunk_Manager::pump_capture_region()','Chunk_Manager::Capture_Status')
enqueue=body('void Chunk_Manager::enqueue_mesh_rebuild(','bool Chunk_Manager::is_chunk_wanted(')
clear=body('void Chunk_Manager::clear()','Chunk* Chunk_Manager::get_chunk(')
rebuild=body('void Chunk_Manager::rebuild_dirty_chunks()','void Chunk_Manager::prepare_for_reload()')
def ordered(s,*parts):
    try:
        pos=-1
        for x in parts: pos=s.index(x,pos+1)
        return True
    except ValueError:return False
checks={
 'admission before snapshot allocation':ordered(enqueue,'m_mesh_work_budget.can_admit(urgent)','Mesh_Job job;','job.own_blocks ='),
 'deferred work stays dirty and eligible':ordered(enqueue,'if (!m_mesh_work_budget.can_admit(urgent))','target->mark_mesh_dirty()','m_dirty_scan_clean = false','return;'),
 'urgent retry retained':ordered(enqueue,'if (!m_mesh_work_budget.can_admit(urgent))','if (urgent) request_urgent_mesh_rebuild','return;'),
 'no credit consumed on publication failure':ordered(enqueue,'m_pending_mesh_jobs.push_retained','catch (...) { m_pending_mesh_count.fetch_sub(1); throw; }','m_mesh_work_budget.accepted(urgent)','target->next_mesh_seq()'),
 'old epoch ignored before credit retirement':ordered(collector,'if (result.generation_id != m_generation_id)','continue;','m_mesh_work_budget.completed(result.urgent)','get_instance_id()'),
 'reset after epoch and queue invalidation':ordered(clear,'++m_generation_id','m_completed_urgent_mesh_jobs.clear()','m_mesh_work_budget.reset()'),
 'saturated scan avoided':ordered(rebuild,'m_mesh_work_budget.can_admit(false)','m_chunks.for_each'),
 'urgent request suffix retained':ordered(flush,'m_mesh_work_budget.can_admit(true)','m_urgent_mesh_list.front()','enqueue_mesh_rebuild','m_urgent_mesh_set.erase','m_urgent_mesh_list.pop_front()'),
 'capture planning does not flood generation': 'enqueue_chunk_load(' not in planning and 'm_requested_chunks.size()<max_inflight_chunks()' in pump,
 'capture drains deferred urgent requests':ordered(pump,'if (phase == Capture_Phase::Meshing)','flush_urgent_mesh_rebuilds()','m_urgent_mesh_list.empty()'),
 'emergency pauses backlog construction':ordered(c.split('void Chunk_Manager::load_around(',1)[1],'if (cap == 0) { m_column_backlog_generation=0; m_load_backlog = true; return; }','columns.reserve'),
 'emergency pauses GPU-only offers':ordered(c.split('void Chunk_Manager::pump_gpu_visual_streaming()',1)[1],'m_mesh_work_budget.generation_capacity(1) == 0','offer_gpu_generation(p,gpu_budget)'),
 'emergency releases unsubmitted coordinate storage':ordered(body('void Chunk_Manager::refresh_host_work_budget()','void Chunk_Manager::update_player_position('),'m_mesh_work_budget.emergency_memory() && !capture_active()','std::vector<Chunk_Residency::Column>{}.swap(m_column_load_backlog)','m_gpu_visual_backlog.release()','m_column_backlog_generation = m_gpu_visual_generation = 0','m_load_backlog = true'),
 'emergency preserves accepted CPU generation dependencies':ordered(body('void Chunk_Manager::refresh_host_work_budget()','void Chunk_Manager::update_player_position('),'if (m_world_generator && m_requested_chunks.empty())','release_unused_generation_regions()'),
 'stationary recovery rebuilds both worklists':ordered(c.split('void Chunk_Manager::load_around(',1)[1],'m_column_backlog_generation == m_generation_id','if (!backlog_matches)','m_gpu_visual_generation != m_generation_id','if(gpu_window_changed)'),
 'urgent lane finite':ordered(collector,'processed_urgent < Mesh_Work_Budget::urgent_drain_limit','m_completed_urgent_mesh_jobs.try_pop','if (is_urgent) ++processed_urgent','m_completed_mesh_jobs.try_pop'),
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k,flush=True)
print(f'{sum(checks.values())}/{len(checks)} source checks',flush=True)
code=r'''
#include "world/chunks/Mesh_Work_Budget.h"
#include <chrono>
#include <deque>
#include <memory>
#include <iostream>
#include <cstdint>
#include <utility>
#include <vector>
#include <stdexcept>
#define OC_ZONE(x)
constexpr size_t capture_max_finished_meshes_per_frame=128;
struct Pos {int x=0,y=0,z=0;};
namespace glm {using ivec3=Pos;}
namespace Mesh_Trace { void point(const char*,Pos,uint64_t,size_t){} }
struct Meshes {bool urgent_update=false;std::vector<int> gpu_words;};
struct Mesh_Result {Pos position; uint64_t generation_id=1; Meshes meshes; uint64_t dirty_epoch=0,instance_id=1,seq=1; bool urgent=false,failed=false;};
struct Chunk { Meshes get_meshes(){return {};} uint64_t instance=1, seq=1, dirty=0; int applied=0,marked=0;
 uint64_t get_instance_id(){return instance;} uint64_t get_mesh_seq_issued(){return seq;} uint64_t get_dirty_epoch(){return dirty;}
 bool is_geometry_dirty(){return true;} bool apply_mesh(Meshes){++applied;return true;} void mark_mesh_dirty(){++marked;}void mark_light_dirty(){++marked;}
};
struct Set {int erased=0; bool erase(int,int,int){++erased;return false;}void clear(){}};
template<class T>struct Queue {std::deque<T> q; bool try_pop(T& out){if(q.empty())return false;out=std::move(q.front());q.pop_front();return true;}};
struct Chunk_Manager { Mesh_Work_Budget m_mesh_work_budget; Queue<Mesh_Result> m_completed_urgent_mesh_jobs; Queue<std::unique_ptr<Mesh_Result>> m_completed_mesh_jobs;
 uint64_t m_generation_id=1; Chunk chunk; Set m_pending_mesh_rebuilds,m_mesh_rebuild_requeue; bool loaded=false; int retries=0; bool admit_on_enqueue=false,throw_enqueue=false;
 URGENT_CONTAINER<Pos> m_urgent_mesh_list; Set m_urgent_mesh_set;
 bool capture_active(){return false;} Chunk* get_chunk(int,int,int){return loaded?&chunk:nullptr;} void enqueue_mesh_rebuild(int,int,int,bool u){if(throw_enqueue)throw std::bad_alloc();++retries;if(admit_on_enqueue&&m_mesh_work_budget.can_admit(u))m_mesh_work_budget.accepted(u);}
 void flush_urgent_mesh_rebuilds();
 void collect_finished_mesh_jobs();
 void submit(Mesh_Result r, bool credit=true){if(credit)m_mesh_work_budget.accepted(r.urgent);if(r.urgent||r.failed)m_completed_urgent_mesh_jobs.q.push_back(r);else m_completed_mesh_jobs.q.push_back(std::make_unique<Mesh_Result>(r));}
};
'''.replace('URGENT_CONTAINER','std::deque' if 'pop_front()' in flush else 'std::vector')+collector+flush+r'''
// The same workload also builds against the prior fixed-cap implementation.
template<class B> void memory_sample(B& b,uint64_t total,uint64_t available){if constexpr(requires{b.observe_memory(total,available);})b.observe_memory(total,available);}
template<class B> void owner_sample(B& b,double ms){if constexpr(requires{b.observe_owner_ms(ms);})b.observe_owner_ms(ms);}
template<class B> size_t generation_limit(B& b,size_t base){if constexpr(requires{b.generation_capacity(base);})return b.generation_capacity(base);else return base;}
size_t peak_work(Mesh_Work_Budget& b,bool urgent){size_t n=0;while(b.can_admit(urgent)){b.accepted(urgent);++n;}for(size_t i=0;i<n;++i)b.completed(urgent);return n;}
int main(){int pass=0,total=0;auto check=[&](bool b,const char* msg){++total;pass+=b;std::cout<<(b?"PASS ":"FAIL ")<<msg<<'\n';};
 {Mesh_Work_Budget b;for(size_t i=0;i<b.normal_limit;++i)b.accepted(false);check(!b.can_admit(false)&&b.can_admit(true),"ordinary saturation preserves urgent reserve");for(size_t i=0;i<b.urgent_limit;++i)b.accepted(true);check(!b.can_admit(true)&&b.outstanding()==b.total_limit,"total cap");b.completed(false);check(b.can_admit(false)&&!b.can_admit(true),"urgent cannot consume normal reserve");b.completed(true);check(b.can_admit(true),"urgent credit reusable");b.reset();check(b.outstanding()==0,"epoch reset");}
 {Chunk_Manager m; for(size_t i=0;i<64;++i){Mesh_Result r;r.urgent=true;m.submit(r);}m.submit({});m.collect_finished_mesh_jobs();check(m.m_completed_urgent_mesh_jobs.q.size()==32,"urgent drain bounded");check(m.m_completed_mesh_jobs.q.empty(),"normal lane progresses despite urgent backlog");check(m.m_mesh_work_budget.outstanding()==32,"unloaded stale results retire credits");m.collect_finished_mesh_jobs();check(m.m_mesh_work_budget.outstanding()==0,"second pass releases remaining credits");}
 {Chunk_Manager m;m.loaded=true;Mesh_Result stale;stale.instance_id=2;m.submit(stale);m.chunk.seq=2;Mesh_Result seq;seq.seq=1;m.submit(seq);Mesh_Result fail;fail.seq=2;fail.failed=true;m.submit(fail);Mesh_Result good;good.seq=2;m.submit(good);Mesh_Result old;old.generation_id=0;m.submit(old,false);m.collect_finished_mesh_jobs();check(m.m_mesh_work_budget.outstanding()==0,"stale instance/sequence, failure and success all release exactly once");check(m.chunk.applied==1&&m.chunk.marked==1,"failure and stale results do not apply geometry");}
 {Chunk_Manager m;m.admit_on_enqueue=true;for(int i=0;i<1000;++i)m.m_urgent_mesh_list.push_back({i,0,0});m.flush_urgent_mesh_rebuilds();check(m.retries==64&&m.m_urgent_mesh_list.size()==936,"urgent request admission stops at capacity");m.flush_urgent_mesh_rebuilds();check(m.retries==64&&m.m_urgent_mesh_list.size()==936,"saturated urgent queue untouched");m.m_mesh_work_budget.completed(true);m.flush_urgent_mesh_rebuilds();check(m.retries==65&&m.m_urgent_mesh_list.size()==935,"deferred request resumes without loss");}
 {Chunk_Manager m;m.throw_enqueue=true;for(int i=0;i<3;++i)m.m_urgent_mesh_list.push_back({i,0,0});try{m.flush_urgent_mesh_rebuilds();}catch(const std::bad_alloc&){}check(m.m_urgent_mesh_list.size()==3,"allocation failure preserves deferred suffix");}
 {Chunk_Manager m;for(int i=0;i<1000;++i)m.m_urgent_mesh_list.push_back({i,0,0});m.flush_urgent_mesh_rebuilds();check(m.retries==128&&m.m_urgent_mesh_list.size()==872,"coordinate scan bounded even without mesh allocations");}
 {Mesh_Work_Budget b;size_t high=0,accepted=0,rejected=0;for(size_t frame=0;frame<10000;++frame){for(size_t j=0;j<32;++j){bool u=j%4==0;if(b.can_admit(u)){b.accepted(u);++accepted;}else ++rejected;high=std::max(high,b.outstanding());}for(size_t j=0;j<3;++j){if(!b.can_admit(false))b.completed(false);if(!b.can_admit(true))b.completed(true);}}check(high==b.total_limit&&rejected>0&&accepted>0,"320000 overload admissions bounded");std::cout<<"peak admitted jobs="<<high<<", deferred attempts="<<rejected<<'\n';}
 {constexpr uint64_t GiB=1ull<<30, MiB=1ull<<20; Mesh_Work_Budget b;
  memory_sample(b,16*GiB,2*GiB);check(peak_work(b,false)==256&&peak_work(b,true)==64,"healthy memory preserves limits");
  memory_sample(b,16*GiB,768*MiB);check(peak_work(b,false)==128&&peak_work(b,true)==32&&generation_limit(b,96)==48,"low memory halves admission");
  memory_sample(b,16*GiB,256*MiB);auto normal=peak_work(b,false),urgent=peak_work(b,true);check(normal==64&&urgent==16&&generation_limit(b,96)==24,"critical memory quarters admission");
  std::cout<<"critical RAM: normal="<<normal<<" urgent="<<urgent<<" generation="<<generation_limit(b,96)<<'\n';
  memory_sample(b,16*GiB,600*MiB);check(peak_work(b,false)==64,"memory hysteresis resists oscillation");
  memory_sample(b,16*GiB,2*GiB);check(peak_work(b,false)==128,"memory recovery is staged");
  memory_sample(b,16*GiB,2*GiB);check(peak_work(b,false)==256,"memory fully recovered");
  memory_sample(b,16*GiB,0);check(peak_work(b,false)==0&&peak_work(b,true)==0&&generation_limit(b,96)==0,"zero available halts new work");
  memory_sample(b,0,0);memory_sample(b,16*GiB,17*GiB);check(peak_work(b,false)==0,"invalid sample leaves pressure unchanged");
  memory_sample(b,16*GiB,64*MiB);check(peak_work(b,false)==0,"emergency hysteresis prevents immediate restart");
  memory_sample(b,16*GiB,256*MiB);check(peak_work(b,false)==64&&generation_limit(b,96)==24,"emergency exits to critical pressure");
 }
 {Mesh_Work_Budget b;for(int i=0;i<4;++i)owner_sample(b,25);check(peak_work(b,false)==64&&peak_work(b,true)==64&&generation_limit(b,96)==24,"owner overload throttles optional work, preserves urgent lane");
  for(int i=0;i<7;++i)owner_sample(b,2);check(peak_work(b,false)==64,"no rapid oscillation after one fast streak");
  owner_sample(b,2);check(peak_work(b,false)==128,"owner recovers one level");
  for(int i=0;i<8;++i)owner_sample(b,2);check(peak_work(b,false)==256,"owner recovers full cap");
 }
 {Mesh_Work_Budget b;for(int i=0;i<200;++i)b.accepted(false);memory_sample(b,16ull<<30,1);check(b.outstanding()==200&&!b.can_admit(false),"shrinking cap does not revoke accepted credits");for(int i=0;i<137;++i)b.completed(false);check(b.outstanding()==63&&!b.can_admit(false),"emergency blocks new jobs even after draining");memory_sample(b,16ull<<30,256ull<<20);check(b.outstanding()==63&&b.can_admit(false),"recovery below new cap resumes admission");b.reset();check(b.outstanding()==0,"epoch reset preserves credit accounting");}
 std::cout<<pass<<'/'<<total<<" runtime checks\n";return pass!=total;
}
'''
with tempfile.TemporaryDirectory() as d:
    f=Path(d)/'test.cpp';f.write_text(code);exe=Path(d)/'test'
    subprocess.run(['g++','-std=c++20','-O1','-I'+str(root/'src'),*os.environ.get('MESH_TEST_FLAGS','').split(),str(f),'-o',str(exe)],check=True)
    p=subprocess.run([str(exe)],timeout=10)
# Linux resource constraints: temporary synthetic hierarchy, no cgroup writes.
# The production helpers also run against the real /proc and cgroup mount.
resource_ok=True
if sys.platform.startswith('linux'):
    with tempfile.TemporaryDirectory() as d:
        base=Path(d); mount=base/'cgroup mount'; leaf=mount/'child'; leaf.mkdir(parents=True)
        groups=base/'cgroup'; groups.write_text('0::/scope/child\n')
        mounts=base/'mountinfo'; escaped=str(mount).replace(' ',r'\040')
        mounts.write_text(f'1 0 0:1 /scope {escaped} rw - cgroup2 cgroup rw\n')
        GiB=1<<30; MiB=1<<20
        for directory, values in [(mount,{'memory.max':4*GiB,'memory.high':3*GiB,'memory.current':3*GiB-64*MiB,'cpu.max':'150000 100000'}),
                                  (leaf,{'memory.max':8*GiB,'memory.high':'max','memory.current':GiB,'cpu.max':'max 100000'})]:
            for name,value in values.items(): (directory/name).write_text(str(value)+'\n')
        f=base/'resource.cpp'; f.write_text(r'''
#include "utils/concurrency/Thread_Startup.h"
#include "world/chunks/Mesh_Work_Budget.h"
#include <iostream>
#include <fstream>
using namespace linux_resource_limits;
int main(int argc,char** argv){
 if(argc!=4)return 2;
 int pass=0,total=0; auto check=[&](bool b,const char* msg){++total;pass+=b;std::cout<<(b?"PASS ":"FAIL ")<<msg<<'\n';};
 constexpr uint64_t GiB=1ull<<30,MiB=1ull<<20;
 const std::string mount=argv[3],leaf=mount+"/child";
 const auto paths=cgroup2_ancestors(argv[1],argv[2]);
 check(paths==std::vector<std::string>{leaf,mount},"resolve nested mount root and escaped mount path");
 auto memory=constrain_memory({16*GiB,10*GiB},paths);
 check(memory.total==3*GiB&&memory.available==64*MiB,"ancestor memory.high caps headroom");
 check(constrain_cpu(16,paths)==2,"ancestor fractional CPU quota rounds up");
 check(constrain_cpu(1,paths)==1,"CPU affinity remains stronger than quota");
 Mesh_Work_Budget budget;budget.observe_memory(memory.total,memory.available);
 check(budget.normal_capacity()==64&&budget.urgent_capacity()==16,"hierarchical pressure reaches admission controller");
 std::ofstream(mount+"/memory.high")<<"max\n";
 memory=constrain_memory({16*GiB,10*GiB},paths);
 check(memory.total==4*GiB&&memory.available==GiB+64*MiB,"unlimited soft limit retains hard limit");
 std::ofstream(leaf+"/memory.max")<<0;
 memory=constrain_memory({16*GiB,10*GiB},paths);
 check(memory.valid()&&memory.available==0,"zero hard limit is exhaustion");
 std::ofstream(leaf+"/memory.max")<<"max";
 std::ofstream(mount+"/memory.max")<<"max";
 check(constrain_memory({16*GiB,10*GiB},paths).available==10*GiB,"unlimited groups preserve host estimate");
 std::ofstream(leaf+"/cpu.max")<<"0 0";
 check(constrain_cpu(16,paths)==2,"invalid child period does not erase parent quota");
 uint64_t n=7;
 check(!parse_number("18446744073709551616",n)&&n==7&&!parse_number("-1",n)&&!parse_number("max",n),"invalid/overflowed counters rejected");
 check(!safe_absolute_path("/scope/../other")&&!safe_absolute_path("relative"),"unsafe paths rejected");
 std::ofstream(argv[1])<<"0::/scope2/child\n";
 check(cgroup2_ancestors(argv[1],argv[2]).empty(),"mount prefix requires component boundary");
 std::ofstream(argv[1])<<"0::/scope\n";
 check(cgroup2_ancestors(argv[1],argv[2])==std::vector<std::string>{mount},"process at visible mount root");
 auto real=cgroup2_ancestors();auto actual=constrain_memory({16*GiB,16*GiB},real);
 std::cout<<"actual effective CPUs="<<available_cpu_threads()<<" cgroup paths="<<real.size()<<" effective sample bytes="<<actual.total<<" available="<<actual.available<<'\n';
 check(available_cpu_threads()>=1,"real resource probe is safe");
 std::cout<<pass<<'/'<<total<<" cgroup checks\n";return pass!=total;
}
'''); exe=base/'resource'
        subprocess.run(['g++','-std=c++20','-O1','-I'+str(root/'src'),*os.environ.get('MESH_TEST_FLAGS','').split(),str(f),'-o',str(exe)],check=True)
        resource_ok=subprocess.run([str(exe),str(groups),str(mounts),str(mount)],timeout=10).returncode==0
raise SystemExit(not all(checks.values()) or p.returncode!=0 or not resource_ok)
