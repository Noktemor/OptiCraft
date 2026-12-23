#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <cstddef>
#include <algorithm>
#include <cassert>
#include <utility>

namespace Chunk_Residency {
// Bounded transient CPU work reservation. A lease stays with the real job
// and result, including when the coordinate is retired. Copying transfers a
// reference, not a second reservation. No per-request heap allocation.
class Request_Budget {
public:
    static constexpr uint64_t MiB=1ull<<20;
    static constexpr uint64_t disk_bytes=273ull<<10;
    static constexpr uint64_t generation_bytes=785ull<<10;
    static constexpr uint64_t maximum_bytes=128*MiB;
    static constexpr size_t slots=512;
private:
    struct Slot {
        std::atomic<uint32_t> refs{0};
        uint64_t ticket=0,bytes=0;
    };
    std::array<Slot,slots> slot_{};
    std::atomic<uint64_t> reserved_{0};
    uint64_t limit_=maximum_bytes,next_ticket_=0;
    size_t cursor_=0;
public:
    class Lease {
        Request_Budget* owner_=nullptr;
        size_t index_=0;
        uint64_t ticket_=0;
        friend class Request_Budget;
        Lease(Request_Budget* owner,size_t index,uint64_t ticket)noexcept:owner_(owner),index_(index),ticket_(ticket){}
        void add()noexcept{if(owner_)owner_->slot_[index_].refs.fetch_add(1,std::memory_order_relaxed);}
        void drop()noexcept{
            if(!owner_)return;
            auto& s=owner_->slot_[index_];
            // Read bytes before opening the slot to reuse. The last release
            // may race the owner's next allocation; the subtraction remains
            // for the old reservation, never the next slot contents.
            const auto bytes=s.bytes;
            const auto prev=s.refs.fetch_sub(1,std::memory_order_acq_rel);
            assert(prev>0);
            if(prev==1)owner_->reserved_.fetch_sub(bytes,std::memory_order_relaxed);
            owner_=nullptr;ticket_=0;
        }
    public:
        Lease()=default;
        Lease(const Lease& other)noexcept:owner_(other.owner_),index_(other.index_),ticket_(other.ticket_){add();}
        Lease(Lease&& other)noexcept:owner_(std::exchange(other.owner_,nullptr)),index_(other.index_),ticket_(std::exchange(other.ticket_,0)){}
        Lease& operator=(const Lease& other)noexcept{
            if(this!=&other){Lease copy(other);*this=std::move(copy);}return *this;
        }
        Lease& operator=(Lease&& other)noexcept{
            if(this!=&other){drop();owner_=std::exchange(other.owner_,nullptr);index_=other.index_;ticket_=std::exchange(other.ticket_,0);}
            return *this;
        }
        ~Lease(){drop();}
        uint64_t ticket()const noexcept{return ticket_;}
        explicit operator bool()const noexcept{return owner_!=nullptr;}
    };
    // Single admission owner; last consumers may return from any thread.
    Lease reserve(uint64_t bytes) noexcept {
        const auto used=reserved_.load(std::memory_order_relaxed);
        if(!bytes||used>limit_||bytes>limit_-used)return {};
        for(size_t n=0;n<slots;++n){
            const size_t i=(cursor_+n)%slots;
            auto& s=slot_[i];
            if(s.refs.load(std::memory_order_acquire)!=0)continue;
            if(++next_ticket_==0)++next_ticket_;
            s.ticket=next_ticket_;s.bytes=bytes;
            reserved_.fetch_add(bytes,std::memory_order_relaxed);
            s.refs.store(1,std::memory_order_release);
            cursor_=(i+1)%slots;
            return Lease(this,i,s.ticket);
        }
        return {};
    }
    void observe_available(uint64_t total,uint64_t available)noexcept{
        if(total&&available<=total)limit_=std::min(maximum_bytes,available/16);
    }
    uint64_t reserved()const noexcept{return reserved_.load(std::memory_order_relaxed);}
    uint64_t limit()const noexcept{return limit_;}
    bool can_reserve(uint64_t bytes)const noexcept{
        const auto used=reserved();return used<=limit_&&bytes<=limit_-used;
    }
};
}
