// Compiles the actual Game::publish_vulkan_chunk_sources implementation in a
// small, graphics-free model of its owner dependencies. See runner script.
#include "world/chunks/Chunk_Manager.h"
#include "rendering/vulkan/streaming/MeshResidency.h"
#include "rendering/vulkan/streaming/VulkanGameChunkFeed.h"
#include "utils/configs/Config_World.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <vector>
#include <unordered_set>
using namespace OptiCraft::Vulkan;

namespace glm {struct vec3 {float x=0,y=0,z=0;};}
struct WorldGenerator { int get_dimension_id()const{return 0;} };
struct Pose {glm::vec3 eye()const{return {0,0,0};}};
class Game {
public:
    std::shared_ptr<std::vector<Renderable_Chunk>> m_world_resident_shared;
    std::shared_ptr<Chunk_Manager> m_chunk_manager_ptr;
    std::shared_ptr<WorldGenerator> m_world_generator;
    PreparedChunkCache m_prepared_chunk_cache;
    PreparedChunkExchange m_prepared_chunk_exchange;
    std::vector<ChunkKey> m_prepared_selected_keys;
    std::atomic<size_t> m_prepared_capacity{512};
    size_t m_prepared_selection_capacity=0;
    std::array<int32_t,3> m_prepared_selection_center{};
    int32_t m_prepared_selection_dimension=INT32_MIN;
    uint64_t m_prepared_selection_epoch=UINT64_MAX,m_prepared_selection_dirty=UINT64_MAX;
    uint64_t m_prepared_last_dirty=UINT64_MAX,m_prepared_last_interactive=UINT64_MAX;
    bool m_prepared_chunk_pending=false;
    std::chrono::steady_clock::time_point m_prepared_last_selection_time{},m_prepared_last_capture_time{};
    Pose current_player_pose()const{return {};}
    uint64_t m_world_identity=47;
    void publish_vulkan_chunk_sources(uint64_t chunkEpoch,uint64_t tick,uint64_t feedRevision=0);
};
#include "captured_game_function.inc"
static int total=0,passed=0;
void check(const char* msg,bool ok){++total;if(ok)++passed;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';}
int main(){
    Game g;
    g.m_chunk_manager_ptr=std::make_shared<Chunk_Manager>();
    g.m_world_generator=std::make_shared<WorldGenerator>();
    auto members=std::make_shared<std::vector<Renderable_Chunk>>();
    for(int x=0;x<52;++x){
        Chunk c;c.instance=x+100;c.bv=4;c.mv=4;c.has=x<48;
        c.blocks.uniform=x%4==0;c.light.uniform=x%2==0;
        c.blocks.paletteIds=c.blocks.uniform?std::vector<uint16_t>{1}:std::vector<uint16_t>{0,1};
        for(size_t i=0;i<kChunkVoxels;++i){c.blocks.cells[i]=c.blocks.uniform?1:uint16_t(i%2);
             c.light.cells[i]=c.light.uniform?0xf0:uint8_t((i*7)%256);}
        if(x==1)c.blocks.metadata={2,5};
        if(x==2)c.blocks.metadata={2,0,32767,0};
        if(x==3||x==4||x==5){
            const uint32_t count=x==3?4096u:8192u;
            for(uint32_t i=0;i<count;++i){
                c.blocks.metadata.push_back(i*4);
                c.blocks.metadata.push_back(x==5 && i>=2048?0:i%253+1);
            }
        }
        g.m_chunk_manager_ptr->chunks.emplace(ChunkKey{0,x,0,0},std::move(c));
        members->push_back({{x,0,0}});
    }
    g.m_world_resident_shared=members;
    g.publish_vulkan_chunk_sources(1,1);
    auto a=g.m_prepared_chunk_exchange.acquire();
    check("owner publishes immutable CPU chunk snapshots",a&&a->chunks.size()==16);
    check("source packet captured at matching tick",a&&a->simulationTick==1);
    check("initial cache population remains pending",g.m_prepared_chunk_pending);
    check("first uniform block compressed",a&&a->get_chunk(0,0,0)&&a->get_chunk(0,0,0)->blockWords.size()==1);
    std::vector<uint32_t> firstWords,firstMeta;
    a->get_chunk(1,0,0)->writeUploadBlockWords(firstWords);
    a->get_chunk(1,0,0)->writeUploadMetaWords(firstMeta);
    check("first mixed block captured losslessly in one-bit palette",a->get_chunk(1,0,0)->blockPaletteWords.size()==512 &&
          firstWords.size()==kChunkBlockWords && firstWords[0]==0x00010000u);
    check("sparse metadata captured and expanded on request",a->get_chunk(1,0,0)->packedSparseMeta==std::vector<uint32_t>{Chunk_MetaWord::make(2,5)} &&
          firstMeta.size()==kChunkVoxels/4 && firstMeta[0]==0x50000u);
    std::vector<uint32_t> words;
    const auto* zero = a->get_chunk(2,0,0);
    zero->writeUploadMetaWords(words);
    check("zero-only metadata still uploads as one zero word",
          zero->packedSparseMeta.empty() && zero->payloadBytes()[1]==4 && words==std::vector<uint32_t>{0u});
    for(int x:{3,4}){
        const auto* candidate=a->get_chunk(x,0,0);
        candidate->writeUploadMetaWords(words);
        const auto& oldPairs=g.m_chunk_manager_ptr->chunks.at({0,x,0,0}).blocks.metadata;
        check("threshold case produces identical upload words",words==packSparseMetadata(oldPairs));
        check("sparse payload selected only below dense byte size",
              x==3?(candidate->packedSparseMeta.size()==4096 && candidate->payloadBytes()[1]==16384):
                   (candidate->packedSparseMeta.empty() && candidate->payloadBytes()[1]==32768));
    }
    const auto* tombstones=a->get_chunk(5,0,0);
    tombstones->writeUploadMetaWords(words);
    check("tombstones do not count toward sparse payload capacity",
          tombstones->packedSparseMeta.size()==2048 && tombstones->payloadBytes()[1]==8192 &&
          words==packSparseMetadata(g.m_chunk_manager_ptr->chunks.at({0,5,0,0}).blocks.metadata));
    check("light values packed by owner",a&&a->get_chunk(1,0,0)&&a->get_chunk(1,0,0)->lightWords.size()==kChunkVoxels/4);
    g.publish_vulkan_chunk_sources(1,2);
    g.publish_vulkan_chunk_sources(1,3);
    auto b=g.m_prepared_chunk_exchange.acquire();
    check("three ticks capture up to 48 solid chunk sources",b&&b->chunks.size()==48);
    check("unused remote-air chunks omitted",b&&!b->get_chunk(51,0,0));
    check("owner revision persists across frames",b&&b->get_chunk(0,0,0)==a->get_chunk(0,0,0));
    auto original=b->chunks.at({0,1,0,0});
    auto& live=g.m_chunk_manager_ptr->chunks.at({0,1,0,0});
    live.bv=5;live.mv=5;live.blocks.cells[0]=1;live.edit=50;
    Chunk::dirtyCount++;Chunk::interactiveCount=50;
    g.publish_vulkan_chunk_sources(1,4);
    auto c=g.m_prepared_chunk_exchange.acquire();
    check("interactive edit captured before ordinary streaming",c&&c->chunks.at({0,1,0,0})->blocksVersion==5);
    std::vector<uint32_t> oldVoxelWords,newVoxelWords;
    original->writeUploadBlockWords(oldVoxelWords);
    c->chunks.at({0,1,0,0})->writeUploadBlockWords(newVoxelWords);
    check("previous frame retained unchanged after block edit",original->blocksVersion==4&&oldVoxelWords==firstWords);
    check("new revision contains edited first voxel",newVoxelWords[0]==0x00010001u);
    // Eviction requires a chunk-set epoch bump; sources must not survive it.
    members->erase(members->begin()+20,members->end());
    g.publish_vulkan_chunk_sources(2,5);
    auto d=g.m_prepared_chunk_exchange.acquire();
    check("unloaded membership prunes cached sources",d&&d->chunks.size()<=20);
    check("old source handle survives eviction",b->get_chunk(47,0,0)!=nullptr);
    check("new captured world excludes old distant chunk",d&&!d->get_chunk(47,0,0));
    check("membership epoch published correctly",d&&d->chunkSetEpoch==2);
    g.m_prepared_chunk_exchange.invalidate();g.m_prepared_chunk_cache.clear();
    check("world teardown invalidates prepared exchange",!g.m_prepared_chunk_exchange.acquire());
    check("old render frame valid after world teardown",d&&d->simulationTick==5);
    // Reproduce the artificial 1024-source cutoff on a larger GPU budget.
    Game big;
    big.m_chunk_manager_ptr=std::make_shared<Chunk_Manager>();
    big.m_world_generator=std::make_shared<WorldGenerator>();
    auto large=std::make_shared<std::vector<Renderable_Chunk>>();
    constexpr size_t count=1280;
    for(int x=0;x<int(count);++x){
        Chunk c;c.instance=uint64_t(x)+10000;c.blocks.uniform=true;c.light.uniform=true;
        c.light.cells[0]=0xf0;
        const int cx=x%32-16,cy=x/1024,cz=x/32%32-16;
        big.m_chunk_manager_ptr->chunks.emplace(ChunkKey{0,cx,cy,cz},std::move(c));
        large->push_back({{cx,cy,cz}});
    }
    big.m_world_resident_shared=large;
    big.m_prepared_capacity.store(count);
    for(uint64_t tick=1;tick<=count/16+2;++tick)big.publish_vulkan_chunk_sources(10,tick);
    auto full=big.m_prepared_chunk_exchange.acquire();
    check("1280 CPU sources fit actual 1280 GPU mirror slots",full&&full->chunks.size()==count);
    check("no silent missing source or perpetual pending after filling",full&&full->chunks.size()==count&&!big.m_prepared_chunk_pending);
    VulkanGameChunkFeed feed;
    std::array<uint8_t,65536> kinds{};kinds[1]=1;
    feed.setMeshKinds(kinds);feed.setTrackedBudget(count);
    size_t uploads=0;
    feed.setSink([&](std::vector<LiveChunkPacket>&& p){uploads+=p.size();});
    feed.acceptPreparedFrame(*large,*full,0,count);
    std::cout<<"METRIC eligible="<<count<<" prepared="<<full->chunks.size()<<" packets="<<uploads<<" feed_tracked="<<feed.trackedCount()<<'\n';
    check("actual feed receives all 1280 eligible source packets",uploads==count&&feed.trackedCount()==count);
    big.m_prepared_capacity.store(640);
    big.publish_vulkan_chunk_sources(10,100);
    auto small=big.m_prepared_chunk_exchange.acquire();
    check("capacity shrink alone invalidates source selection",small&&small->chunks.size()==640);
    big.m_prepared_capacity.store(count);
    for(uint64_t tick=101;tick<=142;++tick)big.publish_vulkan_chunk_sources(10,tick);
    check("capacity growth alone restores complete set",big.m_prepared_chunk_exchange.acquire()->chunks.size()==count);
    check("old snapshot still complete after shrink/growth",full->chunks.size()==count);
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
    return passed==total?0:1;
}
