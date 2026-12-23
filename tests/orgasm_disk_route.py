"""Run the actual reader loop against instrumented storage and light substitutes."""
from pathlib import Path
import tempfile,subprocess,os
root=Path(__file__).resolve().parents[1]
source=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
start=source.index('void Chunk_Manager::disk_reader_loop()')
reader=source[start:source.index('\n}',start)+2]
code=r'''
#include "world/chunks/Orgasm_Disk_Queue.h"
#include "world/chunks/Orgasm_Deadline_Latency.h"
#include <cassert>
#include <memory>
#include <optional>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <iostream>
struct Pos{int x,y,z;};
struct DummyLease{uint64_t ticket()const{return 1;}};
struct Chunk_Job{Pos position;uint64_t generation_id;int priority;Chunk_Residency::Request_Timing timing{};DummyLease lease{};bool visual_priority=false;};
struct World_Generator{};
struct Texture_Atlas{};
struct Region_File{using Key=Pos;};
struct World_File{auto open_region(std::string){return std::make_shared<Region_File>();}};
namespace Resolved_Block_Light_Cache{using Snapshot=std::shared_ptr<int>;}
namespace Resolved_Sky_Light_Cache{using Snapshot=std::shared_ptr<int>;}
struct Chunk {
    int x,data=0;
    void trace_disk_channels(bool b,bool s){assert(b==(x==3||x==4) && s==(x==4));}
    int& get_blocks_mutable(){return data;}
    void recalculate_metadata(){assert(x==data);}
    void clear_modified(){}
    void set_texture_atlas(const Texture_Atlas*){}
};
struct Pool {Chunk* acquire(int x,int,int,const World_Generator&){return new Chunk{x};}};
struct Chunk_Slot_Release{Pool* pool=nullptr;void operator()(Chunk* p)const{delete p;}};
using Chunk_Ptr=std::unique_ptr<Chunk,Chunk_Slot_Release>;
struct Chunk_IO{
    static constexpr size_t kReadReserve=64;
    static constexpr uint32_t kNone=999;
    std::vector<int> batches;
    int released[64]{};
    void read_batch(auto,const std::vector<Pos>& keys,std::vector<uint32_t>& stages,auto* block,auto* sky){
        batches.push_back(int(keys.size()));
        for(auto p:keys){
            int x=p.x;
            stages.push_back(x==9?kNone:x);
            block->push_back(x==3||x==4?std::make_shared<int>(x):nullptr);
            sky->push_back(x==4?std::make_shared<int>(x):nullptr);
        }
    }
    bool confirm_unsaved(auto,Pos){return false;}
    int stage(int i){return i;}
    void release_stage(int i){assert(i>=0&&i<64&&++released[i]==1);}
};
struct Light_System{
    static void initialize_disk_worker_light(Chunk& c,const World_Generator&,Chunk_IO&,auto,auto b,auto s){
        if(b)assert(*b==c.x);
        if(s)assert(*s==c.x);
        if(c.x==6)throw std::bad_alloc{};
    }
};
struct Chunk_Manager{
    std::mutex m_job_mutex;
    std::condition_variable m_job_available;
    bool m_stop_workers=false;
    Chunk_Residency::DiskQueue<Chunk_Job> m_pending_disk_reads;
    auto world_generator_snapshot(){return std::make_shared<World_Generator>();}
    const Texture_Atlas* m_texture_atlas=nullptr;
    World_File m_world_file;
    std::string m_generation_folder;
    uint64_t m_generation_id=1;
    std::shared_ptr<Pool> m_chunk_pool=std::make_shared<Pool>();
    std::shared_ptr<Chunk_IO> m_chunk_io=std::make_shared<Chunk_IO>();
    bool requeue_generation(Chunk_Job){assert(false);return false;}
    struct Result{Pos p;uint64_t id;Chunk_Ptr chunk;Chunk_Residency::Request_Timing timing{};DummyLease lease{};bool visual_priority=false;};
    std::vector<int> results;
    void publish_chunk_result(Result r){
        results.push_back(r.chunk?r.p.x:-r.p.x);
        if(results.size()==10)m_stop_workers=true;
    }
    void disk_reader_loop();
};
'''+reader+r'''
int main(){
    Chunk_Manager m;
    auto& q=m.m_pending_disk_reads;
    q.update({0,0,0,12,4,6},{300,0,0},1,[](auto){assert(false);});
    for(int x=10;x>=1;--x)q.push_back({{x,0,0},1,x==1?0:10});
    m.disk_reader_loop();
    assert((m.results==std::vector<int>{1,4,3,2,5,-6,-7,-8,-9,10}));
    assert((m.m_chunk_io->batches==std::vector<int>{8,2}));
    for(int i=1;i<=10;++i)assert(m.m_chunk_io->released[i]==(i!=9));
    std::cout<<"disk reader batches, light identity, failure cleanup and missing record OK\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/'reader.cpp'
    src.write_text(code)
    exe=src.with_suffix('')
    subprocess.run([os.getenv('CXX','g++'),'-std=c++20','-O2','-pthread','-I',root/'src',src,'-o',exe],check=True)
    subprocess.run([exe],timeout=10,check=True)
