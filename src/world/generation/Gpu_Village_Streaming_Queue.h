#pragma once
#include "world/generation/Gpu_Village_Batch_Plan.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <type_traits>
#include <unordered_map>
#include <utility>

// Owner-thread, bounded *opportunistic* GPU village work. A job never changes
// authoritative block data; its result is a certificate for the later GPU
// overlay stage. Terrain generation, promotion and persistence always have
// scheduling priority. No clock, allocation or GPU polling inside the render
// hot path other than a bounded queue insertion for an acquired column.
class Gpu_Village_Streaming_Queue final {
public:
    struct Key {
        int32_t x=0,z=0;
        bool operator==(const Key&)const=default;
    };
    struct Hash {
        size_t operator()(Key k)const noexcept{
            // Cast through unsigned for deterministic hashing of negatives.
            const uint64_t a=uint32_t(k.x),b=uint32_t(k.z);
            uint64_t v=(a<<32)|b;
            v^=v>>30;v*=0xbf58476d1ce4e5b9ULL;
            v^=v>>27;v*=0x94d049bb133111ebULL;
            return static_cast<size_t>(v^(v>>31));
        }
    };
    struct Stats {
        uint64_t submitted=0,accepted=0,failed=0,rejected=0,discarded=0;
    };
    static constexpr size_t maximum_pending=256;
    static constexpr size_t maximum_remembered=2048;
    static constexpr uint32_t minimum_tiles=64;
    static constexpr uint32_t idle_interval=64;
    // Missing a stable resident witness is not Vulkan backpressure. Avoid
    // pinning the FIFO behind an evicted chunk forever during long flights.
    enum class SubmitResult:uint8_t { Submitted, Busy, MissingWitness };
    static constexpr uint32_t missing_witness_retries=8;

    // One note per unique 320x320 cell. Enqueue order follows the order in
    // which columns become resident; duplicates are always ignored.
    bool note_column(int32_t chunkX,int32_t chunkZ) {
        const auto one=Gpu_Village_Batch_Plan::near_chunk(chunkX,chunkZ,0,63);
        if(one.size!=1)return false;
        const Key key{one.cells[0].cell_x,one.cells[0].cell_z};
        if(seen_.contains(key))return false;
        // Prune the historical dedupe window even when most incoming cells
        // are immediately evicted from the pending FIFO. Generations prevent
        // an old history entry from deleting a more recently requeued key.
        while(history_.size()>=maximum_remembered){
            const auto [old,serial]=history_.front();history_.pop_front();
            auto it=seen_.find(old);
            if(it!=seen_.end() && it->second==serial &&
               !(inflight_ && *inflight_==old))seen_.erase(it);
        }
        if(queue_.size()>=maximum_pending){
            // Under continuous movement prefer the newest cells instead of
            // holding stale positions near a player that has flown away.
            const Key old=queue_.front();queue_.pop_front();
            missingWitnessRetries_=0;
            ++stats_.discarded;
            seen_.erase(old);
        }
        const uint64_t serial=++serial_;
        seen_.emplace(key,serial);history_.emplace_back(key,serial);queue_.push_back(key);
        return true;
    }
    // Called once per owner-thread pump. Never launches while the shared
    // backend or its producer is active. Waits for 64 actual resident tiles.
    template<class Submit>
    bool pump(bool producerIdle,bool prepIdle,bool allowStart,uint32_t residentTiles,
              uint32_t worldSeed,int32_t seaLevel,Submit&& submit){
        ++ticks_;
        if(inflight_||!producerIdle||!prepIdle||!allowStart||
           residentTiles<minimum_tiles||queue_.empty()||
           ticks_-lastAttempt_<idle_interval)return false;
        lastAttempt_=ticks_;
        const Key key=queue_.front();
        const Gpu_Village_Sites::Cell cell{key.x,key.z,worldSeed,seaLevel};
        if(!Gpu_Village_Sites::valid(cell)){
            queue_.pop_front();seen_.erase(key);missingWitnessRetries_=0;++stats_.rejected;return false;
        }
        const auto result=submit(cell);
        if constexpr(std::is_same_v<std::remove_cvref_t<decltype(result)>,bool>){
            // Legacy callers retain the previous backpressure-only contract.
            if(!result)return false;
        }else{
            if(result==SubmitResult::Busy)return false;
            if(result==SubmitResult::MissingWitness){
                if(++missingWitnessRetries_>=missing_witness_retries){
                    queue_.pop_front();seen_.erase(key);++stats_.discarded;
                    missingWitnessRetries_=0;
                }
                return false;
            }
            if(result!=SubmitResult::Submitted)return false;
        }
        missingWitnessRetries_=0;
        queue_.pop_front();inflight_=key;++stats_.submitted;
        return true;
    }
    // Invoke only after the exact Vulkan submission fence has been polled.
    // 'valid' indicates a shader-level certificate, not CPU/GPU world parity.
    bool completed(bool valid,uint32_t accepted)noexcept{
        if(!inflight_)return false;
        if(valid)stats_.accepted+=accepted;
        else ++stats_.failed;
        inflight_.reset();return true;
    }
    bool in_flight()const noexcept{return inflight_.has_value();}
    size_t pending()const noexcept{return queue_.size();}
    size_t remembered()const noexcept{return history_.size();}
    const Stats& stats()const noexcept{return stats_;}
    void reset(){queue_.clear();seen_.clear();history_.clear();inflight_.reset();ticks_=lastAttempt_=serial_=0;missingWitnessRetries_=0;stats_={};}
private:
    std::deque<Key> queue_;
    std::deque<std::pair<Key,uint64_t>> history_;
    std::unordered_map<Key,uint64_t,Hash> seen_;
    std::optional<Key> inflight_;
    uint64_t ticks_=0,lastAttempt_=0,serial_=0;
    uint32_t missingWitnessRetries_=0;
    Stats stats_{};
};
