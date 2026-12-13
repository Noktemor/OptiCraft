#include "world/chunks/Chunk_Manager.h"
#include "rendering/vulkan/streaming/VulkanFeedLifecycleInbox.h"
#include "rendering/vulkan/streaming/VulkanGameChunkFeed.h"
#include "rendering/vulkan/rendering/SurfaceLod.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_set>
#include <vector>

using namespace OptiCraft::Vulkan;


static int passed=0,total=0;
static void check(const char* name,bool pass){
    ++total;if(pass)++passed;
    std::cout<<(pass?"PASS ":"FAIL ")<<name<<'\n';
}
static ChunkKey key(int x,int dimension=0){return {dimension,x,0,0};}
static PreparedChunkFrame frameWith(int count,int dimension=0){
    PreparedChunkFrame frame;
    frame.dimension=dimension;frame.captureEpoch=1;
    for(int i=0;i<count;++i){
        auto chunk=std::make_shared<PreparedChunk>();
        chunk->key=key(i,dimension);
        chunk->instance=100+i;chunk->blocksVersion=1;chunk->meshVersion=1;
        chunk->containsBlocks=true;chunk->blocksUniform=true;chunk->lightUniform=true;
        chunk->paletteIds={1};chunk->blockWords={0x00010001};
        chunk->metaWords={0};chunk->lightWords={0xF0F0F0F0};
        frame.chunks.emplace(chunk->key,std::move(chunk));
    }
    return frame;
}
static std::vector<Renderable_Chunk> renderable(int count){
    std::vector<Renderable_Chunk> r;
    for(int i=0;i<count;++i)r.push_back({{i,0,0}});
    return r;
}
static void configure(VulkanGameChunkFeed& feed,std::vector<ChunkKey>& evictions){
    std::array<uint8_t,65536> kinds{};kinds[1]=1;
    feed.setMeshKinds(kinds);feed.setTrackedBudget(64);
    feed.setSink([](std::vector<LiveChunkPacket>&&){},[&](ChunkKey k){evictions.push_back(k);});
}
int main(){
    {
        VulkanFeedLifecycleInbox inbox;
        const auto empty=inbox.take();
        check("initial generation and no commands",empty.worldGeneration==0&&!empty.reset&&empty.unloaded.empty());
        inbox.chunkUnloaded(key(1));inbox.chunkUnloaded(key(1));inbox.chunkUnloaded(key(2));
        check("duplicate unload coalesces",inbox.pending()==2);
        const auto batch=inbox.take();
        check("FIFO among distinct keys",batch.unloaded==std::vector<ChunkKey>{key(1),key(2)});
        check("take empties queue",inbox.pending()==0&&inbox.take().unloaded.empty());
        inbox.chunkUnloaded(key(7));
        const auto gen=inbox.resetWorld();
        inbox.chunkUnloaded(key(8));
        const auto reset=inbox.take();
        check("reset is generation barrier",gen==1&&reset.worldGeneration==1&&reset.reset&&reset.unloaded.empty());
        inbox.chunkUnloaded(key(9));
        const auto after=inbox.take();
        check("post-reset unload preserved",!after.reset&&after.unloaded==std::vector<ChunkKey>{key(9)});
        check("generation stable on regular invalidation",after.worldGeneration==1&&inbox.generation()==1);
    }
    {
        VulkanFeedLifecycleInbox inbox;
        inbox.chunkUnloaded(key(1));inbox.chunkUnloaded(key(2));
        auto failed=inbox.take();
        inbox.chunkUnloaded(key(2));inbox.chunkUnloaded(key(3));
        inbox.retry(std::move(failed));
        auto merged=inbox.take();
        check("failed batch requeued before later commands",merged.unloaded==std::vector<ChunkKey>{key(1),key(2),key(3)});
        inbox.chunkUnloaded(key(50));auto stale=inbox.take();
        inbox.resetWorld();inbox.retry(std::move(stale));
        auto fresh=inbox.take();
        check("old-generation retry cannot corrupt new world",fresh.reset&&fresh.unloaded.empty());
        inbox.chunkUnloaded(key(1));auto stale2=inbox.take();
        inbox.resetWorld();[[maybe_unused]] auto consumedReset=inbox.take();inbox.retry(std::move(stale2));
        check("old-generation retry after reset drain dropped",inbox.take().unloaded.empty());
    }
    {
        VulkanFeedLifecycleInbox inbox;
        constexpr int producers=4,perProducer=1000;
        std::vector<std::thread> threads;
        for(int p=0;p<producers;++p)threads.emplace_back([&,p]{
            for(int i=0;i<perProducer;++i){inbox.chunkUnloaded(key(p*perProducer+i));inbox.chunkUnloaded(key(p*perProducer+i));}
        });
        for(auto& t:threads)t.join();
        const auto batch=inbox.take();
        std::unordered_set<ChunkKey,ChunkKeyHash> unique(batch.unloaded.begin(),batch.unloaded.end());
        check("four producers preserve exactly 4000 distinct unloads",batch.unloaded.size()==4000&&unique.size()==4000&&!batch.reset);
        check("parallel producers bounded and no duplicate",inbox.pending()==0&&unique.contains(key(3999))&&unique.contains(key(0)));
    }
    {
        VulkanFeedLifecycleInbox inbox;
        for(int i=0;i<5000;++i)inbox.chunkUnloaded(key(i));
        const auto overflow=inbox.take();
        check("backpressure converts overflow to safe rebuild",overflow.reset&&overflow.unloaded.empty());
        check("overflow preserves world generation",overflow.worldGeneration==0);
        inbox.chunkUnloaded(key(0));
        check("post-overflow commands accepted",inbox.take().unloaded==std::vector<ChunkKey>{key(0)});
    }
    {
        // Compare the original direct single-owner feed lifecycle with the
        // mailbox-driven path on the *real* feed implementation.
        auto frame=frameWith(4);auto visible=renderable(4);
        VulkanGameChunkFeed direct,queued;
        std::vector<ChunkKey> directEvicted,queuedEvicted;
        configure(direct,directEvicted);configure(queued,queuedEvicted);
        direct.acceptPreparedFrame(visible,frame,0,16);
        queued.acceptPreparedFrame(visible,frame,0,16);
        check("both feeds acknowledged initial uploads",direct.trackedCount()==4&&queued.trackedCount()==4);
        VulkanFeedLifecycleInbox inbox;
        direct.chunkUnloaded(key(1));direct.chunkUnloaded(key(3));
        inbox.chunkUnloaded(key(1));inbox.chunkUnloaded(key(3));
        check("producing unloads does not call GPU from world thread",queued.trackedCount()==4&&queuedEvicted.empty());
        drainVulkanFeedLifecycle(inbox,queued);
        check("render owner processes equivalent unloads",queued.trackedCount()==direct.trackedCount()&&queuedEvicted==directEvicted);
        direct.clear();inbox.resetWorld();
        check("producing reset does not call GPU from world thread",queued.trackedCount()==2&&queuedEvicted.size()==2);
        drainVulkanFeedLifecycle(inbox,queued);
        std::unordered_set<ChunkKey,ChunkKeyHash> directSet(directEvicted.begin(),directEvicted.end());
        std::unordered_set<ChunkKey,ChunkKeyHash> queuedSet(queuedEvicted.begin(),queuedEvicted.end());
        check("reset retires same keys as direct reference",queued.trackedCount()==0&&direct.trackedCount()==0&&directSet==queuedSet&&queuedSet.size()==4);
        check("empty drain no side effects",(drainVulkanFeedLifecycle(inbox,queued),queuedEvicted.size()==4));
    }
    {
        auto frame=frameWith(2);auto visible=renderable(2);
        VulkanGameChunkFeed feed;
        std::array<uint8_t,65536> kinds{};kinds[1]=1;
        feed.setMeshKinds(kinds);feed.setTrackedBudget(64);
        int failuresLeft=1;int evictions=0;
        feed.setSink([](auto&&){},[&](ChunkKey){
            if(failuresLeft-->0)throw std::runtime_error("GPU rejected eviction");
            ++evictions;
        });
        feed.acceptPreparedFrame(visible,frame,0,16);
        VulkanFeedLifecycleInbox inbox;inbox.chunkUnloaded(key(0));
        bool caught=false;
        try {drainVulkanFeedLifecycle(inbox,feed);}catch(const std::runtime_error&){caught=true;}
        check("failed eviction propagates to caller",caught);
        check("GPU rejection leaves tracked key and retry command",feed.trackedCount()==2&&inbox.pending()==1);
        drainVulkanFeedLifecycle(inbox,feed);
        check("retry performs acknowledged eviction exactly once",feed.trackedCount()==1&&evictions==1&&inbox.pending()==0);
        failuresLeft=1;inbox.resetWorld();
        try {drainVulkanFeedLifecycle(inbox,feed);}catch(const std::runtime_error&){caught=true;}
        check("failed reset retains unacknowledged resident",feed.trackedCount()==1&&evictions==1);
        drainVulkanFeedLifecycle(inbox,feed);
        check("reset retry evicts remaining resident",feed.trackedCount()==0&&evictions==2);
    }
    {
        auto frame=frameWith(3);auto visible=renderable(3);
        VulkanGameChunkFeed feed;
        std::array<uint8_t,65536> kinds{};kinds[1]=1;
        feed.setMeshKinds(kinds);feed.setTrackedBudget(64);
        int callbackCalls=0;
        std::vector<ChunkKey> accepted;
        feed.setSink([](auto&&){},[&](ChunkKey k){
            ++callbackCalls;
            if(callbackCalls==2)throw std::runtime_error("partial GPU eviction failure");
            accepted.push_back(k);
        });
        feed.acceptPreparedFrame(visible,frame,0,16);
        VulkanFeedLifecycleInbox inbox;
        inbox.resetWorld();
        bool failed=false;
        try{drainVulkanFeedLifecycle(inbox,feed);}catch(const std::runtime_error&){failed=true;}
        check("partially failed reset reports GPU rejection",failed&&callbackCalls==2);
        check("acknowledged reset evictions are removed immediately",feed.trackedCount()==2);
        drainVulkanFeedLifecycle(inbox,feed);
        std::unordered_set<ChunkKey,ChunkKeyHash> set(accepted.begin(),accepted.end());
        check("retry retires remaining keys without duplicating GPU callback",feed.trackedCount()==0&&set.size()==3&&accepted.size()==3&&callbackCalls==4);
    }
    {
        // All-world reset can supersede a batch that a graphics consumer took
        // but could not finish, including concurrency between take and retry.
        VulkanFeedLifecycleInbox inbox;
        inbox.chunkUnloaded(key(1));
        auto old=inbox.take();
        std::thread producer([&]{inbox.resetWorld();inbox.chunkUnloaded(key(99));});
        producer.join();
        inbox.retry(std::move(old));
        const auto current=inbox.take();
        check("concurrent world reset supersedes old batch",current.reset&&current.worldGeneration==1&&current.unloaded.empty());
        check("new world resumes after reset",(inbox.chunkUnloaded(key(99)),inbox.take().unloaded==std::vector<ChunkKey>{key(99)}));
    }
    {
        VulkanFeedLifecycleInbox inbox;
        auto start=std::chrono::steady_clock::now();
        for(int iteration=0;iteration<500;++iteration){
            for(int i=0;i<32;++i)inbox.chunkUnloaded(key(i));
            auto batch=inbox.take();
            if(batch.unloaded.size()!=32){check("microbench invariant",false);break;}
        }
        auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
        std::cout<<"BENCH enqueue+dedup+take 16k keys: "<<elapsed<<" us (one warm run, not GPU time)\n";
    }
    {
        // Actual feed: force a render to retain a prepared frame across an
        // unload. Baseline Game checked only generation and membership epoch.
        VulkanFeedLifecycleInbox inbox;VulkanGameChunkFeed feed;
        auto old=frameWith(1);auto visible=renderable(1);
        std::vector<ChunkKey> evictions;configure(feed,evictions);
#ifndef OPTICRAFT_BASELINE_FEED_REVISION
        old.feedRevision=inbox.revision();
#endif
        feed.acceptPreparedFrame(visible,old,0,16);
        inbox.chunkUnloaded(key(0));
        // Camera movement bypasses the feed's time-based scan throttle.
        feed.setPriorityCenter({1,0,0});
#ifdef OPTICRAFT_BASELINE_FEED_REVISION
        drainVulkanFeedLifecycle(inbox,feed);
        if(old.worldGeneration==inbox.generation())feed.acceptPreparedFrame(visible,old,0,16);
#else
        const auto revision=drainVulkanFeedLifecycle(inbox,feed);
        if(old.worldGeneration==inbox.generation() && old.feedRevision==revision)
            feed.acceptPreparedFrame(visible,old,0,16);
#endif
        check("retained same-world frame cannot reupload acknowledged unload",feed.trackedCount()==0);
        auto fresh=frameWith(1);fresh.captureEpoch=2;
#ifndef OPTICRAFT_BASELINE_FEED_REVISION
        fresh.feedRevision=inbox.revision();
#endif
        feed.setPriorityCenter({2,0,0});
        feed.acceptPreparedFrame(visible,fresh,0,16);
        check("new publication can legitimately reload same key",feed.trackedCount()==1);
    }
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
    return total==passed?0:1;
}
