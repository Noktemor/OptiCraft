"""Exercise the actual Chunk_Manager scheduler selection/publication snippets.
Uses a deterministic reset interleaving and a queue publication probe, not a game run.
"""
from pathlib import Path
import subprocess, sys, tempfile
root = Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
c = (root/'src/world/chunks/Chunk_Manager.cpp').read_text()
w = c.split('void Chunk_Manager::worker_loop(bool dedicated_gl_input) {',1)[1].split('bool Chunk_Manager::is_chunk_loaded',1)[0]
start = w.index('        {\n            std::unique_lock<std::mutex> lock(m_job_mutex);')
end = w.index('\n        if (gpu_validation)',start)
selection = w[start:end]
if '// Cold-region preparation is popped first' in w:
    selection += w[w.index('        // Cold-region preparation is popped first'):w.index('        // Mark each column level')]
publish = 'bool Chunk_Manager::publish_generation_job' + c.split('bool Chunk_Manager::publish_generation_job',1)[1].split('\nvoid Chunk_Manager::publish_mesh_result',1)[0]
code = r'''
#include "utils/concurrency/Priority_Bucket_Queue.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <variant>
struct Chunk_Column_Job { int id=0; };
struct Chunk_Build_Job { int id=0; };
using Generation_Job=std::variant<Chunk_Column_Job,Chunk_Build_Job>;
struct Mesh_Job { int id=0; };
struct Region_Prep_Job {};
struct Gpu_Validation_Job {};
template<class T> struct ProbeQueue {
    Priority_Bucket_Queue<T,1,8,2> q;
    std::function<void()> afterPop, beforePush;
    bool try_pop(T& t) { if(!q.try_pop(t))return false; if(afterPop)afterPop(); return true; }
    void push_retained(T& t,int p) { if(beforePush)beforePush(); q.push_retained(t,p); }
};
struct Chunk_Manager {
    std::mutex m_job_mutex;
    std::condition_variable m_job_available;
    bool m_stop_workers=false;
    std::atomic<bool> m_vulkan_primary_worker=false;
    std::atomic<int> m_sleepers=0;
    std::atomic<size_t> m_pending_job_count=0,m_pending_mesh_count=0;
    ProbeQueue<Generation_Job> m_pending_jobs;
    ProbeQueue<std::unique_ptr<Mesh_Job>> m_pending_mesh_jobs;
    std::deque<Region_Prep_Job> m_pending_region_prep_jobs;
    std::deque<Gpu_Validation_Job> m_gpu_validation_pending;
    uint64_t m_generation_id=1;
    std::shared_ptr<const int> world_generator_snapshot(){return {};}
    void wake_workers(){m_job_available.notify_all();}
    bool publish_generation_job(Generation_Job&,int,uint64_t);
    void select(bool dedicated_gl_input) {
        while(true) {
            Generation_Job generation_item;
            Chunk_Column_Job column_job;
            Chunk_Build_Job build_job;
            Region_Prep_Job region_prep_job;
            std::optional<Gpu_Validation_Job> gpu_validation;
            std::unique_ptr<Mesh_Job> pending_mesh;
            bool has_build_job=false,has_region_prep_job=false,has_mesh_job=false;
            std::shared_ptr<const int> generatorLease;
            const int* generator=nullptr;
            bool mesh_dedicated=false;
''' + selection + r'''
            return;
        }
    }
};
''' + publish + r'''
int main() {
    int pass=0,total=0;
    auto check=[&](bool ok,const char* label){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
    for(bool mesh:{false,true}) {
        Chunk_Manager m;
        auto& count=mesh?m.m_pending_mesh_count:m.m_pending_job_count;
        count=1;
        if(mesh){auto p=std::make_unique<Mesh_Job>();m.m_pending_mesh_jobs.push_retained(p,0);}
        else{Generation_Job j{};m.m_pending_jobs.push_retained(j,0);}
        bool resetWon=false;
        auto reset=[&]{std::thread other([&]{if(m.m_job_mutex.try_lock()){resetWon=true;count.store(0);m.m_job_mutex.unlock();}});other.join();};
        if(mesh)m.m_pending_mesh_jobs.afterPop=reset;else m.m_pending_jobs.afterPop=reset;
        m.select(false);
        check(!resetWon && count==0,mesh?"mesh pop/reset atomic":"generation pop/reset atomic");
        if(count!=0)std::cout<<"counter after race: "<<count<<'\n';
    }
    {
        Chunk_Manager m;Generation_Job j{};bool reserved=false;
        m.m_pending_jobs.beforePush=[&]{reserved=m.m_pending_job_count==1;};
        check(m.publish_generation_job(j,0,1)&&reserved&&m.m_pending_job_count==1,"reserve generation credit before publish");
        m.select(false);check(m.m_pending_job_count==0,"ordinary dispatch drains credit");
    }
    {
        Chunk_Manager m;Generation_Job j{};int attempts=0;bool consistent=true;
        m.m_pending_jobs.beforePush=[&]{consistent &= m.m_pending_job_count==1;if(++attempts==1)throw std::bad_alloc();};
        check(m.publish_generation_job(j,0,1)&&consistent&&attempts==2&&m.m_pending_job_count==1,"failed publication rolls back before retry");
        m.select(false);check(m.m_pending_job_count==0,"retried dispatch drains credit");
    }
    {
        Chunk_Manager m;Generation_Job j{};m.m_stop_workers=true;
        check(!m.publish_generation_job(j,0,1)&&m.m_pending_job_count==0,"stop rejects pending credit");
    }
    std::cout<<pass<<'/'<<total<<" runtime checks\n";return pass!=total;
}
'''
with tempfile.TemporaryDirectory() as d:
    f=Path(d)/'test.cpp'; f.write_text(code)
    bin=Path(d)/'test'
    subprocess.run(['g++','-std=c++20','-O2','-pthread','-I'+str(root/'src'),str(f),'-o',str(bin)],check=True)
    result=subprocess.run([str(bin)],timeout=10)
mesh=c.split('{ OC_ZONE("enqueue: push job + wake workers");',1)[1].split('bool Chunk_Manager::is_chunk_wanted',1)[0]
column=c.split('bool Chunk_Manager::enqueue_generation_column',1)[1].split('// Caller holds m_job_mutex',1)[0]
checks={
 'mesh reserve before publish': 'm_pending_mesh_count.fetch_add(1)' in mesh and mesh.index('m_pending_mesh_count.fetch_add(1)') < mesh.index('m_pending_mesh_jobs.push'),
 'mesh rollback': 'catch (...) { m_pending_mesh_count.fetch_sub(1); throw; }' in mesh,
 'column reserve before publish': column.index('m_pending_job_count.fetch_add(1)') < column.index('m_pending_jobs.push'),
 'column rollback': 'catch (...) { m_pending_job_count.fetch_sub(1); throw; }' in column,
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)} source checks')
raise SystemExit(result.returncode!=0 or not all(checks.values()))
