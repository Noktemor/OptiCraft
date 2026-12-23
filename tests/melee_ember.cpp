#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/effects/Ember_Arrow.h"
#include "entities/effects/Melee_Ember.h"
#include "entities/effects/Status_Effects.h"
#include <cassert>
#include <iostream>
#include <limits>

int main(){
    using namespace Melee_Ember;
    static_assert(pulses(0)==0&&pulses(1)==2&&pulses(2)==4&&pulses(3)==0);
    static_assert(pulses(2)==Ember_Arrow::pulses);
    unsigned checks=0;
    for(unsigned flags=0;flags<64;++flags)
        for(float projectile:{0.f,2.f,-1.f,std::numeric_limits<float>::quiet_NaN()})
            for(float hp:{-1.f,0.f,3.f,5.f,6.f,std::numeric_limits<float>::quiet_NaN()}){
                const bool expected=flags==7u&&projectile==0.f&&hp==3.f;
                assert(accepted(flags&1,flags&2,flags&4,projectile,flags&8,
                                5.f,hp,(flags&16)||(flags&32))==expected);
                ++checks;
            }
    constexpr auto empty="1 0 0 0 0";
    for(int melee_rank:{1,2})for(unsigned arrow_steps:{0u,1u,2u,3u,4u}){
        Status_Effects target,reloaded;
        assert(target.ignite_ember());
        for(unsigned i=0;i<arrow_steps;++i)assert(target.take_ember_pulse());
        const unsigned remaining=4u-arrow_steps;
        assert(target.ignite_ember(pulses(melee_rank)));
        const auto expected=remaining>pulses(melee_rank)?remaining:pulses(melee_rank);
        assert(target.ember_pulses_remaining()==expected);
        assert(!target.ignite_ember(0)&&!target.ignite_ember(5)&&target.ember_pulses_remaining()==expected);
        assert(reloaded.deserialize(target.serialize())&&reloaded.ember_pulses_remaining()==expected);
        for(unsigned i=0;i<expected;++i)assert(reloaded.take_ember_pulse());
        assert(!reloaded.take_ember_pulse()&&reloaded.serialize()==empty);
        assert(reloaded.ignite_ember(pulses(melee_rank)));
        assert(reloaded.ignite_ember()&&reloaded.ember_pulses_remaining()==4);
        reloaded.clear();reloaded.apply(Status_Effect::Fire_Resistance,2.f,0);
        assert(!reloaded.ignite_ember(pulses(melee_rank))&&!reloaded.ember_burning());
    }
    Status_Effects ready;
    assert(ready.empty()&&!ready.ignite_ember(9)&&ready.serialize()==empty);
    std::cout<<"PASS "<<checks<<" post-hit admissions, both bounded ranks, non-stacking arrow overlap, unchanged save suffix, exact expiry and immunity\n";
}
