#include "core/game/Tick.h"
#include <iostream>
#include <thread>
#include <vector>
#include <chrono>
using namespace std::chrono_literals;
static int good=0,total=0;
static void check(bool ok,const char* name){++total;good+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
struct Event{};
template<class S> void exercise(S& s){
    constexpr bool supported=requires(S& v){v.enable_timing(true);v.take_timings();};
    if constexpr(supported)s.enable_timing(true);
    std::vector<int> order;
    s.events().template subscribe<Event>([&](const Event&){std::this_thread::sleep_for(1ms);order.push_back(2);});
    s.add("physics",Tick_Phase::Physics,0,[&](float dt){if(dt==Tick::SECONDS)order.push_back(1);s.events().emit(Event{});});
    s.add("heavy",Tick_Phase::Simulate,0,[&](float){std::this_thread::sleep_for(4ms);order.push_back(3);});
    check(s.run_frame(0.1)==2 && order==std::vector<int>({1,2,3,1,2,3}),"fixed dt and event phase order unchanged");
    if constexpr(supported){
        auto v=s.take_timings();bool physics=false,heavy=false,event=false,whole=false,sorted=true;double last=1e9;
        for(auto& t:v){sorted &= t.max_ms<=last;last=t.max_ms;
            if(t.name=="physics")physics=t.calls==2;
            if(t.name=="heavy")heavy=t.calls==2&&t.max_ms>=3.5&&t.total_ms>=7.5;
            if(t.name=="event_dispatch")event=t.calls>=2&&t.total_ms>=1.5;
            if(t.name=="whole_tick")whole=t.calls==2&&t.max_ms>=4.5;
        }
        check(physics&&heavy,"named system call counts and heavy system measured");check(event&&whole,"event and whole-tick latency measured");check(sorted&&s.take_timings().empty(),"window sorted and reset");
        s.enable_timing(false);s.run_frame(0.05);check(s.take_timings().empty(),"disabled profiling emits no samples");
    }else{check(false,"named system call counts and heavy system measured");check(false,"event and whole-tick latency measured");check(false,"window sorted and reset");check(false,"disabled profiling emits no samples");}
}
int main(){Tick_Scheduler s;exercise(s);std::cout<<"RESULT "<<good<<'/'<<total<<'\n';return good!=total;}
