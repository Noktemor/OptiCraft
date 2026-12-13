#include "world/generation/Legacy_Gpu_Service.h"
#include "core/game/Simulation_Backend_Policy.h"
#include <deque>
#include <vector>
#include <iostream>
#include <future>
#include <stdexcept>
using namespace std::chrono_literals;
int main(){
    int passed=0,total=0;
    auto check=[&](bool b,const char* n){++total;passed+=b;std::cout<<(b?"PASS ":"FAIL ")<<n<<'\n';};
    using Clock=std::chrono::steady_clock;
    const auto t=Clock::time_point{100s};
    Legacy_Gpu_Service direct(false),split(true);
    check(direct.accepting(t),"sequential admission unchanged");
    check(!split.accepting(t),"no admission before first graphics service");
    check(split.service(t),"graphics owner services");
    check(split.accepting(t+499ms),"fresh service accepts");
    check(split.accepting(t+500ms),"inclusive deadline");
    check(!split.accepting(t+501ms),"stalled service rejects admission");
    bool foreign_service=true,foreign_owner=true;
    std::thread sim([&]{foreign_owner=split.is_owner();foreign_service=split.service(t+100s);split.reset();});sim.join();
    check(!foreign_owner&&!foreign_service,"simulation cannot submit or poll GPU");
    check(!split.accepting(t+501ms)&&split.accepting(t),"foreign service/reset cannot change heartbeat");
    check(split.service(t+1s)&&split.accepting(t+1s),"graphics resumes admission");
    split.reset();check(!split.accepting(t+1s),"world reset invalidates heartbeat");
    std::promise<Legacy_Gpu_Service::Loan> handoff;
    auto loan_future=handoff.get_future();
    bool driver_service=false,other_world=false,minted_on_driver=false;
    std::thread driver([&]{
        const auto loan=loan_future.get();
        driver_service=split.service(loan,t+2s);
        other_world=direct.service(loan,t+2s);
        minted_on_driver=bool(split.lend_to(std::this_thread::get_id()));
    });
    auto loan=split.lend_to(driver.get_id());
    check(loan.has_value(),"graphics owner can issue a Vulkan driver loan");
    if(!loan)std::terminate();
    check(!split.service(*loan,t+2s),"loan cannot be used by its issuer");
    handoff.set_value(*loan);
    driver.join();
    check(driver_service&&split.accepting(t+2s),"Vulkan lane refreshes the real service heartbeat");
    check(!other_world&&!minted_on_driver,"loan cannot cross worlds or be minted off owner");
    check(!direct.lend_to(std::this_thread::get_id()),"sequential policy never lends the graphics service");
    for(unsigned i=0;i<4;++i){auto p=Simulation_Backend_Policy::from_environment(i&1?"1":"0",i&2?"1":"0");check(p.graphics_owned_legacy_worldgen()==(i!=0)&&p.allow_legacy_gpu_worldgen()==(i==0),"owner policy across GL/VK selection");}
    struct Batch {bool cpu_fallback=false;std::deque<int> jobs;};
    std::deque<Batch> q{{false,{1,2,3}},{false,{4,5}}};
    int credits=2;std::vector<int> jobs;
    auto release=[&]{--credits;};
    auto failing=[&](Batch&& b){jobs.push_back(b.jobs.front());b.jobs.pop_front();throw std::bad_alloc();};
    check(return_legacy_gpu_pending(q,failing,release),"partial publication wakes CPU workers");
    check(q.size()==2&&credits==2,"allocation failure retains admission credit");
    check(q.front().cpu_fallback&&q.front().jobs==std::deque<int>{2,3},"partial batch cannot return to GPU");
    auto publish=[&](Batch&& b){while(!b.jobs.empty()){jobs.push_back(b.jobs.front());b.jobs.pop_front();}};
    check(return_legacy_gpu_pending(q,publish,release),"retry returns pending batches");
    check(q.empty()&&credits==0,"each pending credit released exactly once");
    check(jobs==std::vector<int>{1,2,3,4,5},"all jobs returned in order without duplication");
    check(!return_legacy_gpu_pending(q,publish,release)&&credits==0,"empty retry no effect");
    // Concurrent readers cannot extend graphics heartbeat. No driver calls on this stand.
    split.service(t);std::atomic<int> wrong{0};std::vector<std::thread> readers;
    for(int k=0;k<4;++k)readers.emplace_back([&]{for(int i=0;i<10000;++i){if(split.service(t+10s)||split.accepting(t+501ms))++wrong;}});
    for(auto& r:readers)r.join();check(wrong==0,"40000 foreign service attempts rejected");
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
