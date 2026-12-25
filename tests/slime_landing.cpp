#include "physics/Slime_Landing.h"
#include "mobs/Slime_Habitat.h"
#include <cassert>
#include <optional>
int main(){
    using namespace Slime_Landing;
    using namespace Slime_Habitat;
    static_assert(column(-33)==-2&&column(-32)==-1&&column(-1)==-1&&column(0)==0&&column(31)==0&&column(32)==1);
    unsigned selected=0;
    for(int x=-80;x<80;++x)for(int z=-80;z<80;++z){
        const bool yes=slime_column(31337,x*32,z*32);
        selected+=yes;
        assert(yes==slime_column(31337,x*32+31,z*32+31));
        assert(cave_site(31337,x*32,39,z*32,0)==yes);
        assert(!cave_site(31337,x*32,40,z*32,0)&&!cave_site(31337,x*32,0,z*32,15));
        assert(tier(31337,x*32,z*32,9)<3);
    }
    assert(selected>2350&&selected<2780);
    static_assert(!swamp_opportunity(false,64,0,31,0,7));
    static_assert(!swamp_opportunity(true,50,0,31,0,7)&&!swamp_opportunity(true,70,0,31,0,7));
    static_assert(!swamp_opportunity(true,64,0,1,0,7)&&!swamp_opportunity(true,64,8,32,0,7));
    static_assert(swamp_opportunity(true,64,7,31,0,7)&&!swamp_opportunity(true,64,7,31,0,6));
    unsigned thin=0,bright=0;
    for(unsigned r=0;r<65536;++r){
        thin+=swamp_opportunity(true,64,0,2,r,7);
        bright+=swamp_opportunity(true,64,0,31,r,7);
    }
    assert(thin==32768u/31u&&bright==30u*32768u/31u);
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
    const auto hay=[](int,int y,int)->std::optional<Support>{return y==419?Support::Hay:Support::Empty;};
    auto h=contact(31.9f,3.3f,420.3f,419.8f,.3f,hay,fits);
    assert(h&&h->support==Support::Hay&&damage_scale(h->support)==.2f);
    assert(!surface(31.9f,3.3f,420.3f,419.8f,.3f,hay,fits));
    const auto mixedHay=[](int x,int y,int)->std::optional<Support>{return y!=419?Support::Empty:x==31?Support::Hay:Support::Solid;};
    assert(!contact(31.9f,3.3f,420.3f,419.8f,.3f,mixedHay,fits));
}
