#pragma once
#include <algorithm>
#include <cmath>
namespace Hostile_Rules {
struct Fuse {
    unsigned ticks=0;
    static constexpr unsigned duration=30;
    enum class Step { Idle, Started, Armed, Detonate };
    Step tick(bool close,bool maintain) {
        if(!maintain){ticks=0;return Step::Idle;}
        if(!ticks&&!close)return Step::Idle;
        if(!ticks){ticks=1;return Step::Started;}
        if(ticks<duration)++ticks;
        return ticks>=duration?Step::Detonate:Step::Armed;
    }
};
inline bool territorial(float distance_squared){return distance_squared>=0.f&&distance_squared<=25.f;}
}
