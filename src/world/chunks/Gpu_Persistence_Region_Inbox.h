#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>
namespace OptiCraft {
// Only the world owner resolves storage. Release/acquire publishes the immutable
// result; no manager callback or disk I/O under the ingress mutex.
template<class Region, std::size_t Capacity=2> class Gpu_Persistence_Region_Inbox {
public:
    static constexpr std::size_t capacity=Capacity;
    struct Request { int x=0,y=0,z=0; uint16_t dimension=0; uint64_t claim=0; };
    enum class Status { Pending, Ready, Rejected };
private:
    struct Entry {
        explicit Entry(Request r):request(r){}
        const Request request;
        std::shared_ptr<Region> region;
        std::atomic<Status> status{Status::Pending};
    };
public:
    class Handle {
        std::shared_ptr<Entry> entry_;
        explicit Handle(std::shared_ptr<Entry> e):entry_(std::move(e)){}
        friend class Gpu_Persistence_Region_Inbox;
    public:
        Handle()=default;
        explicit operator bool() const noexcept {return bool(entry_);}
        Status status() const noexcept {return entry_?entry_->status.load(std::memory_order_acquire):Status::Rejected;}
        std::shared_ptr<Region> region() const noexcept {return status()==Status::Ready ? entry_->region : nullptr;}
    };
    Handle submit(Request r) noexcept {
        if(!r.claim)return {};
        try {
            std::lock_guard lock(mutex_);
            for(const auto& e:slots_)if(e && e->request.claim==r.claim)return {};
            for(auto& e:slots_)if(!e){e=std::make_shared<Entry>(r);return Handle(e);}
        }catch(...){}
        return {};
    }
    // Single world owner, bounded work. Reset rejects pending requests.
    template<class Resolve> std::size_t drain(Resolve&& resolve,bool closing=false) noexcept {
        std::array<std::shared_ptr<Entry>,Capacity> batch;
        {std::lock_guard lock(mutex_);batch=slots_;}
        std::size_t count=0;
        for(std::size_t i=0;i<Capacity;++i){
            auto& e=batch[i];if(!e)continue;
            if(!closing){try{e->region=resolve(e->request);}catch(...){} ++count;}
            e->status.store(e->region?Status::Ready:Status::Rejected,std::memory_order_release);
            {std::lock_guard lock(mutex_);if(slots_[i]==e)slots_[i].reset();}
        }
        return count;
    }
    void reset() noexcept {drain([](const Request&){return std::shared_ptr<Region>{};},true);}
private:
    std::mutex mutex_;
    std::array<std::shared_ptr<Entry>,Capacity> slots_{};
};
}
