#include "mobs/Cold_Family_Rules.h"
#include <cassert>

using namespace Cold_Family;
int main(){
    Observation ready{true,true,3.f,3.f,0.f,5.f,true,true,true};
    Guard g;
    for(unsigned n=0;n<90;++n){
        auto lone=ready; lone.family_link=false;
        assert(!g.step(lone,.05f).warn&&!g.step(lone,.05f).hit);
    }
    assert(g.step(ready,.05f).warn);
    for(unsigned n=0;n<20;++n){
        auto d=g.step(ready,.05f);assert(!d.warn&&!d.hit&&d.mode==Mode::Warning);
    }
    for(unsigned n=0;n<3;++n)assert(!g.step(ready,.05f).hit);
    assert(g.step(ready,.05f).hit);
    unsigned hits=0;
    for(unsigned n=0;n<21;++n)hits+=g.step(ready,.05f).hit;
    assert(hits==0);
    auto gone=ready;gone.calf_player=release+.01f;
    auto d=g.step(gone,.05f);assert(d.settle&&d.mode==Mode::Calm&&!d.hit);
    gone.calf_player=notice+.01f;assert(!g.step(gone,.05f).warn);
    for(unsigned dimension=0;dimension<7;++dimension){
        Guard isolated;
        assert(isolated.step(ready,.05f).warn);
        gone=ready;
        switch(dimension){
        case 0:gone.eligible=false;break;
        case 1:gone.family_link=false;break;
        case 2:gone.adult_sees=false;break;
        case 3:gone.calf_sees=false;break;
        case 4:gone.adult_calf=family_reach+.01f;break;
        case 5:gone.adult_home=home_limit+.01f;break;
        case 6:gone.player_home=home_limit+.01f;break;
        }
        d=isolated.step(gone,.05f);assert(d.settle&&d.mode==Mode::Calm&&!d.warn&&!d.hit);
        for(unsigned n=0;n<40;++n)assert(!isolated.step(gone,.05f).hit);
        assert(isolated.step(ready,.05f).warn);
    }
}
