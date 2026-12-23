"""Execute production admission and cold parking with deterministic queue substitutes."""
from pathlib import Path
import subprocess,tempfile,os
root=Path(__file__).resolve().parents[1]
source=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
def extract(key):
    a=source.index(key)
    return source[a:source.index('\n}',a)+2]
code=r'''
#include <vector>
#include <variant>
#include <map>
#include <mutex>
#include <atomic>
#include <limits>
#include <cassert>
#include <algorithm>
#include <stdexcept>
#include <iostream>
struct Chunk_Column_Job{int chunk_x=0,chunk_z=0;uint64_t generation_id=1;int priority=9;std::vector<int> chunks;};
using Generation_Job=std::variant<Chunk_Column_Job,int>;
struct Queue{
    std::vector<Generation_Job> data;
    void push_retained(Generation_Job& v,int){data.push_back(std::move(v));}
};
struct Chunk_Manager{
    std::mutex m_job_mutex;
    bool m_stop_workers=false, fail=false;
    uint64_t m_generation_id=1;
    std::atomic<size_t> m_pending_job_count=0;
    Queue m_pending_jobs;
    std::map<int64_t,std::vector<Chunk_Column_Job>> m_region_waiting_columns;
    size_t wakes=0,preps=0;
    int64_t generation_region_key_for_chunk(int x,int z){return int64_t(x)*100000+z;}
    void schedule_region_preparation_locked(int,int,uint64_t,int,int64_t,uint8_t){if(fail)throw std::bad_alloc{};++preps;}
    void wake_workers(){++wakes;}
    bool enqueue_generation_column(Chunk_Column_Job);
    bool park_generation_column(Chunk_Column_Job&,uint8_t);
};
'''
code+=extract('bool Chunk_Manager::enqueue_generation_column(')+'\n'+extract('bool Chunk_Manager::park_generation_column(')
code+=r'''
int main(){
    Chunk_Manager m;
    Chunk_Column_Job job{-8,3,1,9,{123,456}};
    assert(m.enqueue_generation_column(job)&&m.m_pending_job_count==1&&m.preps==0&&m.wakes==1);
    auto cold=std::get<Chunk_Column_Job>(std::move(m.m_pending_jobs.data[0]));
    m.fail=true;try{m.park_generation_column(cold,2);assert(false);}catch(const std::bad_alloc&){}
    assert((cold.chunks==std::vector<int>{123,456}));
    m.fail=false;
    assert(m.park_generation_column(cold,2)&&m.preps==1&&m.wakes==2);
    assert(m.m_region_waiting_columns[-799997].size()==1&&m.m_region_waiting_columns[-799997][0].chunks.size()==2);
    job.generation_id=0;assert(!m.enqueue_generation_column(job)&&!m.park_generation_column(job,1));
    std::cout<<"Owner admission has no generator query; worker park retains exact descriptors on failure PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp=Path(d)/'gate.cpp';exe=Path(d)/'gate';cpp.write_text(code)
    subprocess.run([os.getenv('CXX','g++'),'-std=c++20','-O2',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
