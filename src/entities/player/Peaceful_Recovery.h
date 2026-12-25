#pragma once
#include <algorithm>
#include <cmath>
namespace Peaceful_Recovery {
struct Delta{int food=0,health=0;};
struct State {
    float food_clock=0.f,health_clock=0.f;
    void reset()noexcept{food_clock=health_clock=0.f;}
    static int tick_clock(float& clock,float dt,float interval,int missing)noexcept{
        if(missing<=0){clock=0.f;return 0;}
        const float total=std::min(clock+dt,interval*(float(missing)+1.f));
        const int count=std::min(missing,int((total+.00001f)/interval));
        clock=count==missing?0.f:std::max(0.f,total-float(count)*interval);
        return count;
    }
    Delta step(float dt,int food_missing,int health_missing)noexcept{
        if(!std::isfinite(dt)||dt<=0.f)return {};
        return {tick_clock(food_clock,dt,.5f,food_missing),tick_clock(health_clock,dt,1.f,health_missing)};
    }
};
}
