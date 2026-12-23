#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Sword_Sweep.h"
#include <cassert>
#include <iostream>
#include <limits>
#include <numbers>

int main(){
    using namespace Sword_Sweep;
    using V=glm::vec3;
    assert(max_targets==3&&damage(0)==1.f&&damage(1)==2.f&&damage(2)==3.f&&damage(3)==4.f);
    assert(damage(-1)==1.f&&damage(4)==1.f&&damage(std::numeric_limits<int>::max())==1.f);
    assert(steady_speed(0,5)&&steady_speed(5,5)&&!steady_speed(6.5f,5)&&!steady_speed(-1,5));
    assert(!steady_speed(std::numeric_limits<float>::infinity(),5)&&!steady_speed(5,0));
    const V feet{8,64,8},facing{0,0,-1},primary{8,64,6.4f},secondary{8.8f,64,6.6f};
    const auto d=distance_rank(feet,facing,primary,secondary);
    assert(d&&std::abs(*d-.68f)<.001f);
    assert(distance_rank(feet,{0,3,-5},primary,secondary)==d);
    assert(!distance_rank(feet,{0,3,0},primary,secondary));
    assert(!distance_rank(feet,{0,0,1},primary,secondary));
    assert(!distance_rank(feet,facing,primary,{8,64,8}));
    assert(!distance_rank(feet,facing,primary,{8,64,8.05f}));
    assert(!distance_rank(feet,facing,primary,{8.1f,65.18f,6.6f}));
    assert(!distance_rank(feet,facing,{8,65,6.4f},{8.1f,63.85f,6.6f}));
    assert(!distance_rank(feet,facing,{8,64,5},{8,64,4.74f}));
    assert(!distance_rank(feet,facing,{8,64,5.0f},{8,64,6.76f}));
    assert(!distance_rank(feet,facing,{8.9f,64,7.8f},{9,64,7.8f}));
    assert(!distance_rank(feet,facing,primary,{8,64,std::numeric_limits<float>::infinity()}));
    assert(!distance_rank(feet,{0,0,-std::numeric_limits<float>::max()},primary,secondary));
    unsigned checked=0;
    for(int angle=0;angle<360;angle+=5){
        for(float distance:{.25f,.75f,1.25f,3.f,3.3f}){
            const float r=float(angle)*std::numbers::pi_v<float>/180.f;
            const V q=feet+V(std::sin(r)*distance,0,-std::cos(r)*distance);
            const auto got=distance_rank(feet,facing,q,q);
            // Avoid ulp-sensitive boundary points; validate both sides.
            if(angle==60||angle==300)continue;
            assert(got.has_value()==(distance<=3.25f&&(angle<60||angle>300)));
            ++checked;
        }
    }
    std::cout<<"PASS 350 polar cases, vertical and both range gates, steady foot-speed and fixed 1/2/3/4 damage\n";
    assert(checked==350);
}
