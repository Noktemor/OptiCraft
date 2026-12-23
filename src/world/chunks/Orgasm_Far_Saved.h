#pragma once
#include "world/storage/Visual_Record.h"
#include <atomic>
#include <array>
#include <chrono>
#include <mutex>
#include <stop_token>
#include <thread>
#include <cstdlib>
#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>
namespace Chunk_Residency {
struct Far_Saved_Box {
    uint8_t x=0,y=0,z=0,X=0,Y=0,Z=0;
    uint16_t material=0;
};
struct Far_Saved_Face {
    uint8_t x=0,y=0,z=0,X=0,Y=0,Z=0,normal=0;
    uint16_t material=0;
};
struct Far_Saved_Section {
    int x=0,y=0,z=0;
    std::vector<Far_Saved_Box> boxes;
    std::vector<Far_Saved_Face> faces;
};
struct Far_Saved_Cut {int x=0,y=0,z=0;std::array<uint8_t,1024> top{};};
struct Far_Saved_Empty {int x=0,y=0,z=0;};
struct Far_Saved_Frame {
    std::vector<Far_Saved_Empty> empty;
    std::vector<Far_Saved_Cut> cuts;
    std::vector<Far_Saved_Section> sections;
    std::vector<Visual_Record> records;
    size_t readSections=0,boxes=0,omitted=0,faces=0;
    bool completed=true;
    // Set only by the world owner after revalidating pending and live edits.
    // A prepared renderer may retain the old mesh; this independent gate
    // withdraws its saved draw ranges without discarding the terrain.
    mutable uint64_t authorProof=0; // world owner only
    mutable uint64_t authorProofMask=0; // world owner only, same ordered records
    mutable uint64_t storageRecords=0; // owner only: queue + region proof before live exclusions
    mutable std::atomic<uint64_t> visibleRecords{0};
    bool has_record(uint64_t mask,int x,int y,int z)const noexcept{
        if(records.size()>64)return false;
        for(size_t i=0;i<records.size();++i)
            if((mask&(uint64_t{1}<<i))&&records[i].x==x&&records[i].y==y&&records[i].z==z)return true;
        return false;
    }
};

// Optional visual-only source lane. The natural terrain's first publication,
// refinement worker and packed buffer never wait for saved records.
class Far_Saved_Lane {
    using Clock=std::chrono::steady_clock;
    std::shared_ptr<const Far_Saved_Frame> current_,pending_;
    std::mutex mutex_;
    std::atomic<bool> complete_{false};
    Clock::time_point lastAttempt_{};
    int lastX_=0,lastZ_=0,lastNear_=0,lastBelow_=INT32_MIN;bool retry_=false;
    uint64_t authorEpoch_=0;
    std::jthread worker_;
public:
    Far_Saved_Lane()=default;
    ~Far_Saved_Lane(){if(current_)current_->visibleRecords.store(0,std::memory_order_release);if(worker_.joinable())worker_.request_stop();}
    Far_Saved_Lane(const Far_Saved_Lane&)=delete;
    Far_Saved_Lane& operator=(const Far_Saved_Lane&)=delete;
    template<class Build>
    void update(int x,int z,int near,uint64_t epoch,bool allowFresh,Clock::time_point now,Build build,int below=INT32_MIN){
        if(worker_.joinable()&&complete_.load(std::memory_order_acquire)){
            worker_.join();std::lock_guard lock(mutex_);
            if(pending_){
                // Identical ordered immutable record identities produce the
                // same geometry for this bound generator. A successful no-op
                // scan preserves its GPU revision and visibility proof.
                if(current_&&current_->records==pending_->records&&current_->boxes==pending_->boxes&&current_->faces==pending_->faces)pending_.reset();
                else{
                    if(current_)current_->visibleRecords.store(0,std::memory_order_release);
                    current_=std::move(pending_);
                }
                retry_=false;
            }else retry_=true;
        }
        if(worker_.joinable()||!allowFresh)return;
        if(lastAttempt_!=Clock::time_point{}&&now-lastAttempt_<std::chrono::seconds(1))return;
        const bool changed=std::max(std::abs(int64_t(x)-lastX_),std::abs(int64_t(z)-lastZ_))>=8||near!=lastNear_||below!=lastBelow_||epoch!=authorEpoch_;
        static const bool separateRefresh=[]{
            const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SAVED_STORAGE_REFRESH");return !v||v[0]!='0';
        }();
        // Live claims temporarily hide exact ranges, but do not invalidate the
        // immutable payload itself. An authored admission changes epoch, and
        // an identity mismatch or busy proof still retries on the short lane.
        const bool invalid=current_&&!current_->records.empty()&&(current_->records.size()>64||
            (separateRefresh?current_->storageRecords:current_->visibleRecords.load(std::memory_order_acquire))
                !=visual_record_mask(current_->records.size()));
        if(current_&&!retry_&&!changed&&!invalid&&now-lastAttempt_<std::chrono::seconds(8))return;
        lastAttempt_=now;retry_=false;lastX_=x;lastZ_=z;lastNear_=near;lastBelow_=below;authorEpoch_=epoch;
        complete_.store(false,std::memory_order_relaxed);
        try{worker_=std::jthread([this,build=std::move(build)](std::stop_token stop){
            std::shared_ptr<const Far_Saved_Frame> result;
            try{result=build(stop);}catch(...){}
            {std::lock_guard lock(mutex_);pending_=std::move(result);}
            complete_.store(true,std::memory_order_release);
        });}catch(...){}
    }
    std::shared_ptr<const Far_Saved_Frame> snapshot()const noexcept{return current_;}
};
}
