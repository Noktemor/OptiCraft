#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>

namespace OptiCraft {
// Single world-owner drain; multiple foreign submitters. A grant pins CPU
// exclusion before GPU submission. Only the graphics owner can commit or
// abandon its move-only ticket. No callback executes under the ingress mutex.
// The world transition barrier must quiesce graphics before destroying the
// manager or changing generation (a granted ticket is not a GPU fence).
class Gpu_Claim_Publication_Inbox {
public:
    struct Request { int x=0,y=0,z=0; uint16_t dimension=0; uint64_t claim=0,generation=0; };
    enum class Status { Pending, Granted, Submitting, Committed, Abandoned, Rejected };
    static constexpr size_t capacity=8, bind_budget=2;
private:
    struct State {
        explicit State(Request r):request(r){}
        const Request request;
        std::atomic<Status> status{Status::Pending};
        bool bound=false; // world owner only
    };
public:
    class Ticket {
        std::shared_ptr<State> state_;
        explicit Ticket(std::shared_ptr<State> s):state_(std::move(s)){}
        friend class Gpu_Claim_Publication_Inbox;
    public:
        Ticket()=default;
        Ticket(const Ticket&)=delete;
        Ticket& operator=(const Ticket&)=delete;
        Ticket(Ticket&&) noexcept=default;
        Ticket& operator=(Ticket&& other) noexcept {
            if(this!=&other){abandon();state_=std::move(other.state_);}return *this;
        }
        ~Ticket(){abandon();}
        explicit operator bool() const noexcept {return bool(state_);}
        Status status() const noexcept {return state_?state_->status.load(std::memory_order_acquire):Status::Rejected;}
        Request request() const noexcept {return state_?state_->request:Request{};}
        bool begin_submission() noexcept {
            if(!state_)return false;
            auto expected=Status::Granted;
            return state_->status.compare_exchange_strong(expected,Status::Submitting,std::memory_order_acq_rel);
        }
        // Must be called only after successful GPU source admission. Once
        // committed, normal retirement/promotion owns the bound claim.
        bool commit() noexcept {
            if(!state_)return false;
            auto expected=Status::Submitting;
            return state_->status.compare_exchange_strong(expected,Status::Committed,std::memory_order_acq_rel);
        }
        void abandon() noexcept {
            if(!state_)return;
            auto s=status();
            while(s==Status::Pending || s==Status::Granted || s==Status::Submitting){
                if(state_->status.compare_exchange_weak(s,Status::Abandoned,std::memory_order_acq_rel))break;
            }
            state_.reset();
        }
    };
    Ticket submit(Request r) noexcept {
        if(!r.claim || !r.generation)return {};
        try {
            std::lock_guard lock(mutex_);
            size_t free=capacity;
            for(size_t i=0;i<capacity;++i){
                if(!slots_[i]){if(free==capacity)free=i;continue;}
                // Claim IDs are unique; never allow two independent grants.
                if(slots_[i]->request.claim==r.claim)return {};
            }
            if(free==capacity)return {};
            auto s=std::make_shared<State>(r);
            slots_[free]=s;return Ticket{std::move(s)};
        }catch(...){return {};}
    }
    // Bind/rollback receive the exact request. Rollback returns false if a
    // bound claim cannot yet be released; keep the slot for a later retry.
    // Bind must be transactional on exception (no bound claim on throw).
    template<class Bind,class Rollback>
    size_t drain(uint64_t generation,Bind&& bind,Rollback&& rollback,bool closing=false) {
        std::array<std::shared_ptr<State>,capacity> batch;
        {std::lock_guard lock(mutex_);batch=slots_;}
        size_t binds=0;
        const size_t start=next_bind_;
        for(size_t offset=0;offset<capacity;++offset){
            const size_t i=(start+offset)%capacity;
            auto& s=batch[i];if(!s)continue;
            auto status=s->status.load(std::memory_order_acquire);
            if(s->request.generation!=generation){
                // Only after the existing world-transition quiescence barrier.
                if(status==Status::Pending || status==Status::Granted)
                    s->status.compare_exchange_strong(status,Status::Rejected,std::memory_order_acq_rel);
                remove(i,s);continue;
            }
            // Explicit close is permitted only after graphics is quiescent.
            // Never grant new GPU work during teardown. A submitting ticket
            // indicates that the caller has not yet completed that barrier.
            if(closing && (status==Status::Pending || status==Status::Granted)) {
                s->status.compare_exchange_strong(status,Status::Abandoned,std::memory_order_acq_rel);
                status=s->status.load(std::memory_order_acquire);
            }
            if(!closing && status==Status::Pending && binds<bind_budget){
                ++binds;
                next_bind_=(i+1)%capacity; // bounded round-robin, no starvation by slot reuse
                try{s->bound=bind(s->request);}catch(...){s->bound=false;}
                auto expected=Status::Pending;
                s->status.compare_exchange_strong(expected,s->bound?Status::Granted:Status::Rejected,std::memory_order_acq_rel);
            }
            status=s->status.load(std::memory_order_acquire);
            if(status==Status::Abandoned || status==Status::Rejected){
                // Pending cancellation can race a bind; bound is authoritative
                // here, not the ticket status. Never release a committed slot.
                if(!rollback(s->request,s->bound))continue;
                remove(i,s);
            }else if(status==Status::Committed){remove(i,s);}
        }
        return binds;
    }
    size_t pending() const noexcept {
        std::lock_guard lock(mutex_);size_t n=0;for(const auto& s:slots_)n+=bool(s);return n;
    }
private:
    void remove(size_t i,const std::shared_ptr<State>& s){
        std::lock_guard lock(mutex_);if(slots_[i]==s)slots_[i].reset();
    }
    mutable std::mutex mutex_;
    std::array<std::shared_ptr<State>,capacity> slots_{};
    size_t next_bind_=0; // owner only
};
} // namespace OptiCraft
