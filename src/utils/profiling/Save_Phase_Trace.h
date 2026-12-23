#pragma once
#include "utils/profiling/Mesh_Trace.h"
namespace Save_Phase_Trace {
// Each save phase emits elapsed microseconds since the previous boundary.
// The global timestamp associates nested synchronous phases; IDs distinguish
// separate sequences even when called by different owners. Disabled path does
// not read the clock, allocate, or perform I/O.
class Timer {
    using Clock=std::chrono::steady_clock;
    inline static std::atomic<uint64_t> next{0};
    const char* label_;
    const bool enabled_;
    const int64_t mode_;
    uint64_t id_=0;
    Clock::time_point previous_{};
public:
    explicit Timer(const char* label,int64_t mode=-1)noexcept
        :label_(label),enabled_(Mesh_Trace::on()),mode_(mode) {
        if(enabled_){
            id_=next.fetch_add(1,std::memory_order_relaxed)+1;
            previous_=Clock::now();
            Mesh_Trace::event(label_,id_,0,0,mode_,0,0);
        }
    }
    void mark(int64_t phase,int64_t detail=0,int64_t extra=0)noexcept {
        if(!enabled_)return;
        const auto now=Clock::now();
        const auto us=std::chrono::duration_cast<std::chrono::microseconds>(now-previous_).count();
        previous_=now;
        Mesh_Trace::event(label_,id_,phase,us,mode_,detail,extra);
    }
};
}
