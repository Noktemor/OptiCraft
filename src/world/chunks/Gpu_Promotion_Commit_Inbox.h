#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <cstddef>
#include <memory>
#include <mutex>
#include <vector>
#include <utility>
#include <type_traits>

namespace OptiCraft {
// Fixed-capacity, single-world-owner ingress. The graphics owner freezes the
// source's block/meta authority until the terminal acknowledgement. No GPU
// handles, world pointers or callbacks cross this boundary.
class Gpu_Promotion_Commit_Inbox {
public:
    static constexpr std::size_t capacity=2;
    struct Payload {
        uint64_t ticket=0,claim=0;
        int x=0,y=0,z=0;
        uint16_t dimension=0;
        std::vector<uint32_t> blocks,meta;
    };
    // Accepted means CPU owns the voxels, but its arrival journal is still
    // incomplete. The source must stay frozen until public residency.
    enum class Status { Pending, Applying, Accepted, Committed, Rejected, Canceled };
    enum class Apply_Result { Rejected, Accepted, Committed };
private:
    struct Entry {
        explicit Entry(Payload p):payload(std::move(p)){}
        const Payload payload;
        std::atomic<Status> status{Status::Pending};
        std::atomic<uint64_t> cpuInstance{0};
    };
public:
    class Handle {
        std::shared_ptr<Entry> entry_;
        explicit Handle(std::shared_ptr<Entry> e):entry_(std::move(e)){}
        friend class Gpu_Promotion_Commit_Inbox;
    public:
        Handle()=default;
        explicit operator bool() const noexcept {return bool(entry_);}
        Status status() const noexcept {return entry_?entry_->status.load(std::memory_order_acquire):Status::Rejected;}
        uint64_t cpu_instance() const noexcept {return entry_?entry_->cpuInstance.load(std::memory_order_acquire):0;}
        bool cancel() const noexcept {
            if(!entry_)return false;
            auto expected=Status::Pending;
            return entry_->status.compare_exchange_strong(expected,Status::Canceled,std::memory_order_acq_rel);
        }
    };
    Handle submit(Payload payload) noexcept {
        if(!payload.ticket||!payload.claim||payload.blocks.empty()||payload.meta.empty())return {};
        try {
            std::lock_guard lock(mutex_);
            for(const auto& e:slots_)if(e&&e->payload.ticket==payload.ticket)return {};
            for(auto& e:slots_)if(!e){e=std::make_shared<Entry>(std::move(payload));return Handle(e);}
        }catch(...){}
        return {};
    }
    // Owner only. At most one reconstruction per drain, no lock across apply.
    template<class Apply> std::size_t drain(Apply&& apply,bool closing=false){
        std::array<std::shared_ptr<Entry>,capacity> batch;
        {std::lock_guard lock(mutex_);batch=slots_;}
        std::size_t count=0;const auto start=cursor_;
        for(std::size_t n=0;n<capacity;++n){
            const auto i=(start+n)%capacity;const auto& e=batch[i];if(!e)continue;
            auto expected=Status::Pending;
            if(closing)e->status.compare_exchange_strong(expected,Status::Canceled,std::memory_order_acq_rel);
            else if(!count && e->status.compare_exchange_strong(expected,Status::Applying,std::memory_order_acq_rel)){
                ++count;cursor_=(i+1)%capacity;
                // Apply must report the actual publication result even on failure.
                const auto result=apply(e->payload);
                if constexpr (std::is_same_v<decltype(result),const Apply_Result>) {
                    e->status.store(result==Apply_Result::Accepted?Status::Accepted:
                        result==Apply_Result::Committed?Status::Committed:Status::Rejected,
                        std::memory_order_release);
                } else {
                    static_assert(std::is_same_v<decltype(result),const bool>);
                    e->status.store(result?Status::Committed:Status::Rejected,std::memory_order_release);
                }
            }
            const auto s=e->status.load(std::memory_order_acquire);
            if(s!=Status::Pending&&s!=Status::Applying&&s!=Status::Accepted){std::lock_guard lock(mutex_);if(slots_[i]==e)slots_[i].reset();}
        }
        return count;
    }
    // Owner only, before the Applying -> Accepted/Committed publication.
    bool set_applying_instance(uint64_t ticket,uint64_t instance) noexcept {
        if(!ticket || !instance)return false;
        std::lock_guard lock(mutex_);
        for(const auto& e:slots_)if(e && e->payload.ticket==ticket && e->status.load(std::memory_order_acquire)==Status::Applying){
            e->cpuInstance.store(instance,std::memory_order_release);return true;
        }
        return false;
    }
    // Owner only; invalidate exact queued reservation, never a replacement.
    void invalidate(uint64_t ticket){
        std::lock_guard lock(mutex_);
        for(const auto& e:slots_)if(e&&e->payload.ticket==ticket){
            auto expected=Status::Pending;
            e->status.compare_exchange_strong(expected,Status::Canceled,std::memory_order_acq_rel);
        }
    }
    // World owner only, after the arrival journal has published visibility.
    // No reconstruction, allocation or callback. Exact ticket protects reuse.
    bool publish_accepted(uint64_t ticket) noexcept {return resolve_accepted(ticket,Status::Committed);}
    // Only after graphics detach and explicit world destruction, never a
    // camera/radius reset. There is no live source to resume in this case.
    bool discard_accepted(uint64_t ticket) noexcept {return resolve_accepted(ticket,Status::Canceled);}
    void reset(){drain([](const Payload&){return false;},true);}
private:
    bool resolve_accepted(uint64_t ticket,Status terminal) noexcept {
        if(!ticket)return false;
        std::lock_guard lock(mutex_);
        for(auto& e:slots_)if(e&&e->payload.ticket==ticket){
            auto expected=Status::Accepted;
            if(!e->status.compare_exchange_strong(expected,terminal,std::memory_order_acq_rel))return false;
            e.reset();return true;
        }
        return false;
    }
    std::mutex mutex_;
    std::array<std::shared_ptr<Entry>,capacity> slots_{};
    std::size_t cursor_=0;
};
}
