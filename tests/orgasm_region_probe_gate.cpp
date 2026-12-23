#include "world/chunks/Region_Prep_Gate.h"
#include <cassert>
#include <iostream>
using namespace Chunk_Residency;
int main(){
    const Region_Probe_Owner owner{19,3};
    assert(!region_prep_eligible(false,-900,0,true,owner,19,3));
    assert(region_prep_eligible(false,-900,0,true,owner,20,3));
    assert(region_prep_eligible(false,-900,0,true,owner,19,4));
    assert(region_prep_eligible(false,-900,0,false,owner,19,3));
    assert(!region_prep_eligible(true,-900,0,true,owner,20,3));
    assert(region_prep_eligible(true,-900,99,false,owner,20,3));
    assert(!region_prep_eligible(true,1000,9,false,owner,20,3));
    assert(region_prep_eligible(true,1000,8,false,owner,20,3));
    assert(!region_handoff_ready(0,2));
    assert(!region_handoff_ready(1,0));
    assert(!region_handoff_ready(2,2));
    assert(region_handoff_ready(0,0));
    assert(region_parts_for_layer(-8,32,-150,130,44,9)==0);
    assert(region_parts_for_layer(-5,32,-150,130,44,9)==1);
    assert(region_parts_for_layer(-1,32,-150,130,44,9)==1);
    assert(region_parts_for_layer(0,32,-150,130,44,9)==3);
    assert(region_parts_for_layer(5,32,-150,130,44,9)==3);
    assert(region_parts_for_layer(6,32,-150,130,44,9)==2);
    assert(region_parts_for_layer(-8,32,-150,130,44,7)==3);
    const auto stationary=region_forecast_vertical(-3,2,-8,32,32,0,.35);
    assert(stationary.lo==-5&&stationary.hi==-1);
    const auto rising=region_forecast_vertical(-3,2,-8,32,32,300,.35);
    assert(rising.lo==-8&&rising.hi==3);
    const auto falling=region_forecast_vertical(-3,2,-8,32,32,-300,.35);
    assert(falling.lo==rising.lo&&falling.hi==rising.hi);
    const auto edge=region_forecast_vertical(32,2,-8,32,32,1000000,2);
    assert(edge.lo==-8&&edge.hi==32);
    for(unsigned required=0;required<4;++required)for(unsigned missing=0;missing<4;++missing)
        assert(region_waiter_ready(required,missing)==((required&missing)==0));
    std::cout<<"PASS same-region duplicate blocked, different work proceeds, stale epoch ignored, sibling completion gated\n";
}
