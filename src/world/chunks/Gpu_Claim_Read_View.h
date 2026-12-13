#pragma once

#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>

// Authority mirror for foreign GPU preparation/render threads.
// Only the Chunk_Manager owner can grant/revoke claims. Graphics may queue
// a retirement after the exact GPU token has retired; it cannot revoke.
// A short exclusive mutex is
// intentional: it avoids writer starvation under continuous GPU read traffic.
// Readers never touch the live
// m_gpu_chunk_claims map, world generator, or other mutable world state.
//
// A successful lookup proves that the claim was published at some instant;
// it is NOT a reservation/commit. The owner must recheck its authoritative
// map when binding, promoting, or committing a GPU source. Invalidation is
// published BEFORE the owner erases the corresponding authoritative claim.
namespace OptiCraft {
class Gpu_Claim_Read_View {
public:
    struct Position {
        int x=0,y=0,z=0;
        bool operator==(const Position&) const = default;
    };
    struct Position_Hash {
        size_t operator()(Position p) const noexcept {
            // Mix signed coordinates in unsigned space, including negatives.
            uint64_t h=0x9e3779b97f4a7c15ULL;
            const auto mix=[&](uint32_t v){
                uint64_t k=v;
                k^=k>>16;k*=0x7feb352dULL;k^=k>>15;k*=0x846ca68bULL;k^=k>>16;
                h^=k+0x9e3779b97f4a7c15ULL+(h<<6)+(h>>2);
            };
            mix(static_cast<uint32_t>(p.x));
            mix(static_cast<uint32_t>(p.y));
            mix(static_cast<uint32_t>(p.z));
            return static_cast<size_t>(h);
        }
    };

    explicit Gpu_Claim_Read_View(uint64_t generation=1) noexcept :generation_(generation) {}
    Gpu_Claim_Read_View(const Gpu_Claim_Read_View&)=delete;
    Gpu_Claim_Read_View& operator=(const Gpu_Claim_Read_View&)=delete;

    // Owner only. Publish a newly accepted claim after authoritative insertion.
    // Allocation failure must reject that claim rather than leave a live claim
    // which foreign threads can never validate.
    bool grant(int x,int y,int z,uint64_t claim,uint64_t generation) noexcept {
        if(!claim || !generation)return false;
        try {
            std::unique_lock lock(mutex_);
            if(generation!=generation_)return false;
            return claims_.try_emplace(Position{x,y,z},Entry{Position{x,y,z},claim}).second;
        } catch (...) {return false;}
    }

    // Owner only. Revoke BEFORE deleting the authoritative entry. An obsolete
    // ticket must never revoke a replacement claim at the same coordinate.
    bool revoke(int x,int y,int z,uint64_t claim) noexcept {
        if(!claim)return false;
        std::unique_lock lock(mutex_);
        const auto it=claims_.find({x,y,z});
        if(it==claims_.end() || it->second.serial!=claim)return false;
        unlink(it->second);
        claims_.erase(it);
        return true;
    }

    // Explicit world transition; invalidates ALL old generation readers.
    void begin_generation(uint64_t generation) noexcept {
        std::unique_lock lock(mutex_);
        head_=tail_=nullptr;
        pending_=0;
        claims_.clear();
        generation_=generation;
    }

    // Foreign GPU threads. Never holds the lock across a manager/GPU call.
    bool current(int x,int y,int z,uint64_t claim,uint64_t generation) const noexcept {
        if(!claim || !generation)return false;
        std::lock_guard lock(mutex_);
        if(generation_!=generation)return false;
        const auto it=claims_.find({x,y,z});
        return it!=claims_.end() && it->second.serial==claim;
    }
    // Claim serials are process-wide, never recycled (including world reload).
    // For long-lived owned GPU tokens which already carry that exact serial.
    bool current_serial(int x,int y,int z,uint64_t claim) const noexcept {
        std::lock_guard lock(mutex_);
        const auto it=claims_.find({x,y,z});
        return claim && it!=claims_.end() && it->second.serial==claim;
    }
    struct Retirement { Position position{}; uint64_t claim=0,generation=0; };
    static constexpr size_t retirement_budget=128;
    struct Retirement_Batch { std::array<Retirement,retirement_budget> items{}; size_t count=0; };
    // GPU owner ONLY, after exact stream token retirement has been proved.
    // Intrusive links are in the already allocated claim node: no allocation,
    // no overflow, one request per claim. unordered_map rehash preserves nodes.
    bool request_retirement(int x,int y,int z,uint64_t claim) noexcept {
        std::lock_guard lock(mutex_);
        const auto it=claims_.find({x,y,z});
        if(!claim || it==claims_.end() || it->second.serial!=claim)return false;
        auto& e=it->second;
        if(!e.queued)append(e);
        return true;
    }
    // World owner only. A request stays queued until authoritative revocation.
    // Rotate blocked requests to the tail, so a pinned promotion cannot starve
    // other retired chunks. No manager callback while holding this mutex.
    Retirement_Batch retirement_batch(size_t limit=retirement_budget) noexcept {
        std::lock_guard lock(mutex_);
        Retirement_Batch out;
        const auto n=std::min({limit,pending_,retirement_budget});
        for(size_t i=0;i<n;++i){
            auto& e=*head_;
            out.items[out.count++]={e.position,e.serial,generation_};
            unlink(e);append(e);
        }
        return out;
    }
    size_t pending_retirements() const noexcept {
        std::lock_guard lock(mutex_);return pending_;
    }
    size_t size() const noexcept {
        std::lock_guard lock(mutex_);
        return claims_.size();
    }
private:
    mutable std::mutex mutex_;
    struct Entry {
        Position position; uint64_t serial;
        Entry* prev=nullptr; Entry* next=nullptr; bool queued=false;
    };
    void append(Entry& e) noexcept {
        e.prev=tail_;e.next=nullptr;e.queued=true;
        if(tail_)tail_->next=&e;else head_=&e;
        tail_=&e;++pending_;
    }
    void unlink(Entry& e) noexcept {
        if(!e.queued)return;
        if(e.prev)e.prev->next=e.next;else head_=e.next;
        if(e.next)e.next->prev=e.prev;else tail_=e.prev;
        e.prev=e.next=nullptr;e.queued=false;--pending_;
    }
    std::unordered_map<Position,Entry,Position_Hash> claims_;
    Entry* head_=nullptr; Entry* tail_=nullptr;
    size_t pending_=0;
    uint64_t generation_=1;
};
} // namespace OptiCraft
