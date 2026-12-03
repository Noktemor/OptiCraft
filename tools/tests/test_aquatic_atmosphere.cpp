#include "mobs/Aquatic_Mob.h"
#include "core/game/Day_Night_Cycle.h"
#include <cassert>
#include <iostream>
int main(){
    using namespace Aquatic;
    for(int i=0;i<=4;++i) assert(sting_damage(i)==2+i);
    assert(sting_damage(-1)==2&&sting_damage(99)==6&&sting_cooldown_ticks==20);
    assert(overlap({0,0,0},.39f,.85f,{.5f,.1f,0},.3f,1.8f));
    assert(!overlap({0,0,0},.39f,.85f,{.7f,.1f,0},.3f,1.8f));
    assert(!overlap({0,0,0},.39f,.85f,{0,.86f,0},.3f,1.8f));
    const auto lake=[](int x,int y,int z){return x>=-2&&x<=2&&z>=-2&&z<=2&&y>=-3&&y<=0;};
    for(const auto& s:stats){
        if(s.habitat!=Habitat::Water||s.height>1.f)continue;
        assert(fits({0,-1.5f,0},s,lake));
        assert(!fits({0,1,0},s,lake));
        assert(!fits({2.9f,-1.5f,0},s,lake));
        assert(!fits({-2.9f,-1.5f,0},s,lake));
        assert(!fits({0,-4,0},s,lake));
    }
    const auto hole=[](int x,int y,int z){return !(x==-1&&y==-2&&z==0);};
    assert(!fits({0,-1.5f,0},get(Kind::Dolphin),hole));
    Day_Night_Cycle cycle;
    cycle.set_normalized_time(0);auto dawn=cycle.get_sky_color();
    cycle.set_normalized_time(.5f);auto dusk=cycle.get_sky_color();
    cycle.set_normalized_time(.25f);auto noon=cycle.get_sky_color();
    cycle.set_normalized_time(.75f);auto night=cycle.get_sky_color();
    // Cinematic atmosphere uses a cool base zenith; warm horizon is in the shader.
    assert(dawn.b>dawn.r && dusk.b>dusk.r);
    assert(dusk.g<dawn.g && dusk.b<dawn.b);
    assert(noon.b>noon.r&&night.b<.2f);
    for(int i=0;i<10000;++i){cycle.set_normalized_time(i/10000.f);auto a=cycle.get_sky_color();for(int j=0;j<3;++j)assert(std::isfinite(a[j])&&a[j]>=0&&a[j]<=1);}
    std::cout<<"Aquatic habitat/overlap/sting and 10000 sky colors: PASS\n";
}
