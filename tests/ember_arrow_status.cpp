#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/effects/Ember_Arrow.h"
#include "entities/effects/Status_Effects.h"
#include <cassert>
#include <iostream>
#include <string>

using E=Status_Effect;
using S=Ember_Arrow::Shot;
static_assert(Ember_Arrow::valid_source(S::Player_Bow,true,false,false,false,false,1));
static_assert(!Ember_Arrow::valid_source(S::Player_Bow,true,true,false,false,false,1));
static_assert(!Ember_Arrow::valid_source(S::Player_Bow,true,false,true,false,false,1));
static_assert(!Ember_Arrow::valid_source(S::Player_Bow,true,false,false,true,false,1));
static_assert(!Ember_Arrow::valid_source(S::Player_Bow,true,false,false,false,true,1));
static_assert(!Ember_Arrow::valid_source(S::Player_Bow,false,false,false,false,false,1));
static_assert(!Ember_Arrow::valid_source(S::Player_Bow,true,false,false,false,false,2));

int main(){
    Status_Effects first,loaded;
    const std::string empty="1 0 0 0 0";
    assert(first.empty()&&first.serialize()==empty&&!first.take_ember_pulse());
    assert(first.ignite_ember()&&first.ignite_ember()&&!first.empty()&&first.ember_burning());
    assert(first.ember_pulses_remaining()==4);
    assert(first.take_ember_pulse()&&first.take_ember_pulse());
    first.update(20.f); // Potions' fractional clock does not spend fire pulses.
    assert(first.ember_pulses_remaining()==2&&first.serialize()==empty+" ember 2");
    assert(loaded.deserialize(first.serialize())&&loaded.serialize()==first.serialize());
    for(const auto* invalid:{" ember 0"," ember 5"," ember -1"," ember +2"," ember 02",
                             " ember 2.0"," ember 2 ember 2"," burn 2"," ember"," ember 3x"}){
        assert(!loaded.deserialize(empty+invalid)&&loaded.ember_pulses_remaining()==2);
    }
    assert(loaded.take_ember_pulse()&&loaded.take_ember_pulse()&&!loaded.take_ember_pulse());
    assert(loaded.empty()&&loaded.serialize()==empty);
    loaded.apply(E::Fire_Resistance,4.f,0);
    assert(!loaded.ignite_ember()&&!loaded.ember_burning());
    loaded.clear();
    assert(loaded.ignite_ember());
    loaded.set_equipment_fire_resistance(true);
    assert(!loaded.ember_burning()&&!loaded.ignite_ember());
    loaded.clear();
    assert(!loaded.ember_pulses_remaining()&&loaded.serialize()==empty);
    assert(loaded.deserialize("1 0 0 0 1 14 2 0")&&loaded.has(E::Weakness)&&
           loaded.serialize()=="1 0 0 0 1 14 2 0");
    std::cout<<"PASS bounded burn state, old status bytes, elapsed-pulse replay, immunity and source gates\n";
}
