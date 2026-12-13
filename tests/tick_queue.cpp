#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <random>
#include <thread>
#include <vector>
#include <map>
#include <deque>
#include <functional>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <cmath>
#include <limits>
#include <stdexcept>
#include "core/game/Tick.h"

int good=0, total=0;
void check(bool ok, const char* name) { ++total; good += ok; std::cout << (ok?"PASS ":"FAIL ") << name << '\n'; }
struct Event { int value; };
using Clock=std::chrono::steady_clock;
int main() {
    Tick_Event_Bus bus;
    std::vector<int> seen;
    bus.subscribe<Event>([&](const Event& e){seen.push_back(e.value); if(e.value==1) bus.emit(Event{5});});
    bus.emit(Event{1}); bus.emit_after(2,Event{4}); bus.emit_after(1,Event{2}); bus.emit_after(1,Event{3});
    bus.begin_tick(1); bus.emit(Event{6}); bus.flush();
    check(seen==std::vector<int>({1,2,3,6,5}),"FIFO, equal deadlines, reentrant emit");
    bus.begin_tick(2);bus.flush();check(seen.back()==4 && bus.pending()==0,"future delivery");
    bus.clear(); seen.clear();
    bus.emit_after(2,Event{8}); bus.emit_after(1,Event{7});bus.emit(Event{9});
    bus.begin_tick(12);bus.emit(Event{10});bus.flush();
    check(seen==std::vector<int>({9,7,8,10}),"jumped tick preserves ready order");
    bus.clear(); seen.clear();
    constexpr int n=100000;
    for(int i=0;i<n;i++)bus.emit_after(1,Event{100+i});
    auto t=Clock::now();bus.begin_tick(13);auto elapsed=std::chrono::duration<double,std::micro>(Clock::now()-t).count();
    std::cout<<"METRIC burst_begin_us "<<elapsed<<" physical_ready "<<bus.ready_storage_count()<<'\n';
    check(bus.ready_storage_count()<=1,"burst creates at most one ready marker");
    check(bus.pending()==n,"pending includes all due events");
    bus.flush();check(seen.size()<=4096 && bus.pending()+seen.size()==n,"count budget and no loss");
    bus.emit(Event{99});bus.emit_after(1,Event{98});
    bus.begin_tick(14);bus.emit(Event{97});bus.flush();
    for(uint64_t i=15;i<10000 && bus.pending();i++){bus.begin_tick(i);bus.flush();}
    std::vector<int> expected;for(int i=0;i<n;i++)expected.push_back(100+i);expected.insert(expected.end(),{99,98,97});
    check(seen==expected && bus.pending()==0,"backlog ordering across ticks and no loss");
    Tick_Event_Bus slow; int calls=0;
    slow.subscribe<Event>([&](const Event&){++calls;std::this_thread::sleep_for(std::chrono::milliseconds(3));});
    for(int i=0;i<4;i++)slow.emit(Event{i});slow.begin_tick(1);slow.flush();slow.flush();
    check(calls==1 && slow.pending()==3,"shared soft time budget across phase flushes");
    for(int i=2;i<=5;i++){slow.begin_tick(i);slow.flush();}
    check(calls==4 && slow.pending()==0,"time deferred work eventually delivered");
    Tick_Event_Bus reset;int reset_calls=0;reset.subscribe<Event>([&](const Event&){++reset_calls;reset.clear();});
    reset.emit_after(1,Event{1});reset.emit_after(1,Event{2});reset.emit(Event{3});reset.begin_tick(1);reset.flush();
    check(reset.pending()==0 && reset_calls==1,"clear in callback");
    reset.emit_after(1,Event{4});reset.begin_tick(2);reset.flush();check(reset_calls==2,"reuse after clear");
    Tick_Scheduler scheduler;std::vector<int> phases;
    scheduler.events().subscribe<Event>([&](const Event& e){phases.push_back(e.value);});
    scheduler.add("post",Tick_Phase::Post,0,[&](float){phases.push_back(4);});
    scheduler.add("input",Tick_Phase::Input,0,[&](float dt){if(dt==Tick::SECONDS) phases.push_back(1);scheduler.events().emit(Event{2});});
    scheduler.add("simulate",Tick_Phase::Simulate,0,[&](float){phases.push_back(3);});
    check(scheduler.run_frame(Tick::STEP)==1 && phases==std::vector<int>({1,2,3,4}),"real scheduler phase order and fixed dt");
    {
        Tick_Event_Bus batch;
        std::vector<int> order;
        batch.subscribe<Event>([&](const Event& e){
            order.push_back(e.value);
            if(e.value==2)batch.emit(Event{8});
        });
        batch.emit(Event{1});
        batch.emit_batch(std::vector<int>{2,3,4},[](int n){return Event{n};});
        batch.emit_after(1,Event{5});
        batch.begin_tick(1);
        batch.emit(Event{6});
        check(batch.pending()==6 && batch.ready_storage_count()==4,"mapped batch uses one FIFO entry");
        batch.flush();
        check(order==std::vector<int>({1,2,3,4,5,6,8}) && !batch.has_ready(),
              "batch preserves FIFO, due markers and nested emit");
    }
    {
        Tick_Event_Bus batch;
        int called=0;
        batch.subscribe<Event>([&](const Event&){++called;batch.clear();});
        batch.emit_batch(std::vector<Event>{{1},{2},{3}});
        batch.begin_tick(1);
        batch.flush();
        check(called==1 && batch.pending()==0,"clear from a batch handler retires the unconsumed suffix safely");
    }
    {
        Tick_Scheduler pressure;
        constexpr int produced=4224,total_source_ticks=32;
        int generated=0,delivered=0,wrong_order=0,wrong_stamp=0,reentered_on_debt=0;
        std::size_t tail_peak=0,physical_peak=0;
        pressure.events().subscribe<Event>([&](const Event& e){
            wrong_order+=e.value!=delivered;
            wrong_stamp+=pressure.current_tick()!=std::uint64_t(e.value/produced+1);
            ++delivered;
        });
        pressure.add("batch source",Tick_Phase::Simulate,0,[&](float){
            reentered_on_debt+=pressure.events().has_ready();
            if(generated==total_source_ticks)return;
            std::vector<Event> hits;
            hits.reserve(produced);
            for(int i=0;i<produced;++i)hits.push_back({generated*produced+i});
            pressure.events().emit_batch(std::move(hits));
            physical_peak=std::max(physical_peak,pressure.events().ready_storage_count());
            ++generated;
        });
        for(int f=0;f<2048 && generated<total_source_ticks;++f){
            pressure.run_frame(Tick::STEP);
            tail_peak=std::max(tail_peak,pressure.events().pending());
        }
        const auto tick=pressure.total_ticks();
        for(int f=0;f<2048 && pressure.has_ready_events();++f)pressure.service_ready_events();
        check(generated==total_source_ticks && delivered==total_source_ticks*produced && !wrong_order,
              "sustained admission pressure never loses or repeats an accepted event");
        check(!wrong_stamp && !reentered_on_debt && pressure.total_ticks()==tick,
              "continuation retains tick identity, yields producers and does not advance ticks");
        check(tail_peak<=produced && physical_peak==1 && pressure.events().stats().continuation_slices>0,
              "backlog bounded to one producing tick, batch keeps physical queue compact");
    }
    {
        Tick_Scheduler pending;
        int future=0,delivered=0;
        pending.events().subscribe<Event>([&](const Event& e){
            if(e.value==99)++future;
            else ++delivered;
        });
        pending.events().emit_after(2,Event{99});
        pending.events().emit(Event{1});
        check(pending.service_ready_events() && pending.total_ticks()==0 && delivered==1 &&
              future==0 && pending.events().pending()==1,"world boundary drains only ready events, not future deadlines");
        check(pending.run_frame(2*Tick::STEP)==2 && future==1,"real ticks still promote future deadlines");
    }
    {
        Tick_Scheduler failure;
        failure.events().subscribe<Event>([](const Event&){throw std::runtime_error("delivery fault");});
        failure.events().emit_batch(std::vector<Event>{{1},{2}});
        bool caught=false;
        try {failure.service_ready_events();}catch(const std::runtime_error&){caught=true;}
        check(caught && !failure.in_tick() && !failure.has_ready_events() && failure.total_ticks()==0,
              "continuation callback failure propagates and leaves no half-running scheduler");
    }
    // Repeated burst measurements; creation/destruction excluded.
    std::vector<double> samples;
    for(int rep=0;rep<15;rep++){Tick_Event_Bus x;for(int i=0;i<n;i++)x.emit_after(1,Event{i});auto start=Clock::now();x.begin_tick(1);samples.push_back(std::chrono::duration<double,std::micro>(Clock::now()-start).count());}
    std::sort(samples.begin(),samples.end());std::cout<<"METRIC begin_p50_us "<<samples[samples.size()/2]<<" begin_p95_us "<<samples.back()<<'\n';
    std::cout<<"RESULT "<<good<<'/'<<total<<'\n';return good!=total;
}
