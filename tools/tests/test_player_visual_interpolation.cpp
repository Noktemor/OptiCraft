#include "core/game/Tick.h"
#include "entities/player/Camera.h"
#include <cassert>
#include <cmath>
#include <iostream>

static bool close(float a, float b) { return std::abs(a-b)<0.0002f; }
int main() {
    for (const int rate : {60, 117, 144, 240, 1000}) {
        Tick_Scheduler ticks;
        Player_Visual_Pose current{{0, 5, -10}, 1.6f}, previous=current;
        ticks.add("snapshot",Tick_Phase::Input,-100,[&](float){previous=current;});
        ticks.add("physics",Tick_Phase::Physics,0,[&](float){current.feet.x+=0.25f;});
        float last=0;
        for (int frame=1; frame<=rate*2; ++frame) {
            ticks.run_frame(1.0/rate);
            const auto pose=previous.interpolate(current,ticks.alpha());
            const float expected=static_cast<float>(std::max(0.0,5.0*(double(frame)/rate-Tick::STEP)));
            assert(close(pose.feet.x,expected));
            if (frame>rate/10) assert(close(pose.feet.x-last,5.0f/rate));
            last=pose.feet.x;
        }
        assert(ticks.total_ticks()==40 && close(current.feet.x,10));
        // Discontinuous teleport: both snapshots reset, not an animated trip.
        current={{1000,200,-300},1.2f}; previous=current;
        assert(previous.interpolate(current,ticks.alpha()).eye()==current.eye());
        ticks.pause();
        assert(previous.interpolate(current,ticks.alpha()).eye()==current.eye());
        std::cout << rate << " FPS: smooth motion, 40 physics ticks, teleport/pause OK\n";
    }
    Player_Visual_Pose a{{0,0,0},1.6f}, b{{1,2,3},1.2f};
    assert(close(a.interpolate(b,0.5f).eye().y,2.4f));
    assert(a.interpolate(b,-1).eye()==a.eye());
    assert(a.interpolate(b,2).eye()==b.eye());
    // Catch-up uses the last two states, not a several-tick-old pose.
    Tick_Scheduler ticks;
    ticks.add("snapshot",Tick_Phase::Input,-100,[&](float){a=b;});
    ticks.add("physics",Tick_Phase::Physics,0,[&](float){b.feet.x+=1;});
    assert(ticks.run_frame(0.175)==3);
    assert(close(a.interpolate(b,ticks.alpha()).feet.x,3.5f));
    std::cout << "PASS: eye height, catch-up, clamp\n";
}
