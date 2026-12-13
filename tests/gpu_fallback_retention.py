"""Compile the real fallback/publication member bodies with minimal payload types.
This is an isolated ownership test, not a Vulkan device test."""
import pathlib, subprocess, tempfile, os, sys
root=pathlib.Path(__file__).resolve().parents[1]
s=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
a=s.index('bool Chunk_Manager::finish_gpu_cpu_fallback()');b=s.index('bool Chunk_Manager::queue_gpu_validation(',a)
body=s[a:b]
pre=r'''
#include "utils/concurrency/Priority_Bucket_Queue.h"
#include <variant>
#include <cstdlib>
#include <iostream>
#include <mutex>
static thread_local bool fail_alloc=false;
void* operator new(std::size_t n){if(fail_alloc)throw std::bad_alloc();if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
struct Chunk_Build_Job{struct {int priority=0;} job;std::unique_ptr<int> chunk;std::shared_ptr<int> prepared;};
using Generation_Job=std::variant<int,Chunk_Build_Job>;
struct Gpu_Batch{unsigned generation_id=1;bool cpu_fallback=false;std::vector<Chunk_Build_Job> builds;};
struct Chunk_Manager{std::optional<Gpu_Batch> m_gpu_active;std::mutex m_job_mutex;bool m_stop_workers=false;unsigned m_generation_id=1;std::atomic<size_t> m_gpu_inflight{1},m_pending_job_count{0};Priority_Bucket_Queue<Generation_Job,1,8,2> m_pending_jobs;int wakes=0;void wake_workers(){++wakes;}bool finish_gpu_cpu_fallback();void publish_gpu_batch_locked(Gpu_Batch&&);};
'''
post=r'''
int main(){int pass=0,total=0;auto check=[&](bool x,const char* name){++total;pass+=x;if(!x)std::cout<<"FAIL "<<name<<'\n';};
for(int stale=0;stale<2;++stale){Chunk_Manager m;m.m_gpu_active.emplace();auto& b=*m.m_gpu_active;
if(stale)b.generation_id=2;for(int i=0;i<1000;++i)b.builds.push_back({{0},std::make_unique<int>(i),std::make_shared<int>(1)});
fail_alloc=true;bool complete=m.finish_gpu_cpu_fallback();fail_alloc=false;
if(stale){check(complete&&!m.m_gpu_active&&m.m_gpu_inflight==0&&m.m_pending_job_count==0,"stale epoch drops batch and credit");continue;}
check(!complete&&m.m_gpu_active&&m.m_gpu_active->cpu_fallback&&m.m_gpu_inflight==1,"retained active batch and credit");
size_t accepted=m.m_pending_job_count;check(accepted>0&&accepted<1000,"partial publication");
size_t owned=0;for(auto& j:m.m_gpu_active->builds)owned+=bool(j.chunk);check(accepted+owned==1000,"exact ownership partition");
fail_alloc=true;complete=m.finish_gpu_cpu_fallback();fail_alloc=false;check(!complete&&m.m_pending_job_count==accepted&&m.m_gpu_inflight==1,"persistent failure does not duplicate or release");
check(m.finish_gpu_cpu_fallback()&&!m.m_gpu_active&&m.m_gpu_inflight==0,"retry retires once");
std::vector<int> seen(1000);Generation_Job item;while(m.m_pending_jobs.try_pop(item)){--m.m_pending_job_count;auto& j=std::get<Chunk_Build_Job>(item);++seen[*j.chunk];}
bool exact=m.m_pending_job_count==0;for(auto n:seen)exact&=n==1;check(exact,"all 1000 CPU jobs exactly once");check(m.finish_gpu_cpu_fallback()&&m.m_gpu_inflight==0,"empty retry idempotent");}
std::cout<<pass<<'/'<<total<<" checks\n";return pass!=total;}
'''
with tempfile.TemporaryDirectory() as d:
    p=pathlib.Path(d);(p/'test.cpp').write_text(pre+body+post)
    cmd=[os.environ.get('CXX','g++'),'-std=c++20','-O1','-pthread','-I'+str(root/'src'),str(p/'test.cpp'),'-o',str(p/'test')]
    if '--sanitize' in sys.argv: cmd+=['-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']
    subprocess.run(cmd,check=True);subprocess.run([str(p/'test')],check=True)
