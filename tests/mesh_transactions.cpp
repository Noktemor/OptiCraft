#include "rendering/vulkan/meshing/GpuMeshTransactions.h"
#include "rendering/vulkan/streaming/ExactVoxelSpanCache.h"
#include "world/chunks/Chunk_MetaWord.h"
#include <iostream>
#include <random>
#include <stdexcept>
using namespace OptiCraft::Vulkan;
void check(bool ok) { if(!ok) throw std::runtime_error("regression failed"); }
void publish(GpuMeshTransactions& q, uint32_t n) {
    const uint32_t zero=0;
    check(q.finishCount({&n,1},{&zero,1}));
    auto changes=q.verifyEmit({&n,1},{&zero,1});
    check(changes[0].valid);
    q.acceptPublish(changes);
}
void checkPackedMetadata() {
    std::vector<uint32_t> pairs, packed;
    auto add=[&](uint32_t index, uint8_t value) {
        pairs.push_back(index);
        pairs.push_back(value);
        packed.push_back(Chunk_MetaWord::make(index,value));
    };
    check(packChunkMetadataWords(packed)==std::vector<uint32_t>{0});
    add(0,255); add(1,0); add(2,38); add(3,17); add(kChunkVoxels-1,254);
    auto words=packChunkMetadataWords(packed);
    check(words==packSparseMetadata(pairs) && words.size()==kChunkVoxels/4);
    check(words.front()==0x112600ffu && words.back()==0xfe000000u);
    pairs.clear(); packed.clear();
    for(uint32_t i=0;i<kChunkVoxels;++i) add(i,157);
    check(packChunkMetadataWords(packed)==packSparseMetadata(pairs));
    check(packChunkMetadataWords(packed)==std::vector<uint32_t>{0x9d9d9d9du});
    pairs.clear(); packed.clear();
    for(uint32_t i=0;i<kChunkVoxels;++i) add(i,uint8_t((i^(i>>6u))&255u));
    check(packChunkMetadataWords(packed)==packSparseMetadata(pairs));
}
int main() {
    checkPackedMetadata();
    const uint32_t n=4, bad=3, zero=0;
    GpuMeshTransactions q(8,4096,4096,1);
    q.dirty(0,1); check(q.startCount()); publish(q,n);
    const auto old=q.opaqueUsed();
    q.dirty(0,1); check(q.startCount());
    check(q.finishCount({&n,1},{&zero,1}));
    auto rejected=q.verifyEmit({&bad,1},{&zero,1});
    check(!rejected[0].valid && q.pendingCount()==1);
    check(q.opaqueUsed()==old); // failed candidate freed; live mesh retained
    q.acceptPublish(rejected);
    check(q.startCount() && q.jobs()[0].forceLegacy); publish(q,n);
    check(q.stats().countEmitErrors==1 && q.stats().verificationRetries==1);
    // Revision changes, promotion, and slot reuse cannot resurrect old jobs.
    for(uint32_t generation=2;generation<1002;++generation) {
        q.evict(0,generation-1); q.dirty(0,generation);
        check(q.startCount());
        q.dirty(0,generation,1,true);
        check(!q.finishCount({&n,1},{&zero,1}));
        check(q.startCount() && q.jobs()[0].interactive); publish(q,n);
        for(int i=0;i<3;++i)q.completedFrame();
    }
    check(q.pendingCount()==0 && q.stats().published==1002 && q.publicationCount()==1002);
    GpuMeshTransactions replacement(2,4096,4096,1);
    replacement.dirty(0,1);check(!replacement.currentPublished(0,1)&&!replacement.hasPublishedDraw(0,1));
    check(replacement.startCount());publish(replacement,n);
    check(replacement.currentPublished(0,1)&&!replacement.currentPublished(0,2)&&replacement.hasPublishedDraw(0,1)&&!replacement.hasPublishedDraw(0,2));
    replacement.dirty(0,1);check(!replacement.currentPublished(0,1)&&replacement.hasPublishedDraw(0,1));
    check(replacement.startCount());publish(replacement,n);check(replacement.currentPublished(0,1));
    replacement.evict(0,1);check(!replacement.currentPublished(0,1)&&!replacement.hasPublishedDraw(0,1));
    // First-draw eligibility is not "currentPublished == false":
    // an outdated previously published mesh must never be drawn twice.
    GpuMeshTransactions preview(2,4096,4096,1);
    preview.dirty(0,1);check(preview.startCount());
    const auto first=preview.jobs()[0];check(preview.canPreviewFirst(first));
    auto invalid=first;invalid.slot=UINT32_MAX;check(!preview.canPreviewFirst(invalid));
    publish(preview,n);check(!preview.canPreviewFirst(first));
    preview.dirty(0,1);check(preview.startCount());
    check(!preview.canPreviewFirst(preview.jobs()[0]));publish(preview,n);
    preview.evict(0,1);preview.dirty(0,2);check(preview.startCount());
    const auto next=preview.jobs()[0];check(preview.canPreviewFirst(next)&&!preview.canPreviewFirst(first));
    preview.dirty(0,2,1,true);check(!preview.canPreviewFirst(next));
    check(!preview.finishCount({&n,1},{&zero,1}));check(preview.startCount());
    check(preview.canPreviewFirst(preview.jobs()[0]));publish(preview,n);
    // One old revision must not suppress independent first-appearance jobs
    // in the same dispatch; a newly invalidated ticket still cannot preview.
    GpuMeshTransactions selective(4,4096,4096,4,8);
    selective.dirty(0,1,1);check(selective.startCount());publish(selective,n);
    selective.dirty(0,1,1);selective.dirty(1,1,1);selective.dirty(2,1,1);
    check(selective.startCount()&&selective.jobs().size()==3);
    const auto collectFirst=[&](){
        std::vector<uint32_t> out;
        for(const auto& job:selective.jobs())
            if(selective.isCurrent(job)&&selective.canPreviewFirst(job))out.push_back(job.slot);
        return out;
    };
    check(collectFirst()==std::vector<uint32_t>({1,2}));
    selective.dirty(2,1,1);
    check(collectFirst()==std::vector<uint32_t>({1}));
    check(!selective.canPreviewFirst(selective.jobs()[0]));
    // A bounded fast-cache overflow must retry once through the regular path.
    GpuMeshTransactions fast(2,4096,4096,1);
    fast.dirty(0,1);check(fast.startCount());check(bool(fast.reserveFastOpaque(4)));
    const uint32_t overflow=5;
    const GpuMeshTransactions::FastDraw emptyDraw{};
    fast.finishFastOpaque({&overflow,1},{&emptyDraw,1});
    auto fallback=fast.verifyEmit({&overflow,1},{&zero,1});
    check(!fallback[0].valid && fast.pendingCount()==1);
    fast.acceptPublish(fallback);
    check(fast.startCount() && fast.jobs()[0].forceLegacy);publish(fast,n);
    // Allocation pressure must make progress when a retired mesh releases memory.
    GpuMeshTransactions pressure(2,64,4096,1);
    pressure.dirty(0,1);check(pressure.startCount());publish(pressure,n);
    pressure.dirty(1,1);check(pressure.startCount());const uint32_t eight=8;
    check(!pressure.finishCount({&eight,1},{&zero,1}));
    pressure.evict(0,1);
    for(int i=0;i<3;++i)pressure.completedFrame();
    check(pressure.pendingCount()==1 && pressure.stats().allocationRetries==1);
    check(pressure.startCount());publish(pressure,eight);
    // Spare Count budget can use a second independent lane, but may not
    // oversubscribe the frame or bypass a waiting interactive edit.
    GpuMeshTransactions spare(8,4096,4096,2,8,2);
    for(uint32_t slot=0;slot<4;++slot)spare.dirty(slot,1,2);
    check(spare.startCount(8,true)&&spare.jobs().size()==2&&spare.batchWork(false)==4);
    spare.selectBatch(1);
    check(spare.startCount(4,false)&&spare.jobs().size()==2&&spare.batchWork(false)==4);
    check(spare.inFlightCount()==4&&spare.pendingCount()==0);
    GpuMeshTransactions strict(8,4096,4096,2,8,2);
    strict.dirty(0,1,2,true);check(strict.startCount());
    strict.dirty(1,1,9,true);strict.dirty(2,1,1,false);
    strict.selectBatch(1);
    check(!strict.startCount(6,false)&&strict.pendingCount()==2);
    check(strict.startCount(8,true)&&strict.jobs().size()==1&&strict.jobs()[0].slot==1&&strict.batchWork(false)==9);
    // Bounded first-appearance preference: old exact draws remain
    // available, interactive edits always go first, FIFO rebuild is served
    // after three bypasses, and stale/cancelled slots remain safe.
    GpuMeshTransactions firstQ(16,32768,32768,1,8);
    firstQ.dirty(0,1);check(firstQ.startCount());publish(firstQ,n);
    firstQ.dirty(0,1);firstQ.dirty(1,1);firstQ.dirty(2,1);firstQ.dirty(3,1);firstQ.dirty(4,1);
    firstQ.setPreferFirstAppearance(true);
    firstQ.dirty(5,1,8,true);
    check(firstQ.startCount()&&firstQ.jobs()[0].slot==5);publish(firstQ,n);
    for(uint32_t expected:{1u,2u,3u}){
        check(firstQ.startCount()&&firstQ.jobs()[0].slot==expected);publish(firstQ,n);
    }
    check(firstQ.startCount()&&firstQ.jobs()[0].slot==0);publish(firstQ,n);
    firstQ.evict(4,1);firstQ.dirty(6,1);firstQ.setPreferFirstAppearance(false);
    check(firstQ.startCount()&&firstQ.jobs()[0].slot==6);publish(firstQ,n);
    check(firstQ.pendingCount()==0);
    std::cout<<"PASS: first appearance priority, interactive precedence and bounded rebuild fairness\n";
    ExactVoxelSpanCache cache; cache.reset(4);
    std::mt19937 rng(132);
    std::vector<uint32_t> words(16384), gpu(words.size());
    for(unsigned iteration=0;iteration<2000;++iteration) {
        for(unsigned j=0;j<1+iteration%20;++j)words[rng()%words.size()]=rng();
        if(iteration%31==0)cache.invalidateSlot(0);
        auto plan=cache.plan(0,0,iteration/113,words);
        if(plan.mode==ExactVoxelSpanCache::Mode::Full)gpu=words;
        else for(auto span:plan.spans)
            std::copy_n(words.begin()+span.firstWord,span.wordCount,gpu.begin()+span.firstWord);
        check(gpu==words);
        check(cache.plan(0,0,iteration/113,words).mode==ExactVoxelSpanCache::Mode::Reuse);
    }
    std::cout<<"PASS: Count/Emit retry, retained mesh, 1000 stale/promoted/recycled jobs, 2000 exact delta uploads\n";
}
