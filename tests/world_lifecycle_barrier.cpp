#include "core/game/Simulation_Worker.h"
#include "core/game/Dimension_Transition.h"
#include "core/game/Tick.h"
#include "rendering/vulkan/core/VulkanGraphicsWorldExecutor.h"
#include <atomic>
#include <iostream>
using namespace std::chrono_literals;
static int pass=0,total=0;
static void ck(bool good,const char* label){++total;pass+=good;std::cout<<(good?"PASS ":"FAIL ")<<label<<'\n';}
template<class P> bool until(P p){auto end=std::chrono::steady_clock::now()+3s;while(!p()&&std::chrono::steady_clock::now()<end)std::this_thread::sleep_for(1ms);return p();}
int main(){
    using State=Simulation_Worker::State;
    Simulation_Worker w(1ms);Gameplay_Step_Request req{};req.active=true;
    OptiCraft::Vulkan::VulkanGraphicsWorldExecutor gfx;gfx.bindOwner();
    int pumps=0;auto pump=[&]{++pumps;gfx.pump();};
    ck(w.park_and_drain(pump)&&w.stop_and_drain(pump)&&pumps==0,"sequential game barrier is idle, no GPU pump");
    std::atomic<bool> entered=false, finished=false, on_owner=false;
    const auto owner=std::this_thread::get_id();
    Dimension_Transition transition;Tick_Scheduler tick;
    int world=1, observed=0, phase=0;
    tick.add("portal",Tick_Phase::Input,0,[&](float){transition.request("nether",true);tick.request_frame_stop();});
    tick.add("post",Tick_Phase::Post,0,[&](float){++phase;});
    w.start([&](auto){
        observed=world;tick.run_frame(.15);entered=true;
        gfx.invokeSync([&]{on_owner=std::this_thread::get_id()==owner;});
        finished=true;return false;
    });
    ck(w.resume(req)&&until([&]{return entered.load();}),"simulation entered transition step");
    ck(transition.pending(),"frontend observes published dimension request before parking");
    ck(w.park_and_drain(pump)&&w.state()==State::Parked&&finished&&on_owner&&pumps>0,"park pumps synchronous Vulkan rendezvous before returning");
    ck(observed==1&&phase==1&&!tick.in_tick(),"all tick phases completed before world mutation");
    auto request=transition.take();ck(request&&request->name=="nether"&&request->via_portal&&!transition.pending(),"exclusive owner consumes exact request once");
    world=2;const int saved=pumps;
    ck(w.park_and_drain(pump)&&w.park_and_drain(pump)&&pumps==saved,"nested lifecycle barriers do not resume or repump parked worker");
    entered=false;finished=false;
    ck(w.resume(req)&&until([&]{return entered.load();}),"resume starts new world step after exclusive handoff");
    // The resumed callback is waiting for the graphics owner again. Shutdown
    // must pump it before destroying the executor or joining the worker.
    ck(w.stop_and_drain(pump)&&w.state()==State::Stopped&&observed==2,"stop services pending graphics work and joins before destruction");
    transition.clear();
    ck(!transition.pending(),"teardown clears pending request");
    std::atomic<bool> self_rejected=false;
    w.start([&](auto){try{w.park_and_drain([]{});}catch(const std::logic_error&){self_rejected=true;}return false;});
    ck(w.resume(req)&&until([&]{return w.quiescent();})&&self_rejected,"worker cannot deadlock by parking itself");
    ck(w.stop_and_drain(pump),"worker can be stopped after self-wait rejection");
    w.start([&](auto)->bool{throw std::runtime_error("partial tick");});
    ck(w.resume(req)&&until([&]{return w.has_failed();}),"failed callback publishes fast failure flag");
    ck(!w.park_and_drain(pump)&&w.failure(),"failed callback denies checkpoint barrier");
    ck(!w.stop_and_drain(pump)&&w.state()==State::Stopped&&w.failure(),"shutdown joins but preserves failed checkpoint status");
    ck(!w.park_and_drain(pump),"nested save cannot erase failure after join");
    w.start([](auto){return false;});
    ck(!w.has_failed()&&!w.failure()&&w.stop_and_drain(pump),"explicit fresh start resets failure only after old worker joined");
    // Repeated exclusive handoffs, a reader only touches the atomic hint.
    std::atomic<bool> quit=false;std::thread reader([&]{while(!quit.load())(void)transition.pending();});
    bool all=true;for(int i=0;i<20000;++i){all&=transition.request("end",false);auto r=transition.take();all&=r&&r->name=="end"&&!transition.pending();}
    quit=true;reader.join();ck(all,"20000 request publications with concurrent notification reader");
    std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;
}
