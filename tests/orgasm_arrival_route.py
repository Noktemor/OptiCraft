"""Use a virtual clock to test production collector control flow, independent of GPU/OS timing."""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
s=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
i=s.index('void Chunk_Manager::collect_finished_chunks()')
body=s[i:s.index('\n}',i)+2].replace('std::chrono::steady_clock::now()', 'Clock::now()')
code=r'''
#include "world/chunks/Orgasm_Window.h"
#include <cassert>
#include <chrono>
#include <memory>
#include <iostream>
#define OC_ZONE(x)
using namespace std::chrono;
struct Clock {
    static inline microseconds t{};
    static auto now(){return t;}
};
struct Region_File {struct Key{int x,y,z;};};
struct Pos {int x=0,y=0,z=0;};
struct Chunk {bool is_modified(){return false;}};
struct DummyLease{uint64_t ticket()const{return 1;}};
struct Chunk_Result {Pos position{};int generation_id=1;std::unique_ptr<Chunk> chunk;DummyLease lease;};
struct Queue {
    int popped=0;
    bool try_pop(Chunk_Result& result){
        if(popped==100)return false;
        result.position.x=++popped;
        result.chunk=std::make_unique<Chunk>();
        return true;
    }
};
struct Stub {
    bool blocked=false;
    bool pending(){return blocked;}
    bool is_owner(){return false;}
    void erase(int,int,int,uint64_t){}
    bool matches(int,int,int,uint64_t ticket){return ticket==1;}
    bool open_region(int){return false;}
    bool has_saved(bool,Region_File::Key){return false;}
    int advanced=0;
    void advance(microseconds){++advanced;}
    void advance_light_checkpoints(microseconds){}
};
struct Chunk_Manager {
    Stub m_legacy_gpu_service,m_chunk_arrival,m_requested_chunks,m_world_file,m_light_system;
    Stub* m_chunk_io=&m_world_file;
    Queue m_completed_jobs;
    Chunk_Result m_chunk_arrival_waiting;
    bool capture=false, fail=false, m_vulkan_primary=false,m_gpu_generation_producer=false,m_load_backlog=false;
    int m_generation_folder=0,m_generation_id=1,m_column_backlog_generation=1;
    int cost=0,published=0;
    static constexpr size_t capture_max_finished_chunks_per_frame=37;
    bool capture_active(){return capture;}
    void pump_gpu_worldgen(){}
    void return_stalled_gpu_pending_to_cpu(){}
    void resume_chunk_arrival(){}
    bool cpu_generation_excluded(Pos){return false;}
    bool is_chunk_wanted(Pos){return true;}
    bool is_chunk_loaded(int,int,int){return false;}
    bool gpu_generation_candidate(Pos){return false;}
    bool register_arrived_chunk(Chunk_Result& r){
        if(fail)throw std::bad_alloc();
        assert(r.position.x==published+1);
        ++published;Clock::t+=microseconds(cost);return true;
    }
    void collect_finished_chunks();
};
''' +body+r'''
int main(){
    for(auto [us,want]:{std::pair{0,24},std::pair{50,24},std::pair{100,13},
                         std::pair{250,5},std::pair{1250,1},std::pair{5000,1}}){
        Chunk_Manager m;m.cost=us;m.collect_finished_chunks();
        assert(m.published==want&&m.m_light_system.advanced==1);
        while(m.published<100)m.collect_finished_chunks();
        assert(m.published==100);
    }
    Chunk_Manager m;m.m_chunk_arrival.blocked=true;m.collect_finished_chunks();
    assert(!m.m_completed_jobs.popped&&!m.m_light_system.advanced);
    m.m_chunk_arrival.blocked=false;m.fail=true;m.collect_finished_chunks();
    assert(m.m_chunk_arrival_waiting.chunk && m.m_completed_jobs.popped==1);
    m.fail=false;m.collect_finished_chunks();assert(m.published==24&&m.m_completed_jobs.popped==24);
    m.capture=true;m.cost=5000;m.collect_finished_chunks();assert(m.published==61);
    std::cout<<"Collector: 6 costs, backpressure, allocation retry, capture OK\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp)/'test.cpp';p.write_text(code)
    subprocess.run([os.environ.get('CXX','g++'),'-std=c++20','-O2','-I'+str(root/'src'),str(p),'-o',tmp+'/test'],check=True)
    subprocess.run([tmp+'/test'],check=True)
