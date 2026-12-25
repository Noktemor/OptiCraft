#include "entities/hostile/Hostile_Fall.h"
#include <cassert>
#include <iostream>
using namespace Hostile_Fall;
int main(){
    State s;s.observe(17);s.observe(15);assert(s.land(7,Support::Solid)==14);
    s.observe(17);assert(s.land(7,Support::Slime)==0);
    s.observe(17);assert(s.land(7,Support::Soft)==2);
    s.observe(17);assert(s.land(7,Support::Solid,4)==7);
    s.observe(10);assert(s.land(7,Support::Solid)==0);
    s.observe(30);s.clear();assert(s.land(7,Support::Solid)==0);
    auto fit=[](float y){return y>0.f;};
    auto hit=contact(5.5f,8.5f,8.75f,6.5f,.3f,[](int,int y,int)->std::optional<Support>{return y==7?Support::Solid:Support::Empty;},fit);
    assert(hit&&hit->surface==8&&hit->support==Support::Solid);
    assert(!contact(5.5f,8.5f,8.75f,6.5f,.3f,[](int,int y,int)->std::optional<Support>{if(y==7)return {};return Support::Soft;},fit));
    hit=contact(5.99f,8.5f,8.75f,6.5f,.3f,[](int x,int y,int)->std::optional<Support>{return y==7?(x==5?Support::Soft:Support::Solid):Support::Empty;},fit);
    assert(hit&&hit->surface==8&&hit->support==Support::Solid);
    assert(!contact(5.5f,8.5f,8.75f,6.5f,.3f,[](int,int,int)->std::optional<Support>{return Support::Solid;},[](float){return false;}));
    std::cout<<"PASS swept resident contact and 10-block solid/soft/slime/feather damage, safe or unknown excluded.\n";
}
