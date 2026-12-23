#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace Chunk_Residency {
enum class Pipeline_Path:uint8_t {None,DiskSelected,GenerationSelected};
struct Request_Timing {
    std::chrono::steady_clock::time_point accepted{};
    Pipeline_Path path=Pipeline_Path::None;
};
// Bounded owner-thread measurements. No hash table, no per-voxel timers,
// no unbounded history. The stamp travels with the actual work/result.
class Deadline_Latency {
    static constexpr size_t window=64, minimum=8;
    struct Samples {
        std::array<float,window> values{};
        size_t next=0,count=0,since=0;
        float p95=0.f,p99=0.f;
        void push(float seconds) noexcept {
            if(!std::isfinite(seconds)||seconds<0.f)return;
            values[next]=seconds;next=(next+1)%window;count=std::min(count+1,window);
            if(++since<minimum)return;
            since=0;
            auto copy=values;
            std::sort(copy.begin(),copy.begin()+count);
            p95=copy[(count*95+99)/100-1];
            p99=copy[(count*99+99)/100-1];
        }
    };
    std::array<Samples,2> samples_{};
    static constexpr size_t slot(Pipeline_Path p)noexcept{return p==Pipeline_Path::DiskSelected?0:1;}
public:
    void clear()noexcept{samples_={};}
    void observe(Pipeline_Path path,float seconds)noexcept{
        if(path!=Pipeline_Path::None)samples_[slot(path)].push(seconds);
    }
    void complete(Request_Timing stamp,std::chrono::steady_clock::time_point now)noexcept{
        if(stamp.path==Pipeline_Path::None||stamp.accepted==std::chrono::steady_clock::time_point{}||now<stamp.accepted)return;
        observe(stamp.path,std::chrono::duration<float>(now-stamp.accepted).count());
    }
    float p95(Pipeline_Path p)const noexcept{return p==Pipeline_Path::None?0.f:samples_[slot(p)].p95;}
    float p99(Pipeline_Path p)const noexcept{return p==Pipeline_Path::None?0.f:samples_[slot(p)].p99;}
    // Initial pipeline estimate from spec; include 50 ms scheduling reserve
    // only when observed p95 requires more. Hard cap limits speculation.
    float horizon()const noexcept{return std::clamp(std::max(p95(Pipeline_Path::DiskSelected),p95(Pipeline_Path::GenerationSelected))+.05f,.35f,2.f);}
};
}
