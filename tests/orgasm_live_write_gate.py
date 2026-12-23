"""Test the production live write admission with forced queue contention."""
from pathlib import Path
import os,subprocess,tempfile
root=Path(__file__).resolve().parents[1]
s=(root/'src/world/storage/Chunk_IO.cpp').read_text()
a=s.index('bool Chunk_IO::enqueue_write_impl(');f=s[a:s.index('\n}',a)+2]
code=r'''
#include <mutex>
#include <condition_variable>
#include <optional>
#include <map>
#include <deque>
#include <array>
#include <memory>
#include <atomic>
#include <thread>
#include <chrono>
#include <cassert>
#include <algorithm>
#include <iostream>
#include <type_traits>
using namespace std::chrono_literals;
namespace Initial_Sky_Cache{using Snapshot=std::shared_ptr<int>;}
namespace Light_Save_Certificate{using Snapshot_Ptr=std::shared_ptr<int>;}
struct Region_File{
    using Key=int;enum class Admission{Unknown,Absent,Saved,Recovery};
    Admission try_admission(Key)const{return Admission::Absent;}
};
std::atomic<bool> pause_copy=false,copy_started=false,copy_resume=false;
struct Chunk_Block_Grid{
    int value=0;
    Chunk_Block_Grid()=default;
    explicit Chunk_Block_Grid(int v):value(v){}
    Chunk_Block_Grid(const Chunk_Block_Grid& rhs):value(rhs.value){
        if(pause_copy){copy_started=true;while(!copy_resume)std::this_thread::sleep_for(1ms);}
    }
    Chunk_Block_Grid(Chunk_Block_Grid&&)=default;
    Chunk_Block_Grid& operator=(Chunk_Block_Grid&&)noexcept=default;
    void set_initial_sky_cache(Initial_Sky_Cache::Snapshot){}
};
struct Chunk_IO {
    enum class Live_Write_State : uint8_t {Pending,Durable,Superseded,Failed};
    struct Live_Write_Receipt{std::atomic<Live_Write_State> state{Live_Write_State::Pending};};
    using Live_Write_Receipt_Ptr=std::shared_ptr<Live_Write_Receipt>;
    using Pending_Key=std::pair<const Region_File*,int>;
    struct Pending_Value{uint32_t stage;bool procedural;};
    struct Write_Item{
        std::shared_ptr<Region_File> region;int key;uint32_t stage;bool procedural;bool live_write;
        Light_Save_Certificate::Snapshot_Ptr live_light;std::shared_ptr<int> certified;bool certification_done;Live_Write_Receipt_Ptr receipt;
    };
    std::mutex m_mutex;std::condition_variable m_queue_cv;
    bool m_stop=false;int m_procedural_pauses=0;
    size_t m_procedural_stages=0;
    bool procedural_capacity_locked()const noexcept{return m_procedural_stages<2;}
    uint64_t m_write_admission_epoch=0;
    std::map<Pending_Key,Pending_Value> m_pending;
    std::deque<Write_Item> m_queue,m_failed;std::array<Chunk_Block_Grid,8> m_stages;
    uint32_t next=0;static constexpr uint32_t kNone=UINT32_MAX;
    uint32_t acquire_stage(){return next<8?next++:kNone;}
    void release_stage(uint32_t){}
    bool enqueue_write_impl(const std::shared_ptr<Region_File>& region,const Region_File::Key& key,
        const Chunk_Block_Grid& blocks,bool procedural,Initial_Sky_Cache::Snapshot initial_sky,
        bool live_write,Light_Save_Certificate::Snapshot_Ptr live_light,bool nonblocking,Live_Write_Receipt_Ptr receipt={});
};
'''
code+=f
code+=r'''
int main(){
    Chunk_IO io;auto r=std::make_shared<Region_File>();Chunk_Block_Grid a(11),b(22);
    std::atomic<bool> held=false,done=false;
    std::thread other([&]{std::unique_lock lock(io.m_mutex);held=true;while(!done)std::this_thread::sleep_for(1ms);});
    while(!held)std::this_thread::yield();
    assert(!io.enqueue_write_impl(r,1,a,false,{},true,{},true)&&io.m_queue.empty());
    done=true;other.join();
    pause_copy=true;
    auto receipt=std::make_shared<Chunk_IO::Live_Write_Receipt>();
    std::thread copier([&]{assert(io.enqueue_write_impl(r,1,a,false,{},true,{},true,receipt));});
    while(!copy_started)std::this_thread::yield();
    // If copy was under the queue lock, this would deadlock until test timeout.
    {std::unique_lock lock(io.m_mutex);}
    copy_resume=true;copier.join();pause_copy=false;
    assert(io.m_queue.size()==1&&io.m_stages[io.m_queue[0].stage].value==11);
    assert(io.enqueue_write_impl(r,1,b,false,{},true,{},true)&&io.m_queue.size()==1);
    assert(io.m_stages[io.m_queue[0].stage].value==22);
    assert(receipt->state==Chunk_IO::Live_Write_State::Superseded);
    assert(!io.enqueue_write_impl(r,1,a,true,{},false,{},false));
    assert(io.enqueue_write_impl(r,2,a,true,{},false,{},false));
    assert(io.enqueue_write_impl(r,3,a,true,{},false,{},false));
    assert(io.m_procedural_stages==2);
    assert(!io.enqueue_write_impl(r,4,a,true,{},false,{},false));
    assert(io.enqueue_write_impl(r,2,b,false,{},true,{},true));
    assert(io.m_procedural_stages==1);
    assert(io.enqueue_write_impl(r,4,a,true,{},false,{},false));
    std::cout<<"live writer contention rejects; snapshot outside lock; last authored coalescing PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
 cpp=Path(d)/'write.cpp';exe=Path(d)/'write';cpp.write_text(code)
 subprocess.run([os.getenv('CXX','g++'),'-std=c++20','-O2','-pthread',str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True,timeout=10)
