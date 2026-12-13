#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>

namespace OptiCraft {
// Single world-owner drain. Exact claim serials are process-wide, never reused.
// Foreign producers only submit values. A reservation is canceled by the owner
// if the graphics-side request is abandoned before taking the granted ticket.
class Gpu_Promotion_Request_Inbox {
public:
    struct Request { int x=0,y=0,z=0; uint16_t dimension=0; uint64_t claim=0; };
    enum class Status { Pending, Granted, Taken, Abandoned, Rejected };
    static constexpr std::size_t capacity=2, budget=1;
private:
    struct Entry {
        explicit Entry(Request r):request(r){}
        const Request request;
        std::atomic<Status> status{Status::Pending};
        std::atomic<uint64_t> ticket{0};
    };
public:
    class Handle {
        std::shared_ptr<Entry> entry_;
        explicit Handle(std::shared_ptr<Entry> e):entry_(std::move(e)){}
        friend class Gpu_Promotion_Request_Inbox;
    public:
        Handle()=default;
        Handle(const Handle&)=delete;
        Handle& operator=(const Handle&)=delete;
        Handle(Handle&&) noexcept=default;
        Handle& operator=(Handle&& other) noexcept {
            if(this!=&other){abandon();entry_=std::move(other.entry_);}return *this;
        }
        ~Handle(){abandon();}
        explicit operator bool() const noexcept {return bool(entry_);}
        Status status() const noexcept {return entry_?entry_->status.load(std::memory_order_acquire):Status::Rejected;}
        // The caller assumes cancellation responsibility after take().
        uint64_t take() noexcept {
            if(!entry_)return 0;
            auto expected=Status::Granted;
            if(!entry_->status.compare_exchange_strong(expected,Status::Taken,std::memory_order_acq_rel))return 0;
            return entry_->ticket.load(std::memory_order_relaxed);
        }
        void abandon() noexcept {
            if(!entry_)return;
            auto s=status();
            while(s==Status::Pending || s==Status::Granted){
                if(entry_->status.compare_exchange_weak(s,Status::Abandoned,std::memory_order_acq_rel))break;
            }
            entry_.reset();
        }
    };
    Handle submit(Request request) noexcept {
        if(!request.claim)return {};
        try {
            std::lock_guard lock(mutex_);
            std::size_t free=capacity;
            for(std::size_t i=0;i<capacity;++i){
                if(!slots_[i]){if(free==capacity)free=i;continue;}
                if(slots_[i]->request.claim==request.claim)return {};
            }
            if(free==capacity)return {};
            auto e=std::make_shared<Entry>(request);slots_[free]=e;return Handle{std::move(e)};
        }catch(...){return {};}
    }
    // Reserve and cancel execute only on the world owner and outside the lock.
    // reserve must return 0 or a live reservation, and be transactional on throw.
    template<class Reserve,class Cancel>
    std::size_t drain(Reserve&& reserve,Cancel&& cancel,bool closing=false){
        std::array<std::shared_ptr<Entry>,capacity> batch;
        {std::lock_guard lock(mutex_);batch=slots_;}
        std::size_t issued=0;const auto start=cursor_;
        for(std::size_t offset=0;offset<capacity;++offset){
            const auto i=(start+offset)%capacity;const auto& e=batch[i];if(!e)continue;
            auto s=e->status.load(std::memory_order_acquire);
            if(closing){ // only after graphics is quiescent
                while(s==Status::Pending || s==Status::Granted)
                    if(e->status.compare_exchange_weak(s,Status::Abandoned,std::memory_order_acq_rel))break;
            }else if(s==Status::Pending && issued<budget){
                ++issued;cursor_=(i+1)%capacity;
                uint64_t ticket=0;
                try{ticket=reserve(e->request);}catch(...){ticket=0;}
                e->ticket.store(ticket,std::memory_order_relaxed);
                auto expected=Status::Pending;
                e->status.compare_exchange_strong(expected,ticket?Status::Granted:Status::Rejected,std::memory_order_release,std::memory_order_relaxed);
            }
            s=e->status.load(std::memory_order_acquire);
            if(s==Status::Abandoned || s==Status::Rejected){
                if(const auto ticket=e->ticket.load(std::memory_order_relaxed))cancel(ticket);
                remove(i,e);
            }else if(s==Status::Taken)remove(i,e);
        }
        return issued;
    }
    // Owner revokes an unconsumed grant when canceling its CPU reservation.
    void invalidate(uint64_t ticket){
        if(!ticket)return;
        std::lock_guard lock(mutex_);
        for(auto& e:slots_)if(e && e->ticket.load(std::memory_order_relaxed)==ticket){
            auto expected=Status::Granted;
            e->status.compare_exchange_strong(expected,Status::Rejected,std::memory_order_acq_rel);
        }
    }
    // Owner-only; caller also cancels every authoritative reservation.
    // As with other world resets, no concurrent drain is permitted.
    void reset(){
        std::lock_guard lock(mutex_);
        for(auto& e:slots_)if(e){
            auto s=e->status.load(std::memory_order_acquire);
            while(s==Status::Pending || s==Status::Granted)
                if(e->status.compare_exchange_weak(s,Status::Rejected,std::memory_order_acq_rel))break;
            e.reset();
        }
    }
private:
    void remove(std::size_t i,const std::shared_ptr<Entry>& e){
        std::lock_guard lock(mutex_);if(slots_[i]==e)slots_[i].reset();
    }
    std::mutex mutex_;
    std::array<std::shared_ptr<Entry>,capacity> slots_{};
    std::size_t cursor_=0; // owner only
};
} // namespace OptiCraft
