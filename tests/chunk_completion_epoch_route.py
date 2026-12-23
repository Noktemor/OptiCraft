"""Compile actual completion-publishing methods with instrumented queues."""
from pathlib import Path
import subprocess, sys, tempfile
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
c=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
def method(name,next_marker):
    start=c.index('void Chunk_Manager::'+name+'(')
    return c[start:c.index(next_marker,start)]
code=r'''
#include "utils/concurrency/Mpmc_Queue.h"
#include <chrono>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>
namespace Mesh_Trace { constexpr bool on(){return false;} void point(const char*,int){} }
struct TraceChunk { bool has_blocks() const{return false;} };
struct Chunk_Result { uint64_t generation_id=0; std::unique_ptr<int> payload; TraceChunk* chunk=nullptr; int position=0; };
struct Mesh_Result { uint64_t generation_id=0; bool urgent=false,failed=false; int priority=0; std::unique_ptr<int> payload; };
template<class T> struct Probe {
    Mpmc_Queue<T> queue{2};
    std::function<void()> before;
    void push_retained(T& item,int=0){if(before)before();queue.push_retained(item);}
    bool pop(T& item){return queue.try_pop(item);}
};
struct Chunk_Manager {
    std::mutex m_job_mutex;
    bool m_stop_workers=false;
    uint64_t m_generation_id=1;
    Probe<Chunk_Result> m_completed_jobs;
    Probe<Mesh_Result> m_completed_urgent_mesh_jobs;
    Probe<std::unique_ptr<Mesh_Result>> m_completed_mesh_jobs;
    void publish_chunk_result(Chunk_Result);
    void publish_mesh_result(Mesh_Result);
};
'''+method('publish_chunk_result','// A worker may wait')+method('publish_mesh_result','void Chunk_Manager::fail_region_preparation')+r'''
int main(){
    int pass=0,total=0;
    auto check=[&](bool ok,const char* msg){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';};
    for(int lane=0;lane<4;++lane){
        auto send=[&](Chunk_Manager& m,uint64_t epoch){
            if(lane==0)m.publish_chunk_result({epoch,std::make_unique<int>(42)});
            else m.publish_mesh_result({epoch,lane==2,lane==3,1,std::make_unique<int>(42)});
        };
        auto pop=[&](Chunk_Manager& m){
            if(lane==0){Chunk_Result out;return m.m_completed_jobs.pop(out)&&out.payload&&*out.payload==42;}
            if(lane>=2){Mesh_Result out;return m.m_completed_urgent_mesh_jobs.pop(out)&&out.payload&&*out.payload==42;}
            std::unique_ptr<Mesh_Result> out;return m.m_completed_mesh_jobs.pop(out)&&out&&out->payload&&*out->payload==42;
        };
        auto hook=[&](Chunk_Manager& m,std::function<void()> f){
            if(lane==0)m.m_completed_jobs.before=f;else if(lane>=2)m.m_completed_urgent_mesh_jobs.before=f;else m.m_completed_mesh_jobs.before=f;
        };
        Chunk_Manager m;send(m,1);check(pop(m),"current result accepted");
        m.m_generation_id=2;send(m,1);check(!pop(m),"old world result rejected");
        m.m_stop_workers=true;send(m,2);check(!pop(m),"stopped worker result rejected");
        m.m_stop_workers=false;
        bool resetWon=false;hook(m,[&]{std::thread t([&]{if(m.m_job_mutex.try_lock()){resetWon=true;m.m_generation_id=3;m.m_job_mutex.unlock();}});t.join();});
        send(m,2);const bool delivered=pop(m);check(!resetWon&&delivered,"publication excludes reset");
        m.m_generation_id=4;int attempts=0;hook(m,[&]{if(++attempts==1)throw std::bad_alloc();});
        send(m,4);check(attempts==2&&pop(m),"allocation retry retains result");
    }
    std::cout<<pass<<'/'<<total<<" runtime checks\n";return pass!=total;
}
'''
with tempfile.TemporaryDirectory() as d:
    f=Path(d)/'test.cpp';f.write_text(code);out=Path(d)/'test'
    subprocess.run(['g++','-std=c++20','-O2','-pthread','-I'+str(root/'src'),str(f),'-o',str(out)],check=True)
    result=subprocess.run([str(out)],timeout=10)
clear=c.split('void Chunk_Manager::clear() {',1)[1].split('Chunk* Chunk_Manager::get_chunk',1)[0]
section=clear.split('m_pending_jobs.clear();',1)[1].split('\n    }',1)[0]
checks={'disk queue cleared on reset':'m_pending_disk_reads.clear()' in section,'all completion lanes cleared under scheduler lock':all(x+'.clear()' in section for x in ('m_completed_jobs','m_completed_mesh_jobs','m_completed_urgent_mesh_jobs'))}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)} source checks')
raise SystemExit(result.returncode!=0 or not all(checks.values()))
