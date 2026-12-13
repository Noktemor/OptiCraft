#include "physics/Slime_Landing.h"
#include <cassert>
#include <optional>
int main(){
    using namespace Slime_Landing;
    static_assert(rebound(-.5f)==0.f&&rebound(3.f)==0.f);
    assert(rebound(-20.f)>17.f&&rebound(-20.f)<18.f);
    const auto fits=[](float){return true;};
    const auto safe=[](int,int y,int)->std::optional<Support>{return y==419?Support::Slime:Support::Empty;};
    assert(surface(31.9f,3.3f,420.3f,419.8f,.3f,safe,fits)==420.f+contact_epsilon);
    assert(!surface(31.9f,3.3f,419.8f,420.3f,.3f,safe,fits)); // upward
    assert(!surface(31.9f,3.3f,420.3f,420.1f,.3f,safe,fits)); // not yet on top
    assert(!surface(31.9f,3.3f,420.3f,419.8f,.3f,safe,[](float){return false;})); // obstructed
    const auto cross=[&](int x,int y,int z)->std::optional<Support>{
        if(x>=32)return {};return safe(x,y,z);
    };
    assert(!surface(31.9f,3.3f,420.3f,419.8f,.3f,cross,fits));
    const auto mixed=[&](int x,int y,int z)->std::optional<Support>{
        if(x>=32&&y==419)return Support::Solid;return safe(x,y,z);
    };
    assert(!surface(31.9f,3.3f,420.3f,419.8f,.3f,mixed,fits));
    const auto higher=[&](int x,int y,int z)->std::optional<Support>{
        if(x>=32&&y==420)return Support::Solid;return safe(x,y,z);
    };
    assert(!surface(31.9f,3.3f,421.2f,419.8f,.3f,higher,fits));
    assert(surface(31.9f,3.3f,421.2f,419.8f,.3f,safe,fits));
    const auto amber=[](int,int y,int)->std::optional<Support>{
        return y==419?Support::Amber:Support::Empty;
    };
    const auto both=[](int x,int y,int)->std::optional<Support>{
        if(y!=419)return Support::Empty;
        return x==31?Support::Amber:Support::Slime;
    };
    auto cushion=contact(31.9f,3.3f,420.3f,419.8f,.3f,amber,fits);
    assert(cushion&&cushion->support==Support::Amber&&amber_damage_scale==.2f);
    assert(!surface(31.9f,3.3f,420.3f,419.8f,.3f,amber,fits));
    assert(!contact(31.9f,3.3f,420.3f,419.8f,.3f,both,fits));
}
