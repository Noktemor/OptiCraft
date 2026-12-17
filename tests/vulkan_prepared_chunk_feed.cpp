#include "world/chunks/Chunk_Manager.h"
#include "rendering/vulkan/streaming/VulkanGameChunkFeed.h"
#include "rendering/vulkan/rendering/SurfaceLod.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <thread>
#include <numeric>
using namespace OptiCraft::Vulkan;

static size_t total=0,passed=0;
void check(const char* msg,bool ok){++total;if(ok)++passed;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';}
std::shared_ptr<const PreparedChunk> copy(const ChunkKey& key,const Chunk& c){
    auto p=std::make_shared<PreparedChunk>();
    p->key=key;p->instance=c.instance;p->blocksVersion=c.bv;p->meshVersion=c.mv;
    p->interactiveEpoch=c.edit;p->containsBlocks=c.has;
    p->paletteIds=c.blocks.paletteIds;p->blocksUniform=c.blocks.uniform;p->lightUniform=c.light.uniform;
    if(c.blocks.uniform){const uint32_t id=c.blocks.paletteIds[0];p->blockWords={id|(id<<16)};}
    else {p->blockWords.resize(kChunkBlockWords);packBlockIds(c.blocks.cells,p->blockWords);}
    p->metaWords=packSparseMetadata(c.blocks.metadata);
    if(c.light.uniform){p->lightWords={uint32_t(c.light.cells[0])*0x01010101u};}
    else {p->lightWords.resize(kChunkVoxels/4);for(size_t i=0;i<kChunkVoxels;i+=4)
        p->lightWords[i/4]=uint32_t(c.light.cells[i])|(uint32_t(c.light.cells[i+1])<<8)|
            (uint32_t(c.light.cells[i+2])<<16)|(uint32_t(c.light.cells[i+3])<<24);}
    return p;
}
bool equalPkt(const LiveChunkPacket& a,const LiveChunkPacket& b){
    return a.position==b.position&&a.chunkInstance==b.chunkInstance&&a.blocksVersion==b.blocksVersion&&
        a.meshKinds==b.meshKinds&&a.priority==b.priority&&a.meshVersion==b.meshVersion&&
        a.blockWords==b.blockWords&&a.metaWords==b.metaWords&&a.lightWords==b.lightWords&&
        a.lodOnly==b.lodOnly&&a.lightOnly==b.lightOnly&&a.interactive==b.interactive&&a.lodRevision==b.lodRevision;
}
int main(){
    for(unsigned bits:{1u,2u,4u,8u}){
        PreparedChunk compact;
        compact.blockPaletteBits=bits;
        compact.blockPaletteWords.resize(kChunkVoxels*bits/64);
        compact.paletteIds.resize(1u<<bits);
        for(size_t i=0;i<compact.paletteIds.size();++i)compact.paletteIds[i]=uint16_t(65535u-i*251u);
        std::vector<uint16_t> flat(kChunkVoxels);
        std::vector<uint32_t> expected(kChunkBlockWords),decoded;
        uint32_t rng=72634;
        for(unsigned i=0;i<kChunkVoxels;++i){
            rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
            const unsigned index=rng&((1u<<bits)-1);
            flat[i]=compact.paletteIds[index];
            compact.blockPaletteWords[i*bits/64]|=uint64_t(index)<<((i*bits)&63u);
        }
        packBlockIds(flat,expected);
        compact.writeUploadBlockWords(decoded);
        check("compact prepared palette exactly preserves packed IDs",expected==decoded &&
            compact.blockPaletteWords.size()*8==size_t(kChunkVoxels)*bits/8);
    }
    Chunk_Manager live;
    std::vector<Renderable_Chunk> members;
    for(int x=0;x<6;++x){
        Chunk c; c.instance=x+4;c.bv=1;c.mv=1;
        c.blocks.uniform=(x%3==0);c.light.uniform=(x%2==0);
        c.blocks.paletteIds=x%3==0?std::vector<uint16_t>{1}:std::vector<uint16_t>{0,1,2};
        for(size_t i=0;i<kChunkVoxels;++i){c.blocks.cells[i]=c.blocks.uniform?1:uint16_t(i%3);
            c.light.cells[i]=c.light.uniform?0xf0:uint8_t(i%255);}
        if(x==1)c.blocks.metadata={3,9,27,18};
        if(x==5){c.has=false;c.blocks.paletteIds={0};c.blocks.uniform=true;c.blocks.cells.fill(0);}
        live.chunks.emplace(ChunkKey{0,x,0,0},std::move(c));members.push_back({{x,0,0}});
    }
    PreparedChunkFrame frame;frame.dimension=0;frame.captureEpoch=live.epoch;
    frame.dirtyEpoch=Chunk::dirtyCount;frame.interactiveEpoch=Chunk::interactiveCount;
    for(const auto& [key,c]:live.chunks)frame.chunks.emplace(key,copy(key,c));
    std::vector<LiveChunkPacket> a,b;
    VulkanGameChunkFeed oldFeed,newFeed;
    std::array<uint8_t,65536> kinds{};kinds[1]=1;kinds[2]=2;
    oldFeed.setMeshKinds(kinds);newFeed.setMeshKinds(kinds);
    oldFeed.setTrackedBudget(16);newFeed.setTrackedBudget(16);
    oldFeed.setSink([&](std::vector<LiveChunkPacket>&& packets){a=std::move(packets);});
    newFeed.setSink([&](std::vector<LiveChunkPacket>&& packets){b=std::move(packets);});
    oldFeed.acceptFrame(members,live,0,16);
    const auto before=live.reads;
    newFeed.acceptPreparedFrame(members,frame,0,16);
    check("prepared Vulkan feed does not query live Chunk_Manager",live.reads==before);
    std::cout<<"METRIC initial_legacy_world_queries="<<before<<" prepared_renderer_world_queries="<<(live.reads-before)<<"\n";
    check("same initial packet count",a.size()==b.size()&&a.size()>2);
    bool same=a.size()==b.size();for(size_t i=0;i<std::min(a.size(),b.size());++i)same&=equalPkt(a[i],b[i]);
    check("initial full block/meta/light packets equivalent",same);
    check("CPU mirrored packets carry valid light channels",std::all_of(a.begin(),a.end(),[](const auto& p){return p.lightWords.size()==1||p.lightWords.size()==kChunkVoxels/4;})&&std::all_of(b.begin(),b.end(),[](const auto& p){return p.lightWords.size()==1||p.lightWords.size()==kChunkVoxels/4;}));
    check("uniform blocks retain one packed word",std::any_of(b.begin(),b.end(),[](auto& p){return p.blockWords.size()==1;}));
    check("dense blocks retain full payload",std::any_of(b.begin(),b.end(),[](auto& p){return p.blockWords.size()==kChunkBlockWords;}));
    check("sparse metadata preserved",std::any_of(b.begin(),b.end(),[](auto& p){return p.metaWords.size()==kChunkVoxels/4;}));
    check("uniform light remains compact",std::any_of(b.begin(),b.end(),[](auto& p){return p.lightWords.size()==1;}));
    auto prior=frame.chunks.at({0,1,0,0});
    // World source changes: neither old handle nor old GPU data may be mutated.
    live.chunks.at({0,1,0,0}).light.cells.fill(0xa3);live.chunks.at({0,1,0,0}).mv++;
    Chunk::dirtyCount++;live.epoch++;frame.captureEpoch=live.epoch;frame.dirtyEpoch=Chunk::dirtyCount;
    frame.chunks.at({0,1,0,0})=copy({0,1,0,0},live.chunks.at({0,1,0,0}));
    check("old source immutable after light revision",prior->lightWords[0]!=frame.chunks.at({0,1,0,0})->lightWords[0]);
    std::this_thread::sleep_for(std::chrono::milliseconds(21));
    a.clear();b.clear();
    oldFeed.acceptFrame(members,live,0,16);
    newFeed.acceptPreparedFrame(members,frame,0,16);
    check("light-only status matches source path",a.size()==b.size()&&
        std::equal(a.begin(),a.end(),b.begin(),[](auto& x,auto& y){return equalPkt(x,y);}));
    check("light update carries actual CPU bytes",std::any_of(b.begin(),b.end(),[](const auto& p){
        return p.position==ChunkKey{0,1,0,0}&&!p.lightWords.empty()&&p.lightWords.front()==0xa3a3a3a3u;}));
    // Camera-only LOD controls do not reupload source arrays.
    oldFeed.setPriorityCenter({-18,0,0});newFeed.setPriorityCenter({-18,0,0});
    a.clear();b.clear();
    oldFeed.acceptFrame(members,live,0,16);newFeed.acceptPreparedFrame(members,frame,0,16);
    check("LOD control parity after camera movement",a.size()==b.size()&&
        std::equal(a.begin(),a.end(),b.begin(),[](auto& x,auto& y){return equalPkt(x,y);}));
    check("camera LOD sends source-free control when eligible",std::all_of(b.begin(),b.end(),[](auto& p){return p.lodOnly || !p.blockWords.empty();}));
    // Force new revision and interactive packet, check stable priority.
    live.chunks.at({0,2,0,0}).edit=2;live.chunks.at({0,2,0,0}).bv++;
    Chunk::interactiveCount=2;Chunk::dirtyCount++;
    frame.captureEpoch=++live.epoch;frame.dirtyEpoch=Chunk::dirtyCount;frame.interactiveEpoch=Chunk::interactiveCount;
    frame.chunks.at({0,2,0,0})=copy({0,2,0,0},live.chunks.at({0,2,0,0}));
    oldFeed.acceptFrame(members,live,0,1);newFeed.acceptPreparedFrame(members,frame,0,1);
    check("interactive edit priority parity",a.size()==b.size()&&
        std::equal(a.begin(),a.end(),b.begin(),[](auto& x,auto& y){return equalPkt(x,y);})&&
        !b.empty()&&b.front().position.x==2);
    const auto after=live.reads;
    for(int i=0;i<100;++i)newFeed.acceptPreparedFrame(members,frame,0,4);
    check("repeated graphics frames never touch world",after==live.reads);
    // GPU admission failures must not falsely acknowledge a revision.
    int attempts=0;
    std::vector<LiveChunkPacket> retried;
    VulkanGameChunkFeed fail;
    fail.setMeshKinds(kinds);fail.setTrackedBudget(16);
    fail.setSink([&](std::vector<LiveChunkPacket>&& ps){
        if(++attempts==1)throw LodControlSourceMissing("stale GPU source");
        retried=std::move(ps);
    });
    fail.acceptPreparedFrame(members,frame,0,16);
    check("recoverable GPU rejection does not escape to game loop",attempts==1);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    fail.acceptPreparedFrame(members,frame,0,16);
    check("recoverable GPU rejection retries full CPU snapshots",attempts==2&&!retried.empty()&&
        std::all_of(retried.begin(),retried.end(),[](const auto& p){return !p.lodOnly&&!p.lightOnly&&
            !p.blockWords.empty()&&!p.metaWords.empty()&&!p.lightWords.empty();}));
    // A new dimension may reuse all old coordinates. clear() must evict old keys.
    std::vector<ChunkKey> evicted;
    VulkanGameChunkFeed withEviction;
    withEviction.setMeshKinds(kinds);withEviction.setTrackedBudget(16);
    withEviction.setSink([](auto&&){},[&](ChunkKey k){evicted.push_back(k);});
    withEviction.acceptPreparedFrame(members,frame,0,16);
    const auto tracked=withEviction.trackedCount();
    withEviction.clear();
    check("world teardown evicts all acknowledged Vulkan chunk keys",tracked>0&&evicted.size()==tracked&&withEviction.trackedCount()==0);
    check("old feed remains compatible with legacy Chunk_Manager path",oldFeed.trackedCount()>0);
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
    return total==passed?0:1;
}
