#include "entities/effects/Status_Effects.h"
#include <cassert>
#include <cmath>
int main(){
    using E=Status_Effect;
    Status_Effects active;
    assert(active.melee_modifier()==0.f&&active.attack_damage(8.f)==8.f&&active.damage_factor()==1.f);
    active.apply(E::Strength,30.f,0);
    assert(active.melee_modifier()==3.f&&active.attack_damage(8.f)==11.f&&active.damage_factor()==1.f);
    active.apply(E::Strength,90.f,1);
    active.apply(E::Strength,180.f,0);
    assert(active.amplifier(E::Strength)==1&&active.melee_modifier()==6.f&&active.attack_damage(8.f)==14.f);
    active.apply(E::Weakness,50.f,0);
    assert(active.melee_modifier()==2.f&&active.attack_damage(1.f)==3.f);
    active.apply(E::Weakness,50.f,1);
    assert(active.melee_modifier()==-2.f&&active.attack_damage(1.f)==0.f&&active.attack_damage(8.f)==6.f);
    active.apply(E::Resistance,30.f,0);
    assert(std::abs(active.damage_factor()-.8f)<1.e-6f);
    (void)active.update(11.f);
    const auto snapshot=active.serialize();
    Status_Effects restored;
    assert(restored.deserialize(snapshot)&&restored.serialize()==snapshot);
    assert(restored.melee_modifier()==-2.f&&restored.amplifier(E::Strength)==1);
    for(int i=0;i<95;++i)(void)restored.update(1.f);
    assert(restored.melee_modifier()==0&&restored.attack_damage(8.f)==8.f&&restored.damage_factor()==1.f);
}
