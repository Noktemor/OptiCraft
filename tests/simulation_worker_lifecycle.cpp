#include "core/game/Simulation_Worker.h"
#include "core/game/Simulation_Tps_Window.h"
#include "core/game/Tick.h"
#include "rendering/vulkan/core/VulkanGraphicsWorldExecutor.h"
#include <atomic>
#include <cmath>
#include <iostream>
using namespace std::chrono_literals;
int passed=0, total=0;
void check(bool yes,const char* name){ ++total; passed+=yes; std::cout<<(yes?"PASS ":"FAIL ")<<name<<'\n'; }
template<class P> bool until(P pred){auto deadline=std::chrono::steady_clock::now()+3s;while(!pred()&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(1ms);return pred();}
int main(){
    using State=Simulation_Worker::State;
    Simulation_Worker worker(5ms);
    Tick_Scheduler scheduler;
    std::atomic<unsigned> ticks{0}, calls{0};
    std::atomic<bool> wrong_thread{false}, yield{false}, fail{false};
    std::atomic<int> width{0}; std::atomic<double> first_elapsed{-1};
    const auto owner=std::this_thread::get_id();
    scheduler.add("count",Tick_Phase::Simulate,0,[&](float){++ticks;});
    worker.start([&](Gameplay_Step_Request req){
        if(std::this_thread::get_id()==owner)wrong_thread=true;
        if(first_elapsed.load()<0)first_elapsed=req.elapsed;
        width=req.view.width; ++calls;
        if(fail)throw std::runtime_error("test fault");
        if(req.active)scheduler.run_frame(req.elapsed);else scheduler.pause();
        return !yield.load();
    });
    check(worker.state()==State::Parked && worker.quiescent(),"starts parked");
    bool rejected=false;try{worker.start([](auto){return true;});}catch(const std::logic_error&){rejected=true;}
    check(rejected,"double start rejected");
    Gameplay_Step_Request req{};req.active=true;req.view.width=100;req.elapsed=999.;
    check(worker.resume(req),"resume accepted");
    check(until([&]{return calls.load()>0;}) && first_elapsed.load()<.05,"old elapsed ignored at start");
    // Same scheduler, old frame-driven route: no invocation while frontend stalls.
    Tick_Scheduler baseline; unsigned before=0;
    baseline.add("count",Tick_Phase::Simulate,0,[&](float){++before;}); baseline.run_frame(0.);
    auto mark=ticks.load();auto start=std::chrono::steady_clock::now();
    std::this_thread::sleep_for(1250ms);
    auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    auto during=ticks.load()-mark;
    std::cout<<"STALL seconds="<<elapsed<<" baseline_ticks="<<before<<" worker_ticks="<<during<<" worker_tps="<<during/elapsed<<'\n';
    check(before==0 && during>=22 && during<=29,"worker ticks during frontend stall");
    check(!wrong_thread,"callback exclusively on worker");
    req.view.width=777;check(worker.submit(req)&&until([&]{return width==777;}),"latest view delivered");
    req.active=false;worker.submit(req);std::this_thread::sleep_for(50ms);mark=ticks;std::this_thread::sleep_for(150ms);
    check(ticks==mark,"inactive step pauses scheduler");
    worker.request_park();check(worker.wait_quiescent_for(1s)&&worker.state()==State::Parked,"park waits for boundary");
    auto count=calls.load();std::this_thread::sleep_for(60ms);check(calls==count&&!worker.submit(req),"no callback or submit while parked");
    first_elapsed=-1;req.active=true;req.view.width=888;check(worker.resume(req)&&until([&]{return width==888;} )&&first_elapsed.load()<.05,"resume excludes parked time");
    yield=true;check(until([&]{return worker.quiescent();}),"callback can yield ownership");yield=false;
    fail=true;worker.resume(req);check(until([&]{return worker.state()==State::Failed;})&&bool(worker.failure()),"exception recorded and worker stops");
    check(worker.join_if_finished()&&worker.state()==State::Stopped,"failed worker joined");
    // Real graphics rendezvous: don't block on stop while callback waits on owner.
    OptiCraft::Vulkan::VulkanGraphicsWorldExecutor graphics;graphics.bindOwner();
    std::atomic<bool> entered=false, executed=false, finished=false;
    worker.start([&](auto){entered=true;graphics.invokeSync([&]{executed=true;});finished=true;return true;});
    worker.resume(req);check(until([&]{return entered.load();}),"restarted with new callback");
    worker.request_stop();check(!worker.join_if_finished()&&!worker.wait_quiescent_for(5ms),"stop nonblocking during graphics rendezvous");
    auto deadline=std::chrono::steady_clock::now()+3s;
    while(!worker.quiescent()&&std::chrono::steady_clock::now()<deadline){graphics.pump();std::this_thread::sleep_for(1ms);}
    if(!worker.quiescent()) graphics.stop(); // release waiter even on failure
    check(worker.wait_quiescent_for(1s)&&worker.join_if_finished()&&executed&&finished,"pump then join completes rendezvous");
    worker.request_stop();check(worker.join_if_finished(),"repeated stop and join safe");
    Simulation_Tps_Window meter;using Clock=Simulation_Tps_Window::Clock;auto t=Clock::time_point{};
    meter.reset(100,t);check(!meter.sample(110,t+500ms)&&meter.value()==0,"sample waits full second");
    check(meter.sample(125,t+1250ms)&&std::abs(meter.value()-20.f)<.001,"TPS uses real elapsed seconds");
    check(meter.sample(125,t+2250ms)&&meter.value()==0,"paused TPS reaches zero");
    meter.reset(125,t+10s);check(meter.sample(145,t+11s)&&meter.value()==20,"reset excludes lifecycle gap");
    check(!meter.sample(3,t+12s)&&meter.value()==0,"counter rollback safely rebaselined");
    meter.invalidate();check(!meter.sample(9,t+30s)&&meter.value()==0 && meter.sample(29,t+31s)&&meter.value()==20,"first sample excludes world loading gap");
    std::cout<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
