#pragma once
#include "world/chunks/Gpu_World_Streaming_Policy.h"
#include <limits>
#include <mutex>

namespace OptiCraft {
// One coherent, by-value window for foreign readers. No manager state or
// callback is accessed under this lock. The world owner alone publishes.
class Gpu_World_Window_View {
    using Window=Gpu_World_Streaming::Window;
public:
    void publish(Window next) noexcept {
        std::lock_guard lock(mutex_);
        window_=next;
    }
    // Settings invalidate the owner's cached position to force a rescan.
    // That sentinel is not a camera teleport: keep the last real center.
    void publish_settings(Window next) noexcept {
        std::lock_guard lock(mutex_);
        constexpr int invalid=std::numeric_limits<int>::min();
        if(next.x==invalid || next.z==invalid){
            next.x=window_.x; next.y=window_.y; next.z=window_.z;
        }
        window_=next;
    }
    Window read() const noexcept {
        std::lock_guard lock(mutex_);
        return window_;
    }
private:
    mutable std::mutex mutex_;
    Window window_{std::numeric_limits<int>::min(),0,std::numeric_limits<int>::min(),0,0,6};
};
}
