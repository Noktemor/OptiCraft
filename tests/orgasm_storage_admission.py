"""Compile the actual nonblocking owner probes with held writer locks."""
from pathlib import Path
import os,subprocess,tempfile
root=Path(__file__).resolve().parents[1]
def extract(path,key):
    s=(root/path).read_text();a=s.index(key);return s[a:s.index('\n}',a)+2]
code=r'''
#include <mutex>
#include <shared_mutex>
#include <atomic>
#include <unordered_map>
#include <memory>
#include <map>
#include <thread>
#include <cassert>
#include <iostream>
#include <chrono>
struct Region_File{
    enum class Admission{Unknown,Absent,Saved,Recovery};
    using Key=int;
    struct Entry{bool recovery_snapshot=false;};
    std::atomic<bool> m_index_ready=true;
    mutable std::shared_mutex m_index_mutex;
    std::unordered_map<int,Entry> m_index;
    Admission try_admission(const Key&)const;
};
struct Chunk_IO{
    using Pending_Key=std::pair<const Region_File*,int>;
    std::mutex m_mutex;
    std::map<Pending_Key,int> m_pending;
    bool m_stop=false;
    Region_File::Admission try_admission(const std::shared_ptr<Region_File>&,const int&);
};
'''
code+=extract('src/world/storage/Region_File.cpp','Region_File::Admission Region_File::try_admission')+'\n'
code+=extract('src/world/storage/Chunk_IO.cpp','Region_File::Admission Chunk_IO::try_admission')+'\n'
code+=r'''
int main(){
    using A=Region_File::Admission;using namespace std::chrono_literals;
    auto r=std::make_shared<Region_File>();Chunk_IO io;
    assert(io.try_admission(r,0)==A::Absent);
    r->m_index[1]={false};r->m_index[2]={true};
    assert(io.try_admission(r,1)==A::Saved&&io.try_admission(r,2)==A::Recovery);
    io.m_pending[{r.get(),2}]=42;assert(io.try_admission(r,2)==A::Saved);io.m_pending.clear();
    // Separate writer thread owns the index; owner calls must return without waiting.
    std::atomic<bool> locked=false,done=false;
    std::thread writer([&]{std::unique_lock lock(r->m_index_mutex);locked=true;while(!done)std::this_thread::sleep_for(1ms);});
    while(!locked)std::this_thread::yield();
    assert(io.try_admission(r,0)==A::Unknown&&io.try_admission(r,2)==A::Unknown);
    done=true;writer.join();
    locked=false;done=false;
    std::thread pending([&]{std::unique_lock lock(io.m_mutex);locked=true;while(!done)std::this_thread::sleep_for(1ms);});
    while(!locked)std::this_thread::yield();
    assert(io.try_admission(r,0)==A::Unknown&&io.try_admission(r,2)==A::Unknown);
    done=true;pending.join();
    r->m_index_ready=false;assert(io.try_admission(r,0)==A::Unknown);
    std::cout<<"actual owner probe: writer/index contention unknown, absence/recovery/pending provenance PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp=Path(d)/'a.cpp';exe=Path(d)/'a';cpp.write_text(code)
    subprocess.run([os.getenv('CXX','g++'),'-std=c++20','-O2','-pthread',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True,timeout=10)
