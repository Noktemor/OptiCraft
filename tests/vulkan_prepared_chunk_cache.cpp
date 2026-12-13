#include "rendering/vulkan/streaming/VulkanPreparedChunkFrame.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <memory>
#include <optional>
#include <random>
#include <thread>
#include <unordered_map>
#include <vector>
using namespace OptiCraft::Vulkan;
namespace OptiCraft::Vulkan {
size_t ChunkKeyHash::operator()(const ChunkKey& k)const noexcept {
    uint64_t h=uint32_t(k.dimension);
    for(int v:{k.x,k.y,k.z})h=(h*0x9e3779b97f4a7c15ULL)^uint32_t(v);
    return size_t(h^(h>>33));
}}
static int passed=0,total=0;
void check(const char* s,bool yes){++total;if(yes)++passed;std::cout<<(yes?"PASS ":"FAIL ")<<s<<'\n';}
using R=PreparedChunkRevision;
using Revisions=std::unordered_map<ChunkKey,R,ChunkKeyHash>;
std::shared_ptr<const PreparedChunk> make(ChunkKey k,R r){
    auto p=std::make_shared<PreparedChunk>();p->key=k;p->instance=r.instance;p->blocksVersion=r.blocks;
    p->meshVersion=r.mesh;p->interactiveEpoch=r.interactive;
    p->blockWords={uint32_t(k.x),uint32_t(r.blocks)};p->lightWords={uint32_t(r.mesh)};p->paletteIds={1,2};
    return p;
}
int main(int argc,char** argv){
    PreparedChunkCache cache;
    PreparedChunkExchange exchange;
    Revisions revisions;
    std::vector<ChunkKey> desired;
    for(int i=0;i<96;++i){ChunkKey k{7,i-48,i%5,-i};desired.push_back(k);revisions.emplace(k,R{1,1,1,0});}
    int makes=0,probes=0;
    auto probe=[&](ChunkKey k)->std::optional<R>{++probes;auto it=revisions.find(k);return it==revisions.end()?std::nullopt:std::optional<R>{it->second};};
    auto produce=[&](ChunkKey k,R rev){++makes;return make(k,rev);};
    check("empty exchange returns no snapshot",!exchange.acquire());
    check("first batch bounded to sixteen",cache.update(desired,probe,produce,16)==16);
    check("only sixteen payloads retained",cache.size()==16&&makes==16);
    const auto epoch1=cache.revision();
    check("nonempty capture increments revision",epoch1>0);
    check("uncaptured chunk has no visible source",!cache.snapshot().contains(desired[50]));
    while(cache.size()<desired.size())cache.update(desired,probe,produce,16);
    check("remaining 80 sources filled over five batches",cache.size()==96&&makes==96);
    check("all negative and positive coordinates indexed",cache.snapshot().contains(desired.front())&&cache.snapshot().contains(desired.back()));
    auto old=cache.snapshot().at(desired[0]);
    const auto fullEpoch=cache.revision();
    cache.update(desired,probe,produce,16);
    check("unchanged revisions cause no recapture",makes==96&&cache.revision()==fullEpoch);
    check("unchanged source shares same allocation",cache.snapshot().at(desired[0])==old);
    // Same-instance revisions must remain visible until the work budget allows
    // capture; replacing the instance cannot leak its predecessor.
    revisions.at(desired[0]).blocks=9;
    cache.update(desired,probe,produce,0);
    check("changed same-instance source remains visible during backpressure",cache.snapshot().at(desired[0])==old);
    cache.update(desired,probe,produce,1);
    check("changed revision replaced when budget returns",cache.snapshot().at(desired[0])!=old&&cache.snapshot().at(desired[0])->blocksVersion==9);
    check("older retained snapshot is still immutable",old->blocksVersion==1);
    auto old2=cache.snapshot().at(desired[1]);
    revisions.at(desired[1]).instance=77;
    cache.update(desired,probe,produce,0);
    check("new instance immediately invalidates previous source",!cache.snapshot().contains(desired[1]));
    cache.update(desired,probe,produce,1);
    check("new instance captured correctly",cache.snapshot().at(desired[1])->instance==77);
    check("old instance survives in old handle but not published",old2->instance==1);
    // Higher-priority edits should skip a long queue of ordinary changed chunks.
    for(auto& [k,r]:revisions)r.mesh++;
    revisions.at(desired.back()).interactive=1001;
    const int before=makes;
    cache.update(desired,probe,produce,1);
    check("edit prioritized above 95 ordinary dirty sources",makes==before+1&&cache.snapshot().at(desired.back())->interactiveEpoch==1001);
    check("non-interactive changed source retained",cache.snapshot().at(desired[30])->meshVersion==1);
    auto replacement=cache.snapshot().at(desired[30]);
    revisions.erase(desired[30]);
    cache.update(desired,probe,produce,0);
    check("eviction on probe miss removes source",!cache.snapshot().contains(desired[30]));
    check("evicted handle remains valid for old reader",replacement->key==desired[30]);
    // Remove coordinates from membership, despite an aggressive graphics backlog.
    auto fewer=std::vector<ChunkKey>(desired.begin(),desired.begin()+12);
    cache.update(fewer,probe,produce,0);
    check("bounded membership prevents unbounded retention",cache.size()<=12);
    check("removed source never reappears in current map",!cache.snapshot().contains(desired.back()));
    PreparedChunkFrame first;
    first.dimension=7;first.simulationTick=3;first.captureEpoch=cache.revision();first.chunks=cache.snapshot();
    exchange.publish(std::move(first));
    auto held=exchange.acquire();
    check("published frame has correct source revision",held&&held->captureEpoch==cache.revision());
    check("lookup supports negative chunk coordinates",held&&held->get_chunk(desired[0].x,desired[0].y,desired[0].z));
    check("different coordinate returns no source",held&&!held->get_chunk(999,999,999));
    check("wrong dimension cannot look up world source",held&&!held->get_chunk(0,0,0));
    auto generation=held->worldGeneration;
    exchange.invalidate();
    check("world reset clears current frame",!exchange.acquire());
    check("previous graphics handle survives reset",held&&held->simulationTick==3&&held->worldGeneration==generation);
    cache.clear();
    check("world reset clears cache",cache.size()==0);
    PreparedChunkFrame next;next.dimension=1;next.simulationTick=1;exchange.publish(std::move(next));
    check("generation increments on world reset",exchange.acquire()->worldGeneration==generation+1);
    check("old world cannot appear in replacement frame",exchange.acquire()->chunks.empty());
    // Writer/reader safety, including old handles during frequent replacement.
    std::atomic<bool> stop=false,bad=false;
    PreparedChunkExchange multi;
    PreparedChunkFrame initial;initial.simulationTick=1;initial.dimension=7;
    initial.chunks.emplace(desired[0],make(desired[0],R{1,1,1,0}));
    multi.publish(std::move(initial));
    std::vector<std::thread> readers;
    for(int i=0;i<4;++i)readers.emplace_back([&]{
        while(!stop.load(std::memory_order_acquire)){
            auto h=multi.acquire();
            if(h && h->simulationTick!=h->chunks.at(desired[0])->blocksVersion)bad.store(true);
        }
    });
    for(uint64_t i=2;i<=20000;++i){
        PreparedChunkFrame f;f.simulationTick=i;f.dimension=7;f.chunks.emplace(desired[0],make(desired[0],R{1,i,1,0}));
        multi.publish(std::move(f));
    }
    stop.store(true,std::memory_order_release);
    for(auto& t:readers)t.join();
    check("four readers see no torn chunk/tick across 20000 publishes",!bad.load());
    // Continuously changing nearby lighting must not monopolize captures
    // and leave never-uploaded chunks as holes indefinitely.
    PreparedChunkCache streaming;
    Revisions changing;
    for(const auto& k:desired)changing.emplace(k,R{1,1,1,0});
    auto current=[&](ChunkKey k)->std::optional<R>{return changing.at(k);};
    streaming.update(desired,current,produce,16);
    for(int tick=0;tick<12;++tick){
        for(size_t i=0;i<16;++i)++changing.at(desired[i]).mesh;
        streaming.update(desired,current,produce,16);
    }
    check("new terrain eventually captured under continuous nearby lighting changes",streaming.size()==desired.size());
    for(int tick=0;tick<8;++tick)streaming.update(desired,current,produce,16);
    check("all source revisions converge after lighting settles",streaming.pending()==0&&streaming.size()==desired.size());
    PreparedChunkCache failedCapture;
    size_t attempts=0;
    failedCapture.update(desired,current,[&](ChunkKey,R)->std::shared_ptr<const PreparedChunk>{++attempts;return {};},16);
    check("failed captures cannot exhaust an entire tick by bypassing the budget",attempts==16&&failedCapture.pending()==desired.size());
    if(argc>1){
        auto begin=std::chrono::steady_clock::now();
        for(int i=0;i<10000;++i){PreparedChunkFrame f;f.chunks=cache.snapshot();multi.publish(std::move(f));auto h=multi.acquire();}
        const auto end=std::chrono::steady_clock::now();
        std::cout<<"BENCH_PUBLISH_US "<<std::chrono::duration<double,std::micro>(end-begin).count()/10000.0<<'\n';
    }
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
    return passed==total?0:1;
}
