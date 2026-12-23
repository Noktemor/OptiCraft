#include "rendering/vulkan/meshing/GpuMeshTransactions.h"
#include <algorithm>
#include <limits>
#include <iterator>
#include <iostream>
#include <stdexcept>
#include <new>

namespace OptiCraft::Vulkan {
GpuMeshTransactions::GpuMeshTransactions(uint32_t slots, uint64_t opaqueBytes,
                                         uint64_t miscBytes, uint32_t batch, uint32_t workBudget, uint32_t batchCount)
    : slots_(slots), batches_(batchCount), opaque_(opaqueBytes), misc_(miscBytes), maxBatch_(batch),
      workBudget_(workBudget?workBudget:batch*8u) {
    // Shader indices are uint32, therefore buffers cannot exceed 2^32 records.
    if (!slots || !batch || !batchCount || !opaqueBytes || !miscBytes ||
        opaqueBytes / 8 > UINT32_MAX || miscBytes / 32 > UINT32_MAX)
        throw std::invalid_argument("Invalid GPU mesh arena/scheduler dimensions");
    for(auto& b:batches_)b.jobs.reserve(batch);
    for(uint32_t slot=0;slot<slots;++slot){
        idlePending_.push_back(slot);
        slots_[slot].pendingNode=std::prev(idlePending_.end());
    }
}
void GpuMeshTransactions::selectBatch(uint32_t index) {
    if(index>=batches_.size())throw std::out_of_range("GPU mesh batch index");
    selectedBatch_=index;
}
void GpuMeshTransactions::releaseBatch() {
    for(const auto& j:batch().jobs)slots_[j.slot].inFlight=false;
    batch().jobs.clear();batch().phase=Phase::Idle;
}
void GpuMeshTransactions::enqueue(uint32_t slot){
    auto& s=slots_[slot];
    if(s.pending)return;
    auto& queue=s.interactive?interactivePending_:pending_;
    queue.splice(queue.end(),idlePending_,s.pendingNode);
    s.pending=true;++pendingCount_;
}
void GpuMeshTransactions::cancelPending(Resident& s) noexcept{
    if(s.pending){
        auto& queue=s.interactive?interactivePending_:pending_;
        idlePending_.splice(idlePending_.end(),queue,s.pendingNode);
        s.pending=false;--pendingCount_;
    }
}
void GpuMeshTransactions::dirty(uint32_t slot, uint32_t generation, uint32_t workCost,bool interactive) {
    if (slot >= slots_.size() || !generation) throw std::out_of_range("dirty GPU slot");
    auto& s = slots_[slot];
    if (!s.active || s.generation != generation) {
        defer(s.opaque, s.misc);
        s.opaque = {}; s.misc = {};s.publishedRevision=0;
        s.active = true;
        if(s.generation!=generation)s.revision=0;
        s.generation = generation;
        cancelPending(s);s.interactive=false;
    }
    if(interactive && !s.interactive){cancelPending(s);s.interactive=true;}
    s.workCost=std::max(1u,workCost);
    if (++s.revision == 0) ++s.revision;
    s.retryOnRelease=false;
    s.forceLegacy=false;
    enqueue(slot);
}
void GpuMeshTransactions::clearEmpty(uint32_t slot, uint32_t generation) {
    if(slot>=slots_.size() || !generation)throw std::out_of_range("empty GPU slot");
    auto& s=slots_[slot];
    defer(s.opaque,s.misc);
    s.opaque={};s.misc={};s.active=false;cancelPending(s);s.interactive=false;s.retryOnRelease=false;s.generation=generation;
    if(++s.revision==0)++s.revision;
}
void GpuMeshTransactions::evict(uint32_t slot, uint32_t generation) {
    if (slot >= slots_.size()) throw std::out_of_range("evict GPU slot");
    auto& s = slots_[slot];
    if (!s.active || s.generation != generation) return; // stale unload
    defer(s.opaque, s.misc);
    s.opaque = {}; s.misc = {}; s.active = false; cancelPending(s); s.interactive=false; s.retryOnRelease=false;
    if (++s.revision == 0) ++s.revision;
}
bool GpuMeshTransactions::current(const Entry& j) const {
    const auto& s = slots_[j.slot];
    return s.active && s.generation == j.generation && s.revision == j.revision;
}
void GpuMeshTransactions::defer(BufferRange a, BufferRange b) {
    if (a || b) retirement_.push_back({a,b,completedFrames_+3});
}
void GpuMeshTransactions::discard(Entry& j) {
    // These candidates are not visible in published GPU draw commands. They
    // nevertheless need to wait for the previous emit submission's fence.
    if (j.opaqueCandidate && !opaque_.release(j.opaqueCandidate))
        throw std::logic_error("Candidate opaque range double release");
    if (j.miscCandidate && !misc_.release(j.miscCandidate))
        throw std::logic_error("Candidate misc range double release");
    j.opaqueCandidate={};j.miscCandidate={};
}
bool GpuMeshTransactions::hasReadyInteractive() const noexcept {
    for(const auto slot:interactivePending_){
        const auto& s=slots_[slot];
        if(s.active && !s.inFlight)return true;
    }
    return false;
}
bool GpuMeshTransactions::batchInteractive(uint32_t index) const noexcept {
    return index<batches_.size() && std::any_of(batches_[index].jobs.begin(),batches_[index].jobs.end(),
        [](const Entry& j){return j.interactive;});
}
bool GpuMeshTransactions::startCount(uint32_t budget,bool permitOversize) {
    if(!budget)budget=workBudget_;
    if (batch().phase!=Phase::Idle) return false;
    batch().jobs.clear();
    uint64_t work=0;
    auto drain=[&](std::list<uint32_t>& queue){
        size_t scan=queue.size();
        while(scan-- && !queue.empty() && batch().jobs.size()<maxBatch_){
            const auto slot=queue.front();
            auto& s=slots_[slot];
            if(s.inFlight){queue.splice(queue.end(),queue,queue.begin());continue;}
            if((!permitOversize||!batch().jobs.empty()) && work+s.workCost>budget)break;
            work+=s.workCost;cancelPending(s);s.inFlight=true;
            batch().jobs.push_back({slot,s.generation,s.revision});
            batch().jobs.back().workCost=s.workCost;
            batch().jobs.back().forceLegacy=s.forceLegacy;
            batch().jobs.back().interactive=s.interactive;
            if(s.interactive)++stats_.interactiveStarted;
        }
    };
    drain(interactivePending_);
    // Keep interactive batches short rather than mixing them with distant work.
    if(batch().jobs.empty()&&(permitOversize||!hasReadyInteractive())){
        // Preserve the preallocated queue and interactive lane. Look only
        // at a bounded prefix, move at most one first appearance, and
        // admit the FIFO head after three such reorders to bound starvation.
        if(preferFirstAppearance_&&firstReorders_<3){
            auto first=pending_.end(),chosen=pending_.end();
            size_t scanned=0;
            for(auto it=pending_.begin();it!=pending_.end()&&scanned++<64;++it){
                const auto& s=slots_[*it];
                if(!s.active||s.inFlight)continue;
                if(first==pending_.end()){
                    first=it;
                    if(!s.publishedRevision)break; // FIFO is already first visual
                    continue;
                }
                if(!s.publishedRevision&&(permitOversize||s.workCost<=budget)){chosen=it;break;}
            }
            if(chosen!=pending_.end()){
                pending_.splice(pending_.begin(),pending_,chosen);++firstReorders_;
            }
        }else firstReorders_=0;
        drain(pending_);
    }
    if (batch().jobs.empty()) return false;
    batch().phase=Phase::Counting;
    return true;
}
bool GpuMeshTransactions::finishCount(std::span<const uint32_t> opaqueCounts,
                                      std::span<const uint32_t> miscCounts) {
    if (batch().phase!=Phase::Counting || batch().fastSlab || opaqueCounts.size()!=batch().jobs.size() ||
        miscCounts.size()!=batch().jobs.size()) throw std::logic_error("Unexpected count result");
    bool any=false;
    for (size_t i=0;i<batch().jobs.size();++i) {
        auto& j=batch().jobs[i];
        if (!current(j)) {j.eligible=false; ++stats_.stale;continue;}
        j.opaqueCount=opaqueCounts[i];j.miscCount=miscCounts[i];
        if (uint64_t(j.opaqueCount)*8 > opaque_.capacity() ||
            uint64_t(j.miscCount)*32 > misc_.capacity()) {
            j.eligible=false; ++stats_.overflow;continue;
        }
        try {
            if (j.opaqueCount) {
                auto allocated=opaque_.allocate(uint64_t(j.opaqueCount)*8,16);
                if (!allocated) {j.eligible=false; slots_[j.slot].retryOnRelease=true; ++stats_.allocationFailures;continue;}
                j.opaqueCandidate=*allocated;
            }
            if (j.miscCount) {
                auto allocated=misc_.allocate(uint64_t(j.miscCount)*32,32);
                if (!allocated) {
                    discard(j);j.eligible=false;slots_[j.slot].retryOnRelease=true;++stats_.allocationFailures;continue;
                }
                j.miscCandidate=*allocated;
            }
            any=true;
        } catch(const std::bad_alloc&) {
            // Host metadata allocation failed, not necessarily arena capacity.
            // Return both candidates and retry the same revision on a later batch.
            discard(j);j.eligible=false;enqueue(j.slot);++stats_.allocationFailures;
        }
    }
    // Arena-capacity failures wait for reclamation or invalidation; host
    // metadata failures are requeued for a later budgeted batch.
    if (!any) {releaseBatch();return false;}
    batch().phase=Phase::Emitting;
    return true;
}
BufferRange GpuMeshTransactions::reserveFastOpaque(uint32_t capacity, uint32_t miscCapacity) {
    auto& b=batch();
    if(b.phase!=Phase::Counting || b.fastSlab || !capacity ||
       std::any_of(b.jobs.begin(),b.jobs.end(),[](const Entry& j){return j.forceLegacy;}))return {};
    // Round each worst-case job to 16-byte alignment. Slabs use the same arena
    // as ordinary candidates, so simultaneous batches cannot alias live draws.
    const uint64_t stride=(uint64_t(capacity)+1u)&~uint64_t(1);
    if(stride>opaque_.capacity()/8/b.jobs.size()){++stats_.fastReservationMisses;return {};}
    std::optional<BufferRange> range;
    try {
        range=opaque_.allocate(stride*8*b.jobs.size(),16);
        if(!range){++stats_.fastReservationMisses;return {};}
        if(miscCapacity){
            if(uint64_t(miscCapacity)>misc_.capacity()/32/b.jobs.size()){
                if(!opaque_.release(*range))throw std::logic_error("Invalid fast rollback");
                ++stats_.fastReservationMisses;return {};
            }
            auto miscRange=misc_.allocate(uint64_t(miscCapacity)*32*b.jobs.size(),32);
            if(!miscRange){
                if(!opaque_.release(*range))throw std::logic_error("Invalid fast rollback");
                ++stats_.fastReservationMisses;return {};
            }
            b.fastMiscSlab=*miscRange;b.fastMiscCapacity=miscCapacity;
        }
        b.fastSlab=*range;b.fastCapacity=capacity;++stats_.fastBatches;
        return *range;
    } catch(const std::bad_alloc&) {
        if(range && !opaque_.release(*range))throw std::logic_error("Invalid fast reservation rollback");
        ++stats_.fastReservationMisses;return {};
    }
}
void GpuMeshTransactions::finishFastOpaque(std::span<const uint32_t> counts,
                                           std::span<const FastDraw> draws,
                                           std::span<const uint32_t> miscCounts) {
    auto& b=batch();
    if(b.phase!=Phase::Counting || !b.fastSlab || counts.size()!=b.jobs.size() || draws.size()!=b.jobs.size() || (b.fastMiscSlab ? miscCounts.size()!=b.jobs.size() : !miscCounts.empty()))
        throw std::logic_error("Unexpected fast opaque result");
    // Reconstruct the shader's deterministic prefix allocation. Validate every
    // returned indirect command before transferring slab ownership to chunks.
    uint64_t cursor=b.fastSlab.offset;
    bool validBatch=true;
    for(size_t i=0;i<b.jobs.size();++i){
        const uint32_t n=counts[i];
        if(n>b.fastCapacity){validBatch &= draws[i]==FastDraw{};continue;}
        const FastDraw expected{6,n,0,uint32_t(cursor/8)};
        validBatch &= draws[i]==expected;
        cursor+=((uint64_t(n)+1u)&~uint64_t(1))*8;
    }
    validBatch &= cursor<=b.fastSlab.offset+b.fastSlab.size;
    std::vector<BufferRange> retained, retainedMisc;
    bool opaquePartitioned=false;
    try {
        retained.reserve(b.jobs.size());
        retainedMisc.reserve(b.jobs.size());
        cursor=b.fastSlab.offset;
        for(size_t i=0;i<b.jobs.size();++i){
            auto& j=b.jobs[i];const uint32_t n=counts[i];
            const bool fits=n<=b.fastCapacity;
            const uint32_t m=b.fastMiscSlab?miscCounts[i]:0u;
            const bool miscFits=m<=b.fastMiscCapacity;
            j.eligible=false;
            if(!current(j)){++stats_.stale;}
            else if(!validBatch || !fits || !miscFits){
                if(!miscFits)++stats_.fastMiscOverflow;
                // Same revision must use the exact legacy path, not retry the cache forever.
                slots_[j.slot].forceLegacy=true;enqueue(j.slot);++stats_.fastFallbacks;
            }else{
                j.eligible=true;j.opaqueCount=n;j.miscCount=m;
                // Preserve even the zero-count base for verifyEmit/indirect ABI.
                j.opaqueCandidate={cursor,uint64_t(n)*8};
                if(n)retained.push_back(j.opaqueCandidate);
                if(b.fastMiscSlab){
                    // The shader emits directly into its own bounded fixed-stride region.
                    // Keep only the actual prefix, returning all unused capacity.
                    j.miscCandidate={b.fastMiscSlab.offset+uint64_t(i)*b.fastMiscCapacity*32,uint64_t(m)*32};
                    if(m)retainedMisc.push_back(j.miscCandidate);
                }
            }
            if(fits)cursor+=((uint64_t(n)+1u)&~uint64_t(1))*8;
        }
        const auto usedBefore=opaque_.used();
        if(!opaque_.partition(b.fastSlab,retained))throw std::logic_error("Invalid fast opaque partition");
        opaquePartitioned=true;
        if(opaque_.used()<usedBefore)reclaimedSinceFrame_=true;
        if(b.fastMiscSlab){
            const auto miscBefore=misc_.used();
            if(!misc_.partition(b.fastMiscSlab,retainedMisc))throw std::logic_error("Invalid fast misc partition");
            if(misc_.used()<miscBefore)reclaimedSinceFrame_=true;
        }
        for(const auto& j:b.jobs)if(j.eligible){++stats_.fastJobs;if(b.fastMiscSlab)++stats_.fastMixedJobs;}
    } catch(const std::bad_alloc&) {
        // Both slabs are fence-complete. If the first partition committed, its
        // retained pieces now own the allocation; the second slab is unchanged.
        if(opaquePartitioned){
            for(auto range:retained)if(!opaque_.release(range))throw std::logic_error("Invalid fast opaque rollback");
        }else if(!opaque_.release(b.fastSlab))throw std::logic_error("Invalid fast slab rollback");
        if(b.fastMiscSlab && !misc_.release(b.fastMiscSlab))throw std::logic_error("Invalid fast misc rollback");
        reclaimedSinceFrame_=true;
        for(auto& j:b.jobs){
            j.opaqueCandidate={};j.miscCandidate={};j.eligible=false;
            if(current(j)){slots_[j.slot].forceLegacy=true;enqueue(j.slot);}
        }
        ++stats_.allocationFailures;
    }
    b.fastSlab={};b.fastMiscSlab={};b.fastCapacity=0;b.fastMiscCapacity=0;b.phase=Phase::Emitting;
}
std::vector<GpuMeshTransactions::DrawChange>
GpuMeshTransactions::verifyEmit(std::span<const uint32_t> opaqueCounts,
                                std::span<const uint32_t> miscCounts) {
    if (batch().phase!=Phase::Emitting || opaqueCounts.size()!=batch().jobs.size() ||
        miscCounts.size()!=batch().jobs.size()) throw std::logic_error("Unexpected emit result");
    std::vector<DrawChange> result;
    result.reserve(batch().jobs.size());
    // Reserve retirement metadata before changing candidates or recording GPU draws.
    reserveRetirements(batch().jobs.size());
    for(size_t i=0;i<batch().jobs.size();++i){
        Entry& j=batch().jobs[i];
        DrawChange d{j.slot,j.generation,j.opaqueCount,j.miscCount,
                     uint32_t(j.opaqueCandidate.offset/8),uint32_t(j.miscCandidate.offset/32),false};
        if (j.eligible && current(j) && opaqueCounts[i]==j.opaqueCount &&
            miscCounts[i]==j.miscCount) {
            d.valid=true;
        } else {
            if (j.eligible && current(j)) {
                // A current revision must remain scheduled until a verified
                // candidate exists. Keep the previous published ranges alive.
                ++stats_.countEmitErrors;
                std::cerr << "[Vulkan] Count/Emit rejected slot=" << j.slot
                          << " generation=" << j.generation << " revision=" << j.revision
                          << " opaque=" << j.opaqueCount << '/' << opaqueCounts[i]
                          << " misc=" << j.miscCount << '/' << miscCounts[i] << '\n';
                slots_[j.slot].forceLegacy=true;
                enqueue(j.slot);
                ++stats_.verificationRetries;
            } else if (j.eligible) ++stats_.stale;
            discard(j);j.eligible=false;
        }
        result.push_back(d);
    }
    return result;
}
void GpuMeshTransactions::reserveRetirements(size_t extra) {
    if(extra>retirement_.max_size()-retirement_.size())throw std::length_error("GPU retirement capacity");
    const auto required=retirement_.size()+extra;
    if(required>retirement_.capacity()){
        const auto capacity=retirement_.capacity();
        const auto growth=capacity>retirement_.max_size()/2?retirement_.max_size():capacity*2;
        retirement_.reserve(std::max(required,growth));
    }
}
void GpuMeshTransactions::acceptPublish(std::span<const DrawChange> changes) {
    if (batch().phase!=Phase::Emitting || changes.size()!=batch().jobs.size())
        throw std::logic_error("Invalid publish transaction");
    // Validate the entire batch before changing any published ownership.
    size_t retirementCount=0;
    for(size_t i=0;i<batch().jobs.size();++i){
        const Entry& j=batch().jobs[i];
        const DrawChange& d=changes[i];
        if(d.slot!=j.slot || d.generation!=j.generation)
            throw std::invalid_argument("Wrong GPU publish slot/generation");
        if (d.valid) {
            if (!j.eligible || !current(j) || d.opaqueCount!=j.opaqueCount ||
                d.miscCount!=j.miscCount || d.opaqueBase!=j.opaqueCandidate.offset/8 ||
                d.miscBase!=j.miscCandidate.offset/32)
                throw std::logic_error("Invalid GPU publish candidate");
            const auto& s=slots_[j.slot];
            if(s.opaque || s.misc)++retirementCount;
        }
    }
    reserveRetirements(retirementCount);
    for(size_t i=0;i<batch().jobs.size();++i){
        auto& j=batch().jobs[i];
        const auto& d=changes[i];
        if(d.valid){
            Resident& s=slots_[j.slot];
            defer(s.opaque,s.misc);
            s.opaque=j.opaqueCandidate;s.misc=j.miscCandidate;s.publishedRevision=j.revision;
            s.interactive=false;
            j.opaqueCandidate={};j.miscCandidate={};
            ++stats_.published;
            if(j.interactive)++stats_.interactivePublished;
        }
        discard(j);
    }
    releaseBatch();
}
void GpuMeshTransactions::completedFrame() {
    ++completedFrames_;
    // Conservative release: at least three *successfully waited* frame-slot
    // fences have passed after retirement. Never uses vkDeviceWaitIdle here.
    bool reclaimed=reclaimedSinceFrame_;reclaimedSinceFrame_=false;
    auto it=std::remove_if(retirement_.begin(),retirement_.end(),[this,&reclaimed](const Deferred& d){
        if(d.readyFrame>completedFrames_)return false;
        if(d.opaque && !opaque_.release(d.opaque))throw std::logic_error("Stale opaque range");
        if(d.misc && !misc_.release(d.misc))throw std::logic_error("Stale misc range");
        reclaimed=true;
        return true;
    });
    retirement_.erase(it,retirement_.end());
    // Only retry after actual retirement returns GPU memory, not every frame.
    // A failed allocation must not leave a still-resident chunk permanently blank.
    if(reclaimed)for(uint32_t i=0;i<slots_.size();++i){
        auto& s=slots_[i];
        if(!s.active || !s.retryOnRelease)continue;
        s.retryOnRelease=false;
        enqueue(i);++stats_.allocationRetries;
    }
}
size_t GpuMeshTransactions::pendingCount() const noexcept {
    return pendingCount_;
}
uint32_t GpuMeshTransactions::batchWork(bool eligibleOnly) const noexcept {
    uint32_t cost=0;
    for(const auto& j:batch().jobs)if(!eligibleOnly || (j.eligible && current(j)))cost+=j.workCost;
    return cost;
}
void GpuMeshTransactions::cancelInFlight() {
    // Called after all GPU fences have completed (shutdown only).
    const auto previous=selectedBatch_;
    for(uint32_t i=0;i<batches_.size();++i){
        selectBatch(i);for(auto& j:batch().jobs)discard(j);
        if(batch().fastSlab && !opaque_.release(batch().fastSlab))throw std::logic_error("Invalid canceled fast slab");
        if(batch().fastMiscSlab && !misc_.release(batch().fastMiscSlab))throw std::logic_error("Invalid canceled fast misc slab");
        batch().fastSlab={};batch().fastMiscSlab={};batch().fastCapacity=0;batch().fastMiscCapacity=0;releaseBatch();
    }
    selectBatch(previous);
}
} // namespace OptiCraft::Vulkan
