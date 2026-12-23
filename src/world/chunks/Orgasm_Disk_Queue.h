#pragma once
#include "world/chunks/Chunk_Residency_Plan.h"
#include "world/chunks/Gpu_World_Distances.h"
#include <deque>
#include "utils/profiling/Mesh_Trace.h"

namespace Chunk_Residency {
// Externally serialized by Chunk_Manager::m_job_mutex. Only the owner can
// rescore/cancel jobs. The reader owns a job exclusively after pop_front().
template<class Job>
class DiskQueue {
    using Clock=std::chrono::steady_clock;
    struct Entry : Job { Clock::time_point queued; };
    std::deque<Entry> jobs;
    bool fast=false;
    static bool later(const Job& a,const Job& b) noexcept {
        const auto& p=a.position;
        const auto& q=b.position;
        return std::tie(a.priority,p.x,p.z,p.y)>std::tie(b.priority,q.x,q.z,q.y);
    }
public:
    bool empty()const noexcept{return jobs.empty();}
    std::size_t size()const noexcept{return jobs.size();}
    const Job& front()const{return jobs.front();}
    auto queued_at()const noexcept{return jobs.front().queued;}
    void clear(){jobs.clear();fast=false;}
    void push_back(const Job& job){
        jobs.push_back(Entry{job,Mesh_Trace::on()?Clock::now():Clock::time_point{}});
        std::push_heap(jobs.begin(),jobs.end(),later);
    }
    void pop_front(){
        std::pop_heap(jobs.begin(),jobs.end(),later);
        jobs.pop_back();
    }
    std::size_t batch_limit(std::size_t reserve)const noexcept{
        // Revisit the queue more frequently while crossing chunks rapidly.
        return fast ? std::min<std::size_t>(reserve,8) : reserve;
    }
    template<class Cancel>
    void update(const Gpu_World_Streaming::Window& w,const Forecast& f,
                std::uint64_t generation,Cancel cancel){
        const auto& v=f.velocity;
        fast=v[0]*v[0]+v[1]*v[1]+v[2]*v[2]>=128*128;
        // Pure window check. Never touch storage under the scheduling mutex.
        // A stale epoch must not erase a new request at the same position.
        std::erase_if(jobs,[&](const Job& j){
            if(j.generation_id!=generation)return true;
            const auto& p=j.position;
            if(Gpu_World_Streaming::visible(w,p.x,p.y,p.z))return false;
            cancel(j);
            return true;
        });
        for(auto& j:jobs){
            const auto& p=j.position;
            j.priority=visual_priority(f.priority(p.x-w.x,p.y-w.y,p.z-w.z),j.visual_priority);
        }
        std::make_heap(jobs.begin(),jobs.end(),later);
    }
};

// Use cache presence only to break priority ties after read_batch. Sort
// indices, keeping stages, owners and both light snapshots aligned.
template<std::size_t N,class Priority,class Channels>
std::array<std::size_t,N> disk_publish_order(std::size_t count,Priority priority,Channels channels){
    std::array<std::size_t,N> order{};
    for(std::size_t i=0;i<count;++i)order[i]=i;
    std::sort(order.begin(),order.begin()+count,[&](auto a,auto b){
        if(priority(a)!=priority(b))return priority(a)<priority(b);
        if(channels(a)!=channels(b))return channels(a)>channels(b);
        return a<b;
    });
    return order;
}
}
