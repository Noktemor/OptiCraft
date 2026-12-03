#include "core/game/Tick.h"
#include "mobs/Boss_Choreography.h"
#include <cassert>
#include <iostream>
#include <limits>
#include <vector>
#include <chrono>
#include <thread>

int main() {
    for (int rate : {60, 1000, 2000, 5000, 10000, 18400}) {
        Tick_Scheduler scheduler;
        int steps=0;
        scheduler.add("simulation", Tick_Phase::Simulate, 0, [&](float dt){assert(dt==Tick::SECONDS); ++steps;});
        for (int i=0; i<rate; ++i) scheduler.run_frame(1.0/rate);
        assert(steps==20);
        std::cout << rate << " iterations/s -> " << steps << " TPS\n";
        for(int i=0;i<20000;++i) scheduler.run_frame(0);
        assert(steps==20);
    }
    Tick_Clock clock;
    assert(clock.advance(-1)==0);
    assert(clock.advance(std::numeric_limits<double>::quiet_NaN())==0);
    assert(clock.advance(1)==4);
    assert(clock.dropped_ticks()==0 && clock.backlog_ticks()==16);
    for(int i=0;i<4;++i)assert(clock.advance(0)==4);
    assert(clock.backlog_ticks()==0);
    assert(clock.advance(2)==4 && clock.dropped_ticks()==20 && clock.backlog_ticks()==16);
    assert(clock.alpha()>=0 && clock.alpha()<=1);
    clock.reset();
    assert(clock.backlog_ticks()==0);
    clock.reset();
    assert(clock.advance(.05,2)==2);
    assert(clock.advance(.05,0)==0);
    assert(Tick::cooldown_ticks(.05)==1 && Tick::cooldown_ticks(.8)==16 && Tick::cooldown_ticks(.051)==2);
    for(int i=1;i<=static_cast<int>(Boss_Choreography::Sun_Move::Delayed_Palm);++i) {
        const auto spec=Boss_Choreography::sun_spec(static_cast<Boss_Choreography::Sun_Move>(i));
        unsigned last=0;
        const unsigned end=Tick::cooldown_ticks(spec.tell+spec.active+spec.recovery);
        for(float strike:spec.strikes) if(strike>=0) {
            const unsigned hit=Tick::cooldown_ticks(spec.tell+strike);
            assert(hit>last && hit<end); last=hit;
        }
    }
    assert(Tick::cooldown_ticks(2.7f)==54);
    Tick_Scheduler scheduler;
    std::vector<int> order;
    scheduler.events().subscribe<int>([&](int x){order.push_back(x);});
    scheduler.add("post",Tick_Phase::Post,0,[&](float){order.push_back(4);});
    scheduler.add("input",Tick_Phase::Input,0,[&](float){order.push_back(1); scheduler.events().emit(2);});
    scheduler.add("physics",Tick_Phase::Physics,0,[&](float){order.push_back(3);});
    scheduler.events().emit_after(2,9);
    scheduler.run_frame(.05);
    assert((order==std::vector<int>{1,2,3,4}));
    scheduler.run_frame(.05);
    assert((order==std::vector<int>{1,2,3,4,9,1,2,3,4}));
    scheduler.events().emit_after(1,99); scheduler.reset(); scheduler.run_frame(.05);
    assert(order.back()==4 && scheduler.events().pending()==0);
    Tick_Event_Bus events; int delivered=0;
    events.subscribe<int>([&](int){++delivered;});
    for(int i=0;i<5000;++i) events.emit(i);
    events.begin_tick(1);events.flush();assert(delivered==4096 && events.pending()==904);
    events.begin_tick(2);events.flush();assert(delivered==5000 && events.pending()==0);
    // Actual scheduler: one overloaded tick must not discard other due ticks.
    Tick_Scheduler stalled; int actual=0;
    stalled.add("stall",Tick_Phase::Physics,0,[&](float dt){assert(dt==Tick::SECONDS);if(++actual==1)std::this_thread::sleep_for(std::chrono::milliseconds(55));});
    assert(stalled.run_frame(.15)==1);
    assert(stalled.backlog_ticks()==2 && stalled.dropped_ticks()==0);
    stalled.run_frame(0);
    assert(actual==3 && stalled.backlog_ticks()==0);
    // Reproduce varying frame pacing with a fixed player-like gravity integration.
    for(auto frames: {std::vector<double>(60,1./60),std::vector<double>{.35,.05,.05,.1,.15,.1,.2}}){
        Tick_Scheduler sim;float y=100,v=7.5f;int n=0;
        sim.add("fall",Tick_Phase::Physics,0,[&](float dt){++n;for(int j=0;j<3;++j){v-=20.f*dt/3;y+=v*dt/3;}});
        for(double dt:frames)sim.run_frame(dt);
        while(sim.backlog_ticks())sim.run_frame(0);
        assert(n==20 && std::abs(v+12.5f)<.001f && sim.dropped_ticks()==0);
    }
    Tick_Scheduler reset_during;
    int before_reset=0;
    reset_during.add("reset",Tick_Phase::Physics,0,[&](float){++before_reset;reset_during.reset();});
    assert(reset_during.run_frame(.2)==1 && before_reset==1 && reset_during.backlog_ticks()==0);
    std::cout<<"PASS: bounded catch-up, 55ms stall, gravity under uneven frames, reset during tick\n";
    struct Body {float y=100, v=0;};
    std::vector<Body> bodies(100000), reference=bodies;
    auto integrate=[](Body& b){b.v-=9.81f*Tick::SECONDS; b.y=std::max(0.f,b.y+b.v*Tick::SECONDS);};
    auto t=std::chrono::steady_clock::now();
    for(int k=0;k<20;++k) Tick::parallel_for(bodies.size(),128,[&](size_t i){integrate(bodies[i]);});
    auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
    for(int k=0;k<20;++k) for(auto& b:reference) integrate(b);
    for(size_t i=0;i<bodies.size();++i) assert(bodies[i].y==reference[i].y && bodies[i].v==reference[i].v);
    std::cout<<"100000 synthetic bodies, 20 parallel steps: "<<ms<<" ms total, identical to sequential\n";
    std::cout<<"PASS: clock, phase order, delayed events, bounded queue, reset, parallel integration\n";
}
