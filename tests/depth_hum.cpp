#include "world/structures/Depth_Hum.h"
#include <cassert>
#include <iostream>

using namespace Depth_Hum;
int main() {
    static_assert(work_seconds(1.f,false,false)==1.f);
    static_assert(work_seconds(1.f,true,false)==.5f);
    static_assert(work_seconds(1.f,false,true)==.5f);
    static_assert(work_seconds(1.f,true,true)==.25f);
    static_assert(work_seconds(.25f,true,true)+work_seconds(.25f,true,false)+
                  work_seconds(.25f,false,false)==.4375f);
    static_assert(in_reach({0,60,0},{10,64.5f,0})&&!in_reach({0,60,0},{10.01f,64.f,0}));
    static_assert(!in_reach({0,60,0},{8,64.6f,0})&&!in_reach({0,60,0},{8,55.4f,0}));
    static_assert(in_reach({0,60,0},{0,55.5f,10}));
    static_assert(may_pulse(true,true,false,0));
    static_assert(!may_pulse(false,true,false,0)&&!may_pulse(true,false,false,0));
    static_assert(!may_pulse(true,true,true,0)&&!may_pulse(true,true,false,1));
    static_assert(interval_ticks*.05f-seconds>=5.f);
    assert(saved_cooldown(26.f)==interval_ticks);
    assert(saved_cooldown(13.f)==380u&&saved_cooldown(.05f)==121u);
    assert(saved_cooldown(0.f)==recovery_ticks);
    std::cout<<"PASS post, game mode, active status and cooldown gates; physical range; half mining without retroactive work\n";
}
