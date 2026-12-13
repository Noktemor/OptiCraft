#include "core/game/Simulation_Backend_Policy.h"
#include "core/game/Simulation_Worker.h"
#include "core/game/Tick.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
using namespace std::chrono_literals;
int main(){
    int pass=0,total=0;
    auto check=[&](bool ok,const char* name){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
    using P=Simulation_Backend_Policy;
    for(unsigned mask=0;mask<4;++mask){
        const auto p=P::from_environment(mask&1?"1":"0",mask&2?"1":"0");
        check(p.worker(false)==bool(mask&1),"OpenGL selection");
        check(p.worker(true)==bool(mask&2),"Vulkan selection");
        check(p.allow_legacy_gpu_worldgen()==(mask==0),"legacy policy survives fallback");
    }
    for(auto s:{"0","true","yes","01",""," 1","1 "})check(!P::enabled(s),"strict explicit backend override");
    const auto defaults=P::from_environment(nullptr,nullptr);
    check(defaults.worker(false),"default OpenGL worker enabled");
    check(defaults.worker(true),"default Vulkan worker enabled");
    check(!P::from_environment(nullptr,"0").worker(true),"explicit Vulkan opt-out");
    check(defaults.graphics_owned_legacy_worldgen(),"default uses graphics-owned material service");
    check(!P::from_environment("0",nullptr).worker(false),"explicit OpenGL opt-out");
    // Production worker and scheduler; modeled GPU owner, not a Vulkan device.
    const auto policy=P::from_environment("1","1");
    const auto graphics=std::this_thread::get_id();
    std::atomic<int> ticks{0},wrong_owner{0},steps{0};
    Tick_Scheduler tick;Simulation_Worker worker;
    tick.add("physics",Tick_Phase::Physics,0,[&](float){++ticks; if(std::this_thread::get_id()==graphics)++wrong_owner;});
    worker.start([&](Gameplay_Step_Request r){
        if(!policy.worker(r.view.vulkan)||policy.allow_legacy_gpu_worldgen())++wrong_owner;
        ++steps;if(r.active)tick.run_frame(r.elapsed);else tick.pause();return true;
    });
    Gameplay_Step_Request r{};r.active=true;r.view.vulkan=true;
    check(worker.resume(r),"Vulkan policy starts worker");
    std::this_thread::sleep_for(1250ms);
    const int n=ticks.load();std::cout<<"STALL_VK_TICKS "<<n<<'\n';
    check(n>=20&&n<=30&&wrong_owner==0,"tick scheduler advances during stalled graphics");
    check(worker.park_and_drain([]{}),"park before backend change");
    const int before=steps.load();std::this_thread::sleep_for(120ms);
    check(steps==before,"no callbacks during device replacement");
    r.view.vulkan=false;check(worker.resume(r),"OpenGL fallback resumes same worker");
    std::this_thread::sleep_for(250ms);
    check(ticks>n&&wrong_owner==0,"fallback ticks on worker without graphics access");
    check(worker.stop_and_drain([]{}),"stop safely");
    std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;
}
