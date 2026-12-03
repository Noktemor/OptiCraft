#!/usr/bin/env python3
"""Compile the production reservation, commit, and storage gates with minimal
world/GLM/region stubs. Real Chunk_Slot_Pool; registration is a test double.
Stage60 tests the actual voxel reconstruction separately.
"""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[2]
manager=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
header=(root/'src/world/chunks/Chunk_Manager.h').read_text()
def cut(s,a,b):
    i=s.index(a); return s[i:s.index(b,i)]
pre=r'''
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <unordered_map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>
#include <set>
#include <fstream>
#include <tuple>
#include <thread>
#include <chrono>
#include "utils/configs/Config_World.h"
#include "world/chunks/Gpu_World_Streaming_Policy.h"
#include "world/chunks/Visual_Render_Distance.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include "world/generation/Gpu_Worldgen_Data.h"
#include "world/generation/Gpu_Owned_Worldgen_Input.h"
#include "world/generation/Gpu_Overlay_Reference.h"
#include "rendering/vulkan/core/DeviceMemoryUsage.h"
#include "world/generation/Gpu_Village_Parity_Reference.h"
#include "world/generation/Gpu_Village_Sites.h"
namespace glm { struct ivec3 { int x=0,y=0,z=0; bool operator==(const ivec3&)const=default; auto operator<=>(const ivec3&)const=default; }; }
struct Chunk_Key_Hash {size_t operator()(const glm::ivec3& p)const{return std::hash<int>{}(p.x)^ (std::hash<int>{}(p.y)<<1)^ (std::hash<int>{}(p.z)<<2);}};
enum class Dimension_Id:uint16_t {Overworld,Other};
struct World_Generator {
    Dimension_Id dim=Dimension_Id::Other; uint32_t epoch=1;
    Dimension_Id get_dimension_id()const{return dim;}
    uint32_t get_seed()const{return 1;}
    static int sea_level(){return 63;}
    struct Dimension {bool has_sky_light=true;};
    Dimension get_dimension()const{return {};}
    bool owned_gpu_identity_current(const Gpu_Owned_Worldgen_Identity& id)const{
        return id.world==this && id.epoch==epoch && id.dimension==uint32_t(dim);
    }
    Gpu_Owned_Worldgen_Input input(int x,int y,int z)const{
        Gpu_Owned_Worldgen_Input out;out.identity_={this,epoch,0,uint32_t(dim),0,{}};
        out.x_=x;out.y_=y;out.z_=z;out.region_.reset(1,63,7);
        for(auto& c:out.columns_)c.padding=Gpu_Base_Region::enabled;
        assert(out.overlay_.prepare_certified_snapshot(0,{}));return out;
    }
    bool prepare_owned_gpu_input(int x,int y,int z,Gpu_Owned_Worldgen_Input& out,bool=false)const{out=input(x,y,z);return true;}
    bool prepare_owned_gpu_column(int x,int z,const std::vector<int>& ys,std::vector<Gpu_Owned_Worldgen_Input>& out,bool=false)const{for(int y:ys)out.push_back(input(x,y,z));return true;}
};
struct Chunk_Block_Grid;
using Block_ID=uint16_t;
struct Chunk {
    int x,y,z; const World_Generator* m_world_generator;
    std::vector<uint32_t> m_blocks,m_block_light;
    std::array<int,32> m_layer_block_count{};
    std::array<int8_t,1024> m_column_top_opaque{};
    bool modified=false; unsigned mesh=0,dirty=0;
    static inline unsigned serial=0; unsigned instance=++serial;
    Chunk(int x_,int y_,int z_,const World_Generator& gen):x(x_),y(y_),z(z_),m_world_generator(&gen){}
    Dimension_Id get_dimension_id()const{return m_world_generator->get_dimension_id();}
    int get_chunk_x()const{return x;} int get_chunk_y()const{return y;} int get_chunk_z()const{return z;}
    bool is_modified()const{return modified;} unsigned get_mesh_version()const{return mesh;}
    void mark_modified(){modified=true;} void mark_mesh_dirty(){++dirty;}
    void generate_blocks(){}
    const Chunk_Block_Grid& get_blocks()const;
    static std::unique_ptr<Chunk> from_resident_words(int x,int y,int z,Dimension_Id dim,const World_Generator& g,
       std::span<const uint32_t> blocks,std::span<const uint32_t> meta,std::span<const uint32_t> light){
       if(dim!=g.dim||blocks.empty()||meta.empty()||light.empty())return {};
       auto p=std::make_unique<Chunk>(x,y,z,g);p->m_blocks.assign(blocks.begin(),blocks.end());
       p->m_block_light.assign(light.begin(),light.end());p->m_layer_block_count[3]=17;p->m_column_top_opaque[4]=9;
       p->mark_modified();p->mark_mesh_dirty();return p;
    }
};
#include "world/chunks/Chunk_Slot_Pool.h"
enum class Block_Types:Block_ID {Air=0};
struct Block_Registry {static const Block_Registry& get_instance(){static Block_Registry r;return r;}bool is_known(Block_ID id)const{return id<100;}};
struct Chunk_Block_Grid {
    static constexpr size_t voxel_count=32768;
    std::vector<Block_ID> ids;std::vector<std::pair<uint32_t,uint8_t>> meta;
    void assign_flat(const Block_ID* p){ids.assign(p,p+voxel_count);}
    std::vector<Block_ID> palette()const{return ids;}
    void set_meta_by_index(uint32_t i,uint8_t v){meta.emplace_back(i,v);}
    void unpack(Block_ID* out)const {std::fill_n(out,voxel_count,0);}
    void unpack_meta(uint8_t* out)const {std::fill_n(out,voxel_count,0);}
};
inline const Chunk_Block_Grid& Chunk::get_blocks()const{
    static Chunk_Block_Grid empty;return empty;
}
struct Region_File {
    using Key=std::tuple<int,int,int>;
    bool m_open=true; std::ostringstream m_stream; std::set<Key> m_index;std::mutex m_mutex;
    bool confirmed_absent(const Key&);
    std::atomic<unsigned> writes{0};std::atomic<bool> failWrite{false};
    bool write(const Key& key,const Chunk_Block_Grid& grid){
        assert(grid.ids.size()==32768&&grid.ids[0]==7&&grid.ids[1]==0&&grid.meta.empty());
        ++writes;if(failWrite)return false;
        std::lock_guard lock(m_mutex);m_index.insert(key);return true;
    }
    static std::shared_ptr<Region_File> get(const std::filesystem::path&){return shared;}
    static std::shared_ptr<Region_File> shared;
};
std::shared_ptr<Region_File> Region_File::shared=std::make_shared<Region_File>();
struct Chunk_IO {
    using Pending_Key=std::pair<const Region_File*,Region_File::Key>;
    std::set<Pending_Key> m_pending;std::mutex m_mutex;
    bool confirm_unsaved(const std::shared_ptr<Region_File>&,const Region_File::Key&);
    bool has_saved(const std::shared_ptr<Region_File>& r,const Region_File::Key& k)const{return r->m_index.contains(k);}
};
struct World_File {
    std::filesystem::path path;
    std::filesystem::path get_region_path(const std::string&)const{return path;}
    std::filesystem::path get_legacy_chunk_path(int x,int y,int z,const std::string&)const{
        return path/(std::to_string(x)+"_"+std::to_string(y)+"_"+std::to_string(z));}
};
void init_chunk_sky_light(Chunk& chunk,const World_Generator&,bool){assert(chunk.m_block_light==std::vector<uint32_t>{0});chunk.m_block_light={0xf0f0f0};}
struct CoordSet {std::set<glm::ivec3> keys; bool contains(int x,int y,int z)const{return keys.count({x,y,z});}};
struct Chunk_Manager {
    struct Chunk_Result {glm::ivec3 position; uint64_t generation_id; Chunk_Ptr chunk;};
    std::unique_ptr<Chunk_Slot_Pool> m_chunk_pool=std::make_unique<Chunk_Slot_Pool>(1);
    std::map<glm::ivec3,Chunk_Ptr> loaded;
    std::unique_ptr<Chunk_IO> m_chunk_io=std::make_unique<Chunk_IO>();
    World_File m_world_file;
    std::string m_generation_folder;
    CoordSet m_requested_chunks;
    const World_Generator* m_world_generator=nullptr;
    uint64_t m_generation_id=1,m_column_backlog_generation=1;
    bool m_load_backlog=false,m_vulkan_primary=true,m_stop_workers=false,capture=false,wanted=true;
    std::vector<glm::ivec3> m_gpu_visual_backlog;
    size_t m_gpu_visual_cursor=0;
    glm::ivec3 m_player_chunk{};
    int m_player_chunk_y=0,m_load_radius=20,m_vertical_half=4;
    int gpu_generation_cpu_radius()const{return m_gpu_generation_cpu_radius;}
    bool capture_active()const{return capture;}
    bool is_chunk_wanted(const glm::ivec3&)const{return wanted;}
    bool is_chunk_loaded(int x,int y,int z)const{return loaded.count({x,y,z});}
    unsigned registered=0;
    const World_Generator* world_generator()const{return m_world_generator;}
'''
# Exact declarations taken from production, not duplicated API definitions.
pre+=cut(header,'    struct Gpu_Generation_Request','private:')
pre+=cut(header,'    struct Promotion_Reservation','    // recompute_sky_lighting()')
pre+=cut(header,'    void set_gpu_generation_producer','    // Забирает готовые асинхронные пересборки')
pre+=r'''
};
void Chunk_Manager::register_arrived_chunk(Chunk_Result r){
    assert(r.generation_id==m_generation_id&&r.chunk&&r.chunk->modified&&r.chunk->dirty);
    assert(r.chunk.get_deleter().pool==m_chunk_pool.get());
    assert(!loaded.count(r.position));loaded.emplace(r.position,std::move(r.chunk));++registered;
}
namespace OptiCraft::Vulkan {
struct ChunkKey {int32_t dimension,x,y,z; bool operator==(const ChunkKey&)const=default;};
using VkDevice=uint64_t;
struct MockVillageReadbackProof {
    Gpu_Village_Parity_Reference::Packed packed{};
    bool validFor(Gpu_Village_Parity_Reference::ChunkKey k,uint64_t src,uint64_t dst,uint64_t epoch)const{
        return k==Gpu_Village_Parity_Reference::ChunkKey{2,0,2} && src==42 && dst==43 && epoch==47;
    }
};
struct OverlaySnapshot {
    static constexpr size_t blockBytes=65536,metaBytes=32768;
    std::shared_ptr<MockVillageReadbackProof> villageReadbackProof;
    struct Buffer {size_t size() const noexcept{return blockBytes+metaBytes;}} buffer;
    uint64_t ticket=42;bool ready=true;bool villagePreviewOnly=true;VkDevice device=1;
    Gpu_Village_Parity_Reference::ChunkKey villageChunk{};
    uint64_t villageWorldEpoch=0;
};
struct VulkanVillageOverlayRuntime {
    struct Certificate {uint64_t epoch=0;bool valid=false,matches_cpu=false,has_cpu_reference=false;uint32_t changed_words=0,mismatch_words=0,dirty_faces=0,light_halo_faces=0,changed_block_ids=0,block_words=0,metadata_words=0,changed_meta_bytes=0,changed_y_layers=0;};
};
struct VulkanVillageExecutionRuntime {
    struct Certificate {bool valid=false;uint32_t accepted_villages=0;};
    struct Output {uint64_t epoch=0;};
};
struct LiveChunkPacket {
    ChunkKey position;uint64_t chunkInstance=0,blocksVersion=0,meshVersion=0,priority=0;
    uint32_t meshKinds=0;std::vector<uint32_t> lightWords;
    OverlayReference overlayReference;
    bool gpuBlockLightOwned=false;uint64_t lightOwnershipRevision=0;
};
struct VulkanFrameRuntime {
    DeviceMemoryUsage memory;
    DeviceMemoryUsage deviceMemoryUsage()const{return memory;}
    VkDevice device()const{return 1;}
};
struct VulkanMaterialWorldgen {
    bool autoReady=false; VulkanMaterialWorldgen()=default;explicit VulkanMaterialWorldgen(VulkanFrameRuntime&):autoReady(true){}
    enum class SnapshotPoll {Idle,Pending,Ready,Failed};
    SnapshotPoll next=SnapshotPoll::Idle;bool rejectStart=false;unsigned starts=0;
    bool start_overlay_snapshot(const Gpu_Overlay_Work& w){++starts;if(rejectStart||!w.valid_snapshot_input())return false;next=SnapshotPoll::Pending;return true;}
    unsigned baseStarts=0,certifiedStarts=0;bool rejectBase=false,rejectCertified=false;
    SnapshotPoll baseNext=SnapshotPoll::Idle;
    std::vector<Gpu_Certified_Base> certificates;
    bool start_base_certificate(const World_Generator&,int x,int z,const std::array<Gpu_Material_Column,1024>&,
      const std::vector<int>& ys,const Gpu_Base_Region& region,const Gpu_Cave_Dispatch::Packet* =nullptr){
        ++baseStarts;assert(!ys.empty()&&region.data.size()==Gpu_Base_Region::words(ys.size()));
        if(rejectBase)return false;
        certificates.clear();for(size_t i=0;i<ys.size();++i)certificates.push_back({97,uint32_t(i),x,ys[i],z});baseNext=autoReady?SnapshotPoll::Ready:SnapshotPoll::Pending;return true;
    }
    template<class... Args>bool start_base_certificate_async(Args&&... args){return start_base_certificate(std::forward<Args>(args)...);}
    SnapshotPoll poll_base_certificate(std::vector<Gpu_Certified_Base>& out,std::span<const std::vector<uint32_t>> = {}){
        auto s=baseNext;if(s==SnapshotPoll::Ready){out=certificates;baseNext=SnapshotPoll::Idle;}return s;
    }
    bool start_overlay_certified(const Gpu_Overlay_Work& w,const Gpu_Certified_Base& cert){
        ++certifiedStarts;assert(w.valid_certified_snapshot_input()&&std::find(certificates.begin(),certificates.end(),cert)!=certificates.end()&&w.level==cert.level);
        if(rejectCertified)return false;next=autoReady?SnapshotPoll::Ready:SnapshotPoll::Pending;return true;
    }
    bool available=true,disabled=false;
    bool overlaySnapshotAvailable()const{return available;}
    bool enabled()const{return !disabled;}
    void abandon()noexcept{disabled=true;}
    SnapshotPoll poll_overlay_snapshot(std::shared_ptr<OverlaySnapshot>& out){auto s=next;if(s==SnapshotPoll::Ready){out=std::make_shared<OverlaySnapshot>();next=SnapshotPoll::Idle;}return s;}
    bool village_overlay_preview_busy()const{return false;}
    SnapshotPoll poll_village_overlay_preview(std::shared_ptr<OverlaySnapshot>&,VulkanVillageOverlayRuntime::Certificate&){return SnapshotPoll::Idle;}
    bool village_batch_busy()const{return false;}
    VulkanVillageExecutionRuntime::Output village_batch_output()const{return {}; }
    SnapshotPoll poll_village_batch(VulkanVillageExecutionRuntime::Certificate&){return SnapshotPoll::Idle;}
    size_t village_tiles()const{return 0;}
    bool start_village_batch(std::span<const Gpu_Village_Sites::Cell>){return false;}
    bool start_village_overlay_preview(const std::shared_ptr<OverlaySnapshot>&,int32_t,int32_t,int32_t,
                                      const Gpu_Village_Parity_Reference::Reference*){return false;}
};
using VkCommandBuffer=unsigned;
struct VulkanChunkStreamGpu;
struct StreamBatch {const VulkanChunkStreamGpu* streamOwner=nullptr;uint64_t streamRecordSerial=0; struct Release {ChunkKey key;}; struct Upload {bool uploadVoxels; struct Packet {bool lightOnly;ChunkKey position;} packet;}; std::vector<Release> releases; std::vector<Upload> uploads;};
struct VulkanChunkStreamGpu {
    static constexpr uint32_t kFrameSlots=2;
    uint64_t serialFrame=0,allocatedBytes=0; uint32_t currentSlot=0;
    uint64_t voxelAllocatedBytes()const{return allocatedBytes;}
    StreamBatch frame(uint32_t slot){currentSlot=slot;if(captures[slot])fenced[slot]=true;return {this,++serialFrame};}
    bool currentStreamBatch(const StreamBatch& batch)const{return batch.streamOwner==this && batch.streamRecordSerial==serialFrame;}
    bool currentStreamFrame(VkCommandBuffer cmd,uint32_t slot,const StreamBatch& batch)const{
        return cmd==1&&slot==currentSlot&&batch.streamRecordSerial==serialFrame;
    }
    struct ResidentReadback {struct {ChunkKey key;} source; std::array<std::vector<uint32_t>,3> words;};
    mutable unsigned checks=0; unsigned validChecks=3;
    bool residentReadbackQuiescent(const ResidentReadback&)const{return ++checks<=validChecks;}
    struct OwnershipToken {const VulkanChunkStreamGpu* owner;ChunkKey key;uint64_t serial;bool operator==(const OwnershipToken&)const=default;};
    struct PromotionToken {OwnershipToken source;uint64_t cpuTicket;bool operator==(const PromotionToken&)const=default;};
    std::array<std::optional<PromotionToken>,2> captures{};
    std::array<bool,2> fenced{};
    bool rejectCapture=false;
    bool recordOwnedReadback(VkCommandBuffer cmd,uint32_t slot,PromotionToken token){
        if(rejectCapture||cmd!=1||slot!=currentSlot||captures[slot]||!active||*active!=token)return false;
        captures[slot]=token;fenced[slot]=false;return true;
    }
    std::optional<ResidentReadback> takeOwnedReadback(uint32_t slot,PromotionToken token){
        if(!fenced[slot]||captures[slot]!=token)return {};
        captures[slot].reset();fenced[slot]=false;
        ResidentReadback r;r.source.key=token.source.key;r.words={std::vector<uint32_t>{7},std::vector<uint32_t>{0},std::vector<uint32_t>{0xf1f1f1f1}};return r;
    }
    enum class OwnershipState {Queued,Resident,Promoting,Retiring};
    std::optional<OwnershipState> state;
    bool rejectBegin=false,rejectAdmission=false,throwAdmission=false;
    unsigned serial=0;
    std::optional<OwnershipToken> owned;
    std::shared_ptr<OverlaySnapshot> lease;LiveChunkPacket lastPacket{};
    std::optional<OwnershipToken> submitOwnedGpuSnapshot(LiveChunkPacket&& p){
        if(throwAdmission)throw std::runtime_error("admission");
        if(rejectAdmission||owned)return std::nullopt;
        lease=p.overlayReference.source.lock();lastPacket=std::move(p);
        state=OwnershipState::Queued;owned=OwnershipToken{this,lastPacket.position,++serial};return owned;
    }
    bool discardOwnedChunk(OwnershipToken t){
        if(!owned||*owned!=t||state==OwnershipState::Promoting||state==OwnershipState::Retiring)return false;
        state=OwnershipState::Retiring;return true;
    }
    struct Resident {uint32_t slot=0,generation=1;};
    struct Plan {std::optional<Resident> lookup(ChunkKey)const{return Resident{};}};
    Plan plan()const{return {};}
    void retireOwnedIdle(){state.reset();owned.reset();active.reset();lease.reset();for(auto& c:captures)c.reset();}
    void finishRetirement(){assert(state==OwnershipState::Retiring);owned.reset();state.reset();lease.reset();}
    std::optional<PromotionToken> active;
    std::optional<OwnershipState> ownershipState(OwnershipToken t)const{return owned && *owned==t?state:std::nullopt;}
    std::optional<PromotionToken> beginOwnedPromotion(OwnershipToken o,uint64_t ticket){
        if(rejectBegin)return std::nullopt;
        state=OwnershipState::Promoting;active=PromotionToken{o,ticket};return active;
    }
    bool cancelOwnedPromotion(PromotionToken t){
        if(!active||active->cpuTicket!=t.cpuTicket)return false;
        active.reset();state=OwnershipState::Resident;return true;
    }
    bool commitOwnedPromotion(PromotionToken t,const ResidentReadback& r,const std::function<bool()>& commit){
        if(!active||active->cpuTicket!=t.cpuTicket||r.source.key!=t.source.key||!commit())return false;
        active.reset();state=OwnershipState::Retiring;return true;
    }
};
}
'''
code=pre+cut((root/'src/world/storage/Region_File.cpp').read_text(),'bool Region_File::confirmed_absent','bool Region_File::read(')+cut((root/'src/world/storage/Chunk_IO.cpp').read_text(),'bool Chunk_IO::confirm_unsaved','void Chunk_IO::read_batch(')+cut(manager,'bool Chunk_Manager::promotion_reserved','void Chunk_Manager::collect_finished_chunks()')
main=r'''
#include "rendering/vulkan/streaming/OwnedChunkPromotion.h"
#include "rendering/vulkan/streaming/PreparedOwnedOverlayProducer.h"
#include "rendering/vulkan/streaming/OwnedColumnProducer.h"
#include "rendering/vulkan/streaming/OwnedChunkPromotionScheduler.h"
#include "rendering/vulkan/streaming/OwnedChunkPersistence.h"
#include "rendering/vulkan/streaming/OwnedWorldRuntime.h"
int main(int argc,char** argv){
    using namespace OptiCraft::Vulkan;
    assert(argc==2); World_Generator g,other;
    Chunk_Manager m,n;for(auto* q:{&m,&n}){q->m_world_generator=&g;q->m_promotion_storage_bound=true;q->m_world_file.path=argv[1];}
    auto region=Region_File::shared;const glm::ivec3 a{3,0,-2},b{4,1,-2},c{5,1,-2};
    const auto reserve=[&](auto p){return m.reserve_gpu_chunk_promotion(p,g.dim);};
    assert(!m.reserve_gpu_chunk_promotion(a,Dimension_Id::Overworld));
    assert(!reserve(glm::ivec3{INT32_MAX,0,0}));
    assert(!reserve(glm::ivec3{0,Config::world_max_chunk_y+1,0}));
    m.m_vulkan_primary=false;assert(!reserve(a));m.m_vulkan_primary=true;
    m.capture=true;assert(!reserve(a));m.capture=false;
    m.m_stop_workers=true;assert(!reserve(a));m.m_stop_workers=false;
    m.wanted=false;assert(!reserve(a));m.wanted=true;
    m.m_promotion_storage_bound=false;assert(!reserve(a));m.m_promotion_storage_bound=true;
    region->m_open=false;assert(!reserve(a));region->m_open=true;
    region->m_stream.setstate(std::ios::badbit);assert(!reserve(a));region->m_stream.clear();
    region->m_index.insert({a.x,a.y,a.z});assert(!reserve(a));region->m_index.clear();
    m.m_chunk_io->m_pending.insert({region.get(),{a.x,a.y,a.z}});assert(!reserve(a));m.m_chunk_io->m_pending.clear();
    auto legacy=m.m_world_file.get_legacy_chunk_path(a.x,a.y,a.z,"");{std::ofstream f(legacy);f<<"old";}
    assert(!reserve(a));std::filesystem::remove(legacy);
    m.m_requested_chunks.keys.insert(a);assert(!reserve(a));m.m_requested_chunks.keys.clear();
    const auto t=reserve(a),u=reserve(b);assert(t&&u&&t!=u&&!reserve(c)&&!reserve(a));
    assert(m.promotion_reserved(a)&&m.promotion_reserved(b)&&!m.promotion_reserved(c));
    assert(!n.cancel_gpu_chunk_promotion(t));auto foreign=n.reserve_gpu_chunk_promotion(a,g.dim);assert(foreign&&foreign!=t);assert(n.cancel_gpu_chunk_promotion(foreign));
    VulkanChunkStreamGpu stream;VulkanChunkStreamGpu::ResidentReadback r{{{1,a.x,a.y,a.z}},{{{123,456},{0},{789}}}};
    auto fresh=[&]{stream.checks=0;return prepareResidentChunkPromotion(stream,r,r.source.key,g);};
    auto p=fresh();assert(p);p->m_world_generator=&other;assert(!m.commit_gpu_chunk_promotion(t,std::move(p),[]{return true;}));
    auto wrong=fresh();wrong->x++;assert(!m.commit_gpu_chunk_promotion(t,std::move(wrong),[]{return true;}));
    auto bad=fresh();bad->modified=false;assert(!m.commit_gpu_chunk_promotion(t,std::move(bad),[]{return true;}));
    m.m_chunk_io->m_pending.insert({region.get(),{a.x,a.y,a.z}});assert(!m.commit_gpu_chunk_promotion(t,fresh(),[]{return true;}));m.m_chunk_io->m_pending.clear();
    m.m_requested_chunks.keys.insert(a);assert(!m.commit_gpu_chunk_promotion(t,fresh(),[]{return true;}));m.m_requested_chunks.keys.clear();
    m.wanted=false;assert(!m.commit_gpu_chunk_promotion(t,fresh(),[]{return true;}));m.wanted=true;
    stream.validChecks=2;stream.checks=0;assert(!commitResidentChunkPromotion(m,t,stream,r));
    assert(m.m_chunk_pool->in_use()==0&&m.registered==0&&m.promotion_reserved(a));
    // The third (post-allocation) validation is mandatory; the slot returns to the pool on failure.
    stream.validChecks=3;stream.checks=0;assert(commitResidentChunkPromotion(m,t,stream,r));
    assert(stream.checks==3&&m.m_chunk_pool->in_use()==1&&m.registered==1&&!m.promotion_reserved(a));
    auto& chunk=*m.loaded.at(a);assert(chunk.m_blocks==r.words[0]&&chunk.m_block_light==r.words[2]);
    assert(chunk.m_layer_block_count[3]==17&&chunk.m_column_top_opaque[4]==9&&chunk.modified&&chunk.dirty==1);
    assert(!reserve(a));assert(!m.cancel_gpu_chunk_promotion(t));stream.checks=0;assert(!commitResidentChunkPromotion(m,t,stream,r));
    r.source.key={1,b.x,b.y,b.z};stream.checks=0;assert(!commitResidentChunkPromotion(m,u,stream,r)); // pool exhausted
    assert(m.promotion_reserved(b)&&m.registered==1);m.loaded.clear();
    stream.checks=0;assert(commitResidentChunkPromotion(m,u,stream,r));assert(m.registered==2);
    const auto v=reserve(c);assert(v);m.m_load_backlog=false;m.m_column_backlog_generation=42;
    assert(m.cancel_gpu_chunk_promotion(v)&&m.m_load_backlog&&m.m_column_backlog_generation==0);
    const auto w=reserve(c);assert(w&&w!=v&&!m.cancel_gpu_chunk_promotion(v));m.cancel_all_gpu_promotions();assert(!m.promotion_reserved(c));
    // Stage63: CPU exclusion starts at admission and survives cancel/commit.
    m.loaded.clear();
    auto packet=[&]{return LiveChunkPacket{{1,c.x,c.y,c.z}};};
    stream.rejectAdmission=true;
    assert(!admitOwnedChunk(m,stream,packet())&&!m.cpu_generation_excluded(c));
    stream.rejectAdmission=false;stream.throwAdmission=true;
    try{admitOwnedChunk(m,stream,packet());assert(false);}catch(const std::runtime_error&){}
    assert(!m.cpu_generation_excluded(c));stream.throwAdmission=false;
    m.m_requested_chunks.keys.insert(c);assert(!admitOwnedChunk(m,stream,packet()));m.m_requested_chunks.keys.clear();
    region->m_index.insert({c.x,c.y,c.z});assert(!admitOwnedChunk(m,stream,packet()));region->m_index.clear();
    auto pending=m.claim_gpu_chunk(c,g.dim);assert(pending&&m.cpu_generation_excluded(c));
    assert(!m.reserve_gpu_chunk_promotion(c,g.dim,pending)&&!m.release_gpu_chunk_claim(c,pending));
    m.wanted=false;assert(!submitClaimedGpuChunk(m,stream,pending,packet()));m.wanted=true;
    assert(m.cpu_generation_excluded(c)&&m.cancel_gpu_chunk_claim(c,pending));
    pending=m.claim_gpu_chunk(c,g.dim);assert(pending);
    auto owner=submitClaimedGpuChunk(m,stream,pending,packet());assert(owner&&m.cpu_generation_excluded(c));
    assert(!m.cancel_gpu_chunk_claim(c,pending)&&!submitClaimedGpuChunk(m,stream,pending,packet()));
    assert(!admitOwnedChunk(m,stream,packet())&&!reserve(c));
    assert(!m.reserve_gpu_chunk_promotion(c,g.dim,owner->claim()+1));
    assert(!n.release_gpu_chunk_claim(c,owner->claim()));
    assert(!beginOwnedChunkPromotion(m,stream,*owner)&&!m.promotion_reserved(c));
    assert(!releaseRetiredGpuChunk(m,stream,*owner));
    VulkanChunkStreamGpu wrongStream;assert(!releaseRetiredGpuChunk(m,wrongStream,*owner));
    // Durable claims are not capped by the two promotion reservations.
    auto aa=m.claim_gpu_chunk(a,g.dim),bb=m.claim_gpu_chunk(b,g.dim);assert(aa&&bb);
    assert(m.cpu_generation_excluded(a)&&m.cpu_generation_excluded(b));
    assert(m.cancel_gpu_chunk_claim(a,aa)&&m.cancel_gpu_chunk_claim(b,bb));
    stream.state=VulkanChunkStreamGpu::OwnershipState::Resident;stream.rejectBegin=true;
    assert(!beginOwnedChunkPromotion(m,stream,*owner)&&!m.promotion_reserved(c)&&m.cpu_generation_excluded(c));
    stream.rejectBegin=false;auto promotion=beginOwnedChunkPromotion(m,stream,*owner);
    assert(promotion&&m.promotion_reserved(c)&&!m.release_gpu_chunk_claim(c,owner->claim()));
    assert(cancelOwnedChunkPromotion(m,stream,*owner,*promotion)&&!m.promotion_reserved(c)&&m.cpu_generation_excluded(c));
    assert(!cancelOwnedChunkPromotion(m,stream,*owner,*promotion));
    auto canceled=beginOwnedChunkPromotion(m,stream,*owner);assert(canceled);
    m.cancel_all_gpu_promotions();assert(m.cpu_generation_excluded(c));
    assert(cancelOwnedChunkPromotion(m,stream,*owner,*canceled));
    auto next=beginOwnedChunkPromotion(m,stream,*owner);assert(next&&next->cpuTicket!=promotion->cpuTicket);
    r.source.key=owner->owner().key;stream.checks=0;stream.validChecks=2;
    assert(!commitOwnedChunkPromotion(m,stream,*owner,*next,r)&&m.promotion_reserved(c));
    stream.checks=0;stream.validChecks=3;
    assert(commitOwnedChunkPromotion(m,stream,*owner,*next,r)&&!m.promotion_reserved(c)&&m.loaded.count(c));
    assert(stream.state==VulkanChunkStreamGpu::OwnershipState::Retiring&&m.cpu_generation_excluded(c));
    assert(!releaseRetiredGpuChunk(m,stream,*owner));
    stream.finishRetirement();assert(releaseRetiredGpuChunk(m,stream,*owner)&&!m.cpu_generation_excluded(c));
    assert(!releaseRetiredGpuChunk(m,stream,*owner));
    m.loaded.clear();auto replacement=admitOwnedChunk(m,stream,packet());assert(replacement);
    assert(!releaseRetiredGpuChunk(m,stream,*owner));
    assert(discardClaimedGpuChunk(m,stream,*replacement));assert(!releaseRetiredGpuChunk(m,stream,*replacement));
    stream.finishRetirement();m.m_load_backlog=false;m.m_column_backlog_generation=42;
    assert(releaseRetiredGpuChunk(m,stream,*replacement)&&!m.cpu_generation_excluded(c));
    assert(m.m_load_backlog&&m.m_column_backlog_generation==0);
    // Stage73: owner-thread lifecycle with actual manager reservation/commit functions.
    {
        using Scheduler=OwnedChunkPromotionScheduler;
        struct LightGate {bool ready=true;bool recordedCurrent(const VulkanChunkStreamGpu&,const StreamBatch&,ChunkKey)const{return ready;}} block,sky;
        Chunk_Manager pm;pm.m_world_generator=&g;pm.m_promotion_storage_bound=true;pm.m_world_file.path=argv[1];
        VulkanChunkStreamGpu ps;ps.validChecks=10000;
        auto owned=admitOwnedChunk(pm,ps,packet());assert(owned);
        ps.state=VulkanChunkStreamGpu::OwnershipState::Resident;
        Scheduler scheduler(pm,ps);std::array list{*owned};
        Gpu_World_Streaming::Window near{0,1,0,20,4,6},far{-20,1,0,20,4,6};
        assert(Scheduler::wanted(near,1,owned->owner().key));
        assert(!Scheduler::wanted(far,1,owned->owner().key));
        assert(!Scheduler::wanted(near,0,owned->owner().key));
        assert(!Scheduler::wanted({INT32_MIN,1,0,20,4,6},1,owned->owner().key));
        auto run=[&](uint32_t slot,const auto& w,bool admit=true){return scheduler.pump(1,slot,ps.frame(slot),w,1,list,block,sky,admit);};
        assert(!run(0,far).recorded);sky.ready=false;assert(!run(0,near).recorded);sky.ready=true;
        block.ready=false;assert(!run(0,near).recorded);block.ready=true;
        ps.rejectCapture=true;auto failed=run(0,near);assert(failed.canceled==1&&!scheduler.activeCount()&&pm.cpu_generation_excluded(c));ps.rejectCapture=false;
        auto started=run(0,near);assert(started.recorded&&scheduler.activeCount()==1&&pm.promotion_reserved(c));
        assert(!scheduler.pump(1,0,{&ps,ps.serialFrame},near,1,list,block,sky).accepted);
        assert(!run(1,near).committed&&scheduler.activeCount()==1);
        sky.ready=false;auto canceled=run(1,near);assert(canceled.canceled==1&&scheduler.activeCount()==1&&!pm.promotion_reserved(c)&&pm.cpu_generation_excluded(c));
        sky.ready=true;assert(!run(1,near).recorded); // old slot still draining
        auto drain=run(0,near,false);assert(!drain.committed&&!scheduler.activeCount());
        assert(run(1,near).recorded);assert(run(0,far).canceled==1);
        assert(!run(1,far).committed&&!scheduler.activeCount());
        assert(run(0,near).recorded);pm.wanted=false;auto refused=run(0,near);assert(refused.canceled==1&&!refused.committed&&!scheduler.activeCount());pm.wanted=true;
        sky.ready=false;block.ready=false;
        assert(scheduler.pump(1,1,ps.frame(1),near,1,list,block,sky,true,true).recorded);
        assert(!scheduler.pump(1,0,ps.frame(0),near,1,list,block,sky,true,true).committed);
        auto commit=scheduler.pump(1,1,ps.frame(1),near,1,list,block,sky,false,true);assert(commit.committed&&scheduler.activeCount()==1&&pm.loaded.count(c)&&pm.cpu_generation_excluded(c));
        assert(pm.loaded.at(c)->m_block_light==std::vector<uint32_t>{0xf0f0f0});
        assert(!run(0,near).released[1]);ps.finishRetirement();auto retired=run(0,near);
        assert(retired.released[1]&&retired.released[1]->claim()==owned->claim()&&!scheduler.activeCount()&&!pm.cpu_generation_excluded(c));
        std::cout<<"Stage73 distance, readiness, fence, cancel/drain, refused commit, retire acknowledgement PASS\n";
    }
    {
        Chunk_Manager pm;pm.m_world_generator=&g;pm.m_promotion_storage_bound=true;pm.m_world_file.path=argv[1];
        VulkanChunkStreamGpu ps;ps.validChecks=100000;
        auto owned=admitOwnedChunk(pm,ps,packet());assert(owned);ps.state=VulkanChunkStreamGpu::OwnershipState::Resident;
        auto region=Region_File::shared;region->failWrite=true;region->writes=0;
        assert(pm.gpu_chunk_persistence_region(c,g.dim,owned->claim())==region);
        assert(!pm.gpu_chunk_persistence_region(c,g.dim,owned->claim()+1));
        OwnedChunkPersistence persistence(pm,ps);std::array list{*owned};
        auto run=[&](uint32_t slot,bool admit=true){return persistence.pump(1,slot,ps.frame(slot),list,admit);};
        ps.rejectCapture=true;assert(!run(0).recorded&&!persistence.activeCount());ps.rejectCapture=false;
        assert(run(0).recorded&&persistence.activeCount()==1&&pm.cpu_generation_excluded(c));
        assert(!persistence.pump(1,0,{&ps,ps.serialFrame},list).accepted);
        assert(!run(1,false).saved&&region->writes==0);run(0,false);
        bool failed=false;
        for(int i=0;i<2000&&!failed;++i){auto r=run(i%2,false);failed=r.failed!=0;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        assert(failed&&pm.cpu_generation_excluded(c)&&ps.state==VulkanChunkStreamGpu::OwnershipState::Promoting);
        region->failWrite=false;bool saved=false;
        for(int i=0;i<2000&&!saved;++i){auto r=run(i%2,false);saved=r.saved!=0;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        assert(saved&&region->writes>=2&&pm.cpu_generation_excluded(c)&&ps.state==VulkanChunkStreamGpu::OwnershipState::Retiring);
        assert(!run(0,false).released[0]);ps.finishRetirement();auto r=run(1,false);
        assert(r.released[0]&&!persistence.activeCount()&&!pm.cpu_generation_excluded(c));
        assert(!pm.claim_gpu_chunk(c,g.dim));
        {std::lock_guard lock(region->m_mutex);region->m_index.erase({c.x,c.y,c.z});}
        std::cout<<"Stage74 persistence failure/retry, fenced capture, pin and retirement PASS\n";
    }
    // Stage127: actual coordinator and preparation worker; Vulkan and light API mocked.
    {
        Chunk_Manager pm;pm.m_world_generator=&g;pm.m_promotion_storage_bound=true;pm.m_world_file.path=argv[1];
        VulkanChunkStreamGpu ps;ps.validChecks=100000;VulkanFrameRuntime runtime;
        struct Gate {bool recordedCurrent(const VulkanChunkStreamGpu&,const StreamBatch&,ChunkKey)const{return false;}} block;
        assert(OwnedWorldRuntime::reservedCapacity(63)==0);
        assert(OwnedWorldRuntime::reservedCapacity(512)==128);
        assert(OwnedWorldRuntime::reservedCapacity(4096)==1024);
        OwnedWorldRuntime coordinator(pm,ps,runtime,64,8ull<<20);
        assert(coordinator.capacity()==64);
        // Shared voxel allocation belongs to both CPU mirrors and GPU-owned
        // chunks; only global device-memory admission may reject for it.
        ps.allocatedBytes=8ull<<20;
        Gpu_World_Streaming::Budget rejected;
        runtime.memory.count=1;runtime.memory.heaps[0]={7ull<<20,8ull<<20,7ull<<20,true};
        pm.offer_gpu_generation({11,0,0},rejected);
        assert(!rejected.admissions && coordinator.pressure() && !pm.cpu_generation_excluded({11,0,0}));
        ps.allocatedBytes=0;
        runtime.memory.heaps[0]={1ull<<20,8ull<<20,1ull<<20,true};
        glm::ivec3 pos{10,0,0};Gpu_World_Streaming::Budget b;
        pm.offer_gpu_generation(pos,b);assert(b.admissions==1&&pm.cpu_generation_excluded(pos)&&!coordinator.pressure());
        for(unsigned i=0;i<10;++i){coordinator.pumpPreparation(false);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        assert(!coordinator.count() && coordinator.generationPending()==1);
        for(unsigned i=0;i<2000&&!coordinator.count();++i){coordinator.pumpPreparation();std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        assert(coordinator.count()==1&&ps.owned&&pm.cpu_generation_excluded(pos));
        ps.state=VulkanChunkStreamGpu::OwnershipState::Resident;
        pm.m_player_chunk.x=5; // move into CPU guard ring while exact light unavailable
        assert(coordinator.needsTransfers());
        for(auto slot:{0u,1u,0u}){auto batch=ps.frame(slot);coordinator.observe(batch);coordinator.pumpOwnership(1,slot,batch,block,slot==0 && !ps.captures[0]);}
        assert(pm.loaded.count(pos)&&ps.state==VulkanChunkStreamGpu::OwnershipState::Retiring);
        ps.finishRetirement();auto batch=ps.frame(1);coordinator.observe(batch);coordinator.pumpOwnership(1,1,batch,block);
        assert(!coordinator.count()&&!pm.cpu_generation_excluded(pos));
        // Close with a new unbound preparation and check callback/claim teardown.
        b={};pm.offer_gpu_generation({15,0,0},b);assert(b.admissions==1);
        coordinator.closeIdle();assert(pm.m_gpu_chunk_claims.empty()&&!pm.m_gpu_generation_producer);
        std::cout<<"Stage128 owner coordinator: byte pressure/recovery, paused admission, preparation, publication, budgeted promotion completion, retirement and shutdown PASS\n";
    }
    // Stage64: actual policy and admission gate before the ordinary CPU batch.
    using namespace Gpu_World_Streaming;
    assert(!candidate({0,0,0,20,4,6},7,0,0));
    assert(candidate({0,0,0,20,4,6},8,0,0));
    assert(candidate({0,0,0,20,4,6},-20,4,20));
    assert(!candidate({0,0,0,20,4,6},21,0,0));
    assert(!candidate({0,0,0,48,12,6},30,1,0));
    assert(candidate({0,0,0,48,12,6},30,0,0));
    assert(!candidate({INT32_MIN,0,0,48,12,6},INT32_MAX,0,0));
    assert(!candidate({0,0,0,5,4,6},5,0,0));
    std::vector<Chunk_Manager::Gpu_Generation_Request> offers;
    m.set_gpu_generation_producer(6,[&](const auto& req){
        assert(m.gpu_chunk_claim_current(req.position,req.claim));
        assert(m.cpu_generation_excluded(req.position)&&req.generation==m.m_generation_id&&req.dimension==g.dim);
        offers.push_back(req);return req.position.z==1;
    });
    Budget budget;
    m.offer_gpu_generation({7,0,0},budget);assert(!budget.checks&&offers.empty());
    m.m_column_backlog_generation=42;m.m_load_backlog=false;
    m.offer_gpu_generation({8,0,0},budget);
    assert(offers.size()==1&&!m.cpu_generation_excluded({8,0,0})&&m.m_column_backlog_generation==42&&!m.m_load_backlog);
    region->m_index.insert({9,0,0});m.offer_gpu_generation({9,0,0},budget);region->m_index.clear();
    assert(offers.size()==1&&budget.checks==2);
    m.m_requested_chunks.keys.insert({10,0,0});m.offer_gpu_generation({10,0,0},budget);m.m_requested_chunks.keys.clear();
    assert(offers.size()==1&&budget.checks==3);
    m.offer_gpu_generation({8,0,1},budget);m.offer_gpu_generation({9,0,1},budget);
    assert(budget.admissions==2&&offers.size()==3&&m.cpu_generation_excluded({8,0,1}));
    m.offer_gpu_generation({10,0,1},budget);assert(offers.size()==4&&budget.admissions==3);
    // A pending source that enters the CPU ring cannot bind, even before pruning.
    const auto bound=offers.back();assert(m.bind_gpu_chunk_claim(bound.position,bound.dimension,bound.claim));
    m.m_player_chunk.x=2;
    const auto pendingOffer=offers[1];assert(!m.bind_gpu_chunk_claim(pendingOffer.position,pendingOffer.dimension,pendingOffer.claim));
    m.prune_gpu_generation_claims();assert(!m.gpu_chunk_claim_current(pendingOffer.position,pendingOffer.claim));
    assert(m.gpu_chunk_claim_current(bound.position,bound.claim));
    m.m_player_chunk.x=0;
    m.set_gpu_generation_producer(6,{}); // detach preserves bound claims only
    assert(m.cpu_generation_excluded(bound.position));
    assert(m.release_gpu_chunk_claim(bound.position,bound.claim));
    offers.clear();budget={};m.offer_gpu_generation({8,0,1},budget);assert(!budget.checks);
    m.set_gpu_generation_producer(6,[&](const auto& req)->bool{offers.push_back(req);throw std::runtime_error("queue full");});
    for(int x=8;x<=20;++x)m.offer_gpu_generation({x,0,0},budget);
    for(int z=1;z<=10;++z)m.offer_gpu_generation({8,0,z},budget);
    assert(budget.checks==Budget::max_checks&&!budget.admissions&&
           offers.size()==Budget::max_checks&&m.m_gpu_chunk_claims.empty());
    for(const auto& req:offers) assert(!m.bind_gpu_chunk_claim(req.position,req.dimension,req.claim));
    budget={};m.m_vulkan_primary=false;m.offer_gpu_generation({8,0,0},budget);m.m_vulkan_primary=true;
    assert(!budget.checks);
    budget={};m.set_gpu_generation_producer(6,[&](const auto& req){offers.push_back(req);return true;});
    m.offer_gpu_generation({8,0,0},budget);const auto detached=offers.back();
    m.set_gpu_generation_producer(6,{});assert(!m.gpu_chunk_claim_current(detached.position,detached.claim));
    std::cout<<"Stage64: CPU guard ring, tapered window, claims before producer, refusal/exception fallback, limits and detach PASS\n";
    // Stage210: GPU admission progresses independently from a saturated CPU
    // request queue, and never procedurally replaces a saved far chunk.
    {
        Chunk_Manager gpu;
        gpu.m_world_generator=&g;
        gpu.m_world_file.path=argv[1];
        gpu.m_promotion_storage_bound=true;
        // Simulate an already-full CPU worker queue. No CPU backlog drain
        // is necessary before GPU requests can be enqueued.
        for(int x=0;x<128;++x)gpu.m_requested_chunks.keys.insert({x,0,0});
        gpu.m_gpu_visual_backlog={{8,0,1},{9,0,1},{10,0,1}};
        std::vector<Chunk_Manager::Gpu_Generation_Request> received;
        gpu.set_gpu_generation_producer(6,[&](const auto& r){received.push_back(r);return true;});
        region->m_index.insert({9,0,1});
        gpu.pump_gpu_visual_streaming();
        assert(received.size()==2);
        assert(received[0].position==glm::ivec3(8,0,1));
        assert(received[1].position==glm::ivec3(10,0,1));
        assert(!gpu.cpu_generation_excluded({9,0,1}));
        assert(gpu.cpu_generation_excluded({8,0,1}));
        assert(gpu.cpu_generation_excluded({10,0,1}));
        region->m_index.erase({9,0,1});
        // When the preparation queue refuses a job it stays at the same
        // cursor and is retried later instead of falling back to CPU.
        gpu.set_gpu_generation_producer(6,[&](const auto&){return false;});
        gpu.m_gpu_visual_backlog={{11,0,1}};
        gpu.m_gpu_visual_cursor=0;
        gpu.m_next_gpu_visual_retry={};
        gpu.pump_gpu_visual_streaming();
        assert(gpu.m_gpu_visual_cursor==0 && !gpu.cpu_generation_excluded({11,0,1}));
        assert(gpu.m_next_gpu_visual_retry>std::chrono::steady_clock::now());
        gpu.set_gpu_generation_producer(6,{});
        std::cout<<"Stage210: independent GPU admission, saved chunk protection, bounded retry PASS\n";
    }
    // Stage65: bind the asynchronous snapshot producer to the original claim.
    VulkanMaterialWorldgen backend;PreparedOwnedOverlayProducer producer(m,stream,backend);
    using P=PreparedOwnedOverlayProducer::Poll;
    using S=VulkanMaterialWorldgen::SnapshotPoll;
    Gpu_Overlay_Work work;std::vector<uint32_t> ids(16384,5);assert(work.prepare_snapshot(0,ids,{}));
    std::optional<ClaimedGpuChunk> published;
    const glm::ivec3 far{10,0,1};
    auto request=[&]{auto claim=m.claim_gpu_chunk(far,g.dim);assert(claim);return Chunk_Manager::Gpu_Generation_Request{far,g.dim,claim,m.m_generation_id};};
    auto req=request();assert(producer.poll(published)==P::Idle);
    assert(!producer.start(req,work,{})&&!m.cpu_generation_excluded(far));
    req=request();backend.rejectStart=true;assert(!producer.start(req,work,{0})&&!m.cpu_generation_excluded(far));backend.rejectStart=false;
    req=request();assert(producer.start(req,work,{0xf0f0f0f0u},123)&&producer.busy());
    assert(!producer.start(req,work,{0}));assert(producer.poll(published)==P::Pending&&!published);
    backend.next=S::Ready;assert(producer.poll(published)==P::Published&&published&&!producer.busy());
    assert(stream.lease&&stream.lease->ticket==42&&stream.lastPacket.chunkInstance==req.claim&&stream.lastPacket.priority==123);
    assert(stream.lastPacket.lightWords==std::vector<uint32_t>{0xf0f0f0f0u}&&stream.lastPacket.meshKinds==3);
    assert(published->claim()==req.claim&&claimedPosition(*published)==far&&m.cpu_generation_excluded(far));
    assert(discardClaimedGpuChunk(m,stream,*published));stream.finishRetirement();assert(releaseRetiredGpuChunk(m,stream,*published));published.reset();
    req=request();assert(producer.start(req,work,{0}));producer.cancel();assert(!m.cpu_generation_excluded(far)&&producer.busy());
    auto newer=request();assert(!producer.start(newer,work,{0}));backend.next=S::Ready;
    assert(producer.poll(published)==P::Rejected&&!published&&m.gpu_chunk_claim_current(far,newer.claim));
    assert(producer.start(newer,work,{0}));backend.next=S::Failed;assert(producer.poll(published)==P::Failed&&!m.cpu_generation_excluded(far));
    req=request();assert(producer.start(req,work,{0}));stream.rejectAdmission=true;backend.next=S::Ready;
    assert(producer.poll(published)==P::Rejected&&!m.cpu_generation_excluded(far));stream.rejectAdmission=false;
    req=request();assert(producer.start(req,work,{0}));m.wanted=false;backend.next=S::Ready;
    assert(producer.poll(published)==P::Rejected&&!m.cpu_generation_excluded(far));m.wanted=true;
    req=request();assert(producer.start(req,work,{0}));stream.throwAdmission=true;backend.next=S::Ready;
    try{producer.poll(published);assert(false);}catch(const std::runtime_error&){}
    assert(!m.cpu_generation_excluded(far)&&!producer.busy());stream.throwAdmission=false;
    std::cout<<"Stage65: prepared snapshot producer, claim identity, cancellation/drain, admission and fence failure PASS\n";
    // Stage67: two fences, one claim; no base array in certified Overlay work.
    Gpu_Base_Region baseRegion;baseRegion.reset(1,63,7);
    std::array<Gpu_Material_Column,1024> columns{};
    for(auto& col:columns)col.padding=Gpu_Base_Region::enabled;
    Gpu_Overlay_Work certified;const std::array<uint32_t,2> ops{5,0x80000003u};
    assert(certified.prepare_certified_snapshot(0,ops)&&certified.base.empty());
    const std::array<uint32_t,1> badOp{0xffffu};
    assert(!certified.prepare_certified_snapshot(0,badOp)&&certified.packet.commands.size()==2);
    auto startCert=[&](const auto& r){return producer.start_certified(r,g,columns,baseRegion,certified,{0xababababu},456);};
    req=request();assert(!producer.start_certified(req,other,columns,baseRegion,certified,{0})&&!m.cpu_generation_excluded(far));
    req=request();assert(!producer.start_certified(req,g,columns,baseRegion,work,{0})&&!m.cpu_generation_excluded(far));
    req=request();backend.rejectBase=true;assert(!startCert(req)&&!m.cpu_generation_excluded(far));backend.rejectBase=false;
    req=request();assert(startCert(req)&&producer.busy());
    assert(!producer.start(req,work,{0})&&producer.poll(published)==P::Pending);
    backend.baseNext=S::Ready;assert(producer.poll(published)==P::Pending&&!published&&backend.certifiedStarts==1);
    assert(m.cpu_generation_excluded(far)&&producer.poll(published)==P::Pending);
    backend.next=S::Ready;assert(producer.poll(published)==P::Published&&published&&!producer.busy());
    assert(published->claim()==req.claim&&claimedPosition(*published)==far&&stream.lastPacket.priority==456);
    assert(stream.lastPacket.lightWords==std::vector<uint32_t>{0xababababu});
    assert(discardClaimedGpuChunk(m,stream,*published));stream.finishRetirement();assert(releaseRetiredGpuChunk(m,stream,*published));published.reset();
    // Missing, wrong-level, wrong-coordinate, zero-ticket and duplicate certificates.
    for(int failure=0;failure<5;++failure){
        req=request();assert(startCert(req));
        if(failure==0)backend.certificates.clear();
        if(failure==1)backend.certificates[0].level=1;
        if(failure==2)++backend.certificates[0].z;
        if(failure==3)backend.certificates[0].ticket=0;
        if(failure==4)backend.certificates.push_back(backend.certificates.front());
        backend.baseNext=S::Ready;assert(producer.poll(published)==P::Rejected&&!m.cpu_generation_excluded(far)&&!producer.busy());
    }
    assert(backend.certifiedStarts==1);
    req=request();assert(startCert(req));producer.cancel();newer=request();
    assert(!startCert(newer)&&producer.poll(published)==P::Pending);
    backend.baseNext=S::Ready;assert(producer.poll(published)==P::Rejected&&m.gpu_chunk_claim_current(far,newer.claim));
    assert(backend.certifiedStarts==1&&startCert(newer));backend.baseNext=S::Failed;
    assert(producer.poll(published)==P::Failed&&!m.cpu_generation_excluded(far));
    req=request();assert(startCert(req));backend.baseNext=S::Ready;backend.rejectCertified=true;
    assert(producer.poll(published)==P::Failed&&!m.cpu_generation_excluded(far));backend.rejectCertified=false;
    req=request();assert(startCert(req));backend.baseNext=S::Ready;assert(producer.poll(published)==P::Pending);
    producer.cancel();newer=request();backend.next=S::Ready;
    assert(producer.poll(published)==P::Rejected&&m.gpu_chunk_claim_current(far,newer.claim));
    assert(m.cancel_gpu_chunk_claim(far,newer.claim));
    req=request();assert(startCert(req));backend.baseNext=S::Ready;assert(producer.poll(published)==P::Pending);
    backend.next=S::Failed;assert(producer.poll(published)==P::Failed&&!m.cpu_generation_excluded(far));
    req=request();assert(startCert(req));backend.baseNext=S::Ready;assert(producer.poll(published)==P::Pending);
    stream.rejectAdmission=true;backend.next=S::Ready;
    assert(producer.poll(published)==P::Rejected&&!m.cpu_generation_excluded(far));stream.rejectAdmission=false;
    req=request();assert(startCert(req));m.m_world_generator=&other;backend.baseNext=S::Ready;
    assert(producer.poll(published)==P::Rejected&&!m.cpu_generation_excluded(far));m.m_world_generator=&g;
    std::cout<<"Stage67: single-claim certified base/Overlay, two fences, cancellation, malformed certificates and CPU fallback PASS\n";
    // Stage68 prepared inputs bind exact coordinates and immutable configuration.
    auto prepared=g.input(far.x,far.y,far.z);
    req=request();assert(!producer.start_prepared(req,g.input(far.x+1,far.y,far.z),{0})&&!m.cpu_generation_excluded(far));
    req=request();assert(!producer.start_prepared(req,other.input(far.x,far.y,far.z),{0})&&!m.cpu_generation_excluded(far));
    req=request();++g.epoch;assert(!producer.start_prepared(req,std::move(prepared),{0})&&!m.cpu_generation_excluded(far));
    prepared=g.input(far.x,far.y,far.z);
    req=request();assert(producer.start_prepared(req,std::move(prepared),{0}));++g.epoch;backend.baseNext=S::Ready;
    assert(producer.poll(published)==P::Rejected&&!m.cpu_generation_excluded(far));
    prepared=g.input(far.x,far.y,far.z);
    req=request();assert(producer.start_prepared(req,std::move(prepared),{0}));backend.baseNext=S::Ready;assert(producer.poll(published)==P::Pending);
    ++g.epoch;backend.next=S::Ready;assert(producer.poll(published)==P::Rejected&&!m.cpu_generation_excluded(far));
    req=request();assert(producer.start_prepared(req,g.input(far.x,far.y,far.z),{0},12));backend.baseNext=S::Ready;
    assert(producer.poll(published)==P::Pending);backend.next=S::Ready;assert(producer.poll(published)==P::Published&&published);
    assert(stream.lastPacket.priority==12&&published->claim()==req.claim);
    assert(discardClaimedGpuChunk(m,stream,*published));stream.finishRetirement();assert(releaseRetiredGpuChunk(m,stream,*published));published.reset();
    std::cout<<"Stage68: prepared coordinate/configuration identity at start and both fences PASS\n";
    req=request();assert(producer.start_prepared_gpu_lighting(req,g.input(far.x,far.y,far.z),33));
    backend.baseNext=S::Ready;assert(producer.poll(published)==P::Pending);
    backend.next=S::Ready;assert(producer.poll(published)==P::Published&&published);
    assert(stream.lastPacket.gpuBlockLightOwned&&stream.lastPacket.lightOwnershipRevision==1&&stream.lastPacket.lightWords==std::vector<uint32_t>{0});
    assert(discardClaimedGpuChunk(m,stream,*published));stream.finishRetirement();assert(releaseRetiredGpuChunk(m,stream,*published));
    req=request();assert(producer.start_prepared(req,g.input(far.x,far.y,far.z),{7}));backend.baseNext=S::Ready;
    assert(producer.poll(published)==P::Pending&&producer.busy());published.reset();
    assert(producer.poll(published)==P::Pending);backend.next=S::Ready;assert(producer.poll(published)==P::Published&&published);
    assert(!stream.lastPacket.gpuBlockLightOwned&&stream.lastPacket.lightOwnershipRevision==0&&stream.lastPacket.lightWords==std::vector<uint32_t>{7});
    assert(discardClaimedGpuChunk(m,stream,*published));stream.finishRetirement();assert(releaseRetiredGpuChunk(m,stream,*published));published.reset();
    std::cout<<"Stage81: provisional GPU lighting ownership and retained output guard PASS\n";

    VulkanMaterialWorldgen multi;OwnedColumnProducer columnsProducer(m,stream,multi);
    using CP=OwnedColumnProducer::Poll;
    using R=Chunk_Manager::Gpu_Generation_Request;
    struct Entry{R request;std::unique_ptr<Gpu_Owned_Worldgen_Input> input;};
    auto makeColumn=[&]{std::vector<Entry> out;for(int y:{0,1,2}){glm::ivec3 pos{10,y,1};auto claim=m.claim_gpu_chunk(pos,g.dim);assert(claim);out.push_back({{pos,g.dim,claim,m.m_generation_id},std::make_unique<Gpu_Owned_Worldgen_Input>(g.input(pos.x,y,pos.z))});}return out;};
    auto retire=[&]{assert(published);assert(discardClaimedGpuChunk(m,stream,*published));stream.finishRetirement();assert(releaseRetiredGpuChunk(m,stream,*published));published.reset();};
    auto entries=makeColumn();auto r0=entries[0].request,r1=entries[1].request,r2=entries[2].request;
    assert(columnsProducer.start_prepared(entries,909)&&entries.empty()&&multi.baseStarts==1);
    assert(columnsProducer.poll(published)==CP::Pending);multi.certificates.erase(multi.certificates.begin()+1);multi.baseNext=S::Ready;
    multi.available=false;assert(columnsProducer.poll(published)==CP::Backpressure&&multi.certifiedStarts==0);
    multi.available=true;assert(columnsProducer.poll(published)==CP::Pending&&multi.certifiedStarts==1);
    multi.next=S::Ready;assert(columnsProducer.poll(published)==CP::Published&&published->claim()==r0.claim);
    assert(stream.lastPacket.priority==909&&stream.lastPacket.gpuBlockLightOwned&&stream.lastPacket.lightWords==std::vector<uint32_t>{0});
    assert(columnsProducer.poll(published)==CP::Backpressure);retire();
    assert(columnsProducer.poll(published)==CP::Pending&&multi.certifiedStarts==2&&!m.gpu_chunk_claim_current(r1.position,r1.claim));
    multi.next=S::Ready;assert(columnsProducer.poll(published)==CP::Published&&published->claim()==r2.claim);retire();
    assert(columnsProducer.poll(published)==CP::Finished&&!columnsProducer.busy()&&multi.baseStarts==1);
    entries=makeColumn();r0=entries[0].request;r1=entries[1].request;r2=entries[2].request;
    assert(columnsProducer.start_prepared(entries));multi.baseNext=S::Ready;
    assert(columnsProducer.poll(published)==CP::Pending);assert(columnsProducer.cancel(r0.claim));
    auto replacementClaim=m.claim_gpu_chunk(r0.position,g.dim);assert(replacementClaim);
    multi.next=S::Ready;assert(columnsProducer.poll(published)==CP::Rejected&&m.gpu_chunk_claim_current(r0.position,replacementClaim));
    assert(m.cancel_gpu_chunk_claim(r0.position,replacementClaim));
    multi.rejectCertified=true;assert(columnsProducer.poll(published)==CP::Rejected&&!m.gpu_chunk_claim_current(r1.position,r1.claim));multi.rejectCertified=false;
    assert(columnsProducer.poll(published)==CP::Pending);multi.next=S::Ready;assert(columnsProducer.poll(published)==CP::Published&&published->claim()==r2.claim);retire();
    assert(columnsProducer.poll(published)==CP::Finished);
    entries=makeColumn();assert(columnsProducer.start_prepared(entries));columnsProducer.cancel();multi.baseNext=S::Ready;
    assert(columnsProducer.poll(published)==CP::Finished&&!published&&m.m_gpu_chunk_claims.empty());
    entries=makeColumn();assert(columnsProducer.start_prepared(entries));multi.baseNext=S::Ready;multi.certificates[0].ticket=0;
    assert(columnsProducer.poll(published)==CP::Rejected&&m.m_gpu_chunk_claims.empty());
    entries=makeColumn();assert(columnsProducer.start_prepared(entries));multi.baseNext=S::Ready;assert(columnsProducer.poll(published)==CP::Pending);multi.next=S::Failed;
    assert(columnsProducer.poll(published)==CP::Failed&&multi.disabled&&!columnsProducer.busy()&&m.m_gpu_chunk_claims.empty());
    std::cout<<"Stage87-89: retained column base, sparse certificates, lease backpressure, cancellation and publication PASS\n";
    // Bounded registry; fill it using never-saved coordinates. No CPU slots allocated.
    std::vector<std::pair<glm::ivec3,uint64_t>> claims;
    for(size_t i=0;i<m.k_max_gpu_chunk_claims;++i){glm::ivec3 p{int(i)+100,0,0};auto t=m.claim_gpu_chunk(p,g.dim);assert(t);claims.emplace_back(p,t);}
    assert(!m.claim_gpu_chunk({9999,0,0},g.dim));
    for(auto [p,t]:claims)assert(m.cancel_gpu_chunk_claim(p,t));
    assert(m.m_gpu_chunk_claims.empty());
    m.m_promotion_tracking_safe=false;assert(!reserve(c)&&!m.claim_gpu_chunk(c,g.dim));
    m.m_promotion_tracking_safe=true;
    m.s_promotion_ticket.store(UINT64_MAX-1);
    auto finalClaim=m.claim_gpu_chunk(c,g.dim);assert(finalClaim==UINT64_MAX);
    assert(m.cancel_gpu_chunk_claim(c,finalClaim));
    assert(!reserve(c)&&!m.claim_gpu_chunk(c,g.dim));
    // Stage 200: the verified private village payload is reconstructed from
    // the TARGET proof, never silently from the old resident source.
    OptiCraft::Vulkan::OverlaySnapshot srcVillage, dstVillage;
    srcVillage.ticket=42;srcVillage.villagePreviewOnly=false;
    srcVillage.villageChunk={2,0,2};srcVillage.villageWorldEpoch=47;
    dstVillage.ticket=43;dstVillage.villagePreviewOnly=true;
    dstVillage.villageChunk={2,0,2};dstVillage.villageWorldEpoch=47;
    dstVillage.villageReadbackProof=std::make_shared<OptiCraft::Vulkan::MockVillageReadbackProof>();
    dstVillage.villageReadbackProof->packed[0]=0x00070007u;
    const OptiCraft::Vulkan::ChunkKey villageKey{int32_t(g.dim),2,0,2};
    auto villagePrepared=OptiCraft::Vulkan::prepareCertifiedVillageChunk(srcVillage,dstVillage,villageKey,g);
    assert(villagePrepared && villagePrepared->m_blocks.size()==Gpu_Village_Parity_Reference::blockWords);
    assert(villagePrepared->m_blocks[0]==0x00070007u && villagePrepared->m_block_light[0]==0);
    srcVillage.villageWorldEpoch=99;
    assert(!OptiCraft::Vulkan::prepareCertifiedVillageChunk(srcVillage,dstVillage,villageKey,g));
    srcVillage.villageWorldEpoch=47;
    dstVillage.ticket=44;
    assert(!OptiCraft::Vulkan::prepareCertifiedVillageChunk(srcVillage,dstVillage,villageKey,g));
    // Stage202-204: real owner-thread scheduler path. A certified private
    // village must flow through the normal CPU promotion reservation and
    // registration, while a rejected result must not fall back to raw voxels.
    {
        m.s_promotion_ticket.store(1000000); // restore after overflow-specific Stage64 test
        using Scheduler=OwnedChunkPromotionScheduler;
        struct LightGate {bool recordedCurrent(const VulkanChunkStreamGpu&,const StreamBatch&,ChunkKey)const{return false;}} block,sky;
        const glm::ivec3 pos{2,0,2};
        Chunk_Manager vm;vm.m_world_generator=&g;vm.m_promotion_storage_bound=true;
        vm.m_world_file.path=argv[1];
        VulkanChunkStreamGpu vs;vs.validChecks=1000000;
        auto owned=admitOwnedChunk(vm,vs,LiveChunkPacket{{int32_t(g.dim),pos.x,pos.y,pos.z}});
        assert(owned);vs.state=VulkanChunkStreamGpu::OwnershipState::Resident;
        Scheduler scheduler(vm,vs);std::array owners{*owned};
        Gpu_World_Streaming::Window nearby{0,0,0,20,4,6};
        auto run=[&](uint32_t slot,const Scheduler::CertifiedCommit& certified,bool admit=true){
            auto batch=vs.frame(slot);
            return scheduler.pump(1,slot,batch,nearby,int32_t(g.dim),owners,block,sky,admit,true,certified);
        };
        unsigned calls=0;
        const Scheduler::CertifiedCommit reject=[&](const auto&,const auto&,const auto&){
            ++calls;return Scheduler::CertifiedResult::Rejected;
        };
        assert(run(0,reject).recorded);
        assert(!run(1,reject,false).committed);
        auto denied=run(0,reject,false);
        assert(calls==1&&!denied.committed&&denied.canceled==1&&vm.loaded.empty());
        assert(vs.state==VulkanChunkStreamGpu::OwnershipState::Resident);
        // Drain the canceled attempt and then capture a fresh verified source.
        assert(!run(1,reject,false).committed);
        dstVillage.ticket=43;
        unsigned accepted=0;
        Scheduler::CertifiedCommit accept=[&](const auto& chunk,auto token,const auto& readback){
            ++accepted;
            const bool ok=commitCertifiedVillagePromotion(vm,vs,chunk,token,readback,srcVillage,dstVillage);
            return ok?Scheduler::CertifiedResult::Committed:Scheduler::CertifiedResult::Rejected;
        };
        assert(run(0,accept).recorded);
        assert(!run(1,accept,false).committed);
        auto committed=run(0,accept,false);
        assert(committed.committed&&accepted==1&&vm.loaded.count(pos));
        assert(vm.loaded.at(pos)->m_blocks[0]==0x00070007u);
        assert(vm.loaded.at(pos)->m_block_light==std::vector<uint32_t>{0xf0f0f0});
        assert(vm.loaded.at(pos)->modified && vm.loaded.at(pos)->dirty);
        assert(vs.state==VulkanChunkStreamGpu::OwnershipState::Retiring);
        assert(!run(1,accept,false).released[0]);
        vs.finishRetirement();
        assert(run(1,accept,false).released[0] && !vm.cpu_generation_excluded(pos));
        std::cout<<"Stage202-204: rejected source cannot bypass parity; certified village uses normal promotion, skylight and retirement PASS\n";
    }
    std::cout<<"Stage200: certified village target-to-CPU reconstruction and stale proof rejection PASS\n";
    std::cout<<"Stage61/62/63: reserve/commit/rollback, actual slot pool, disk/legacy/queued gates, stale source, claims, retirement, bounded registry PASS\n";
}
'''
# Ensure normal load, column backlog, completion paths are wired to the same reservation.
for begin,end in [('void Chunk_Manager::enqueue_chunk_load','void Chunk_Manager::enqueue_chunk_column_load'),('void Chunk_Manager::enqueue_chunk_column_load','void Chunk_Manager::set_vertical_radius'),('void Chunk_Manager::load_around','void Chunk_Manager::unload_distant'),('void Chunk_Manager::collect_finished_chunks','void Chunk_Manager::collect_finished_mesh_jobs')]:
    assert 'cpu_generation_excluded(' in cut(manager,begin,end)
assert 'register_arrived_chunk(std::move(result));' in manager
load=cut(manager,'void Chunk_Manager::load_around','void Chunk_Manager::unload_distant')
assert 'pump_gpu_visual_streaming()' in manager
assert 'offer_gpu_generation(p,gpu_budget)' in cut(manager,'void Chunk_Manager::pump_gpu_visual_streaming','void Chunk_Manager::offer_gpu_generation')
assert 'pump_gpu_visual_streaming();' in cut(manager,'void Chunk_Manager::update_player_position','void Chunk_Manager::register_arrived_chunk')
assert load.index('Unmodified far sections are handled by pump_gpu_visual_streaming()') < load.index('enqueue_chunk_column_load(column.chunk_x,column.chunk_z,cpu_batch)')
for term in ('queue_sunlight_rebuild','m_chunks_pending_block_light.push_back','m_fluids.schedule','m_light_sources','m_chunk_set_epoch','enqueue_mesh_rebuild'):
    assert term in cut(manager,'void Chunk_Manager::register_arrived_chunk','bool Chunk_Manager::promotion_reserved')
with tempfile.TemporaryDirectory() as d:
    p=Path(d)
    for name in ('world/chunks/Chunk.h','world/chunks/Chunk_Manager.h','rendering/vulkan/streaming/VulkanChunkStreamGpu.h','rendering/vulkan/worldgen/VulkanMaterialWorldgen.h','world/blocks/Block_Types.h','world/generation/World_Generator.h'):
        q=p/name;q.parent.mkdir(parents=True,exist_ok=True);q.write_text('#pragma once\n')
    (p/'rendering/vulkan/lighting/ResidentSkylightScheduler.h').write_text(r'''#pragma once
namespace OptiCraft::Vulkan {
struct VulkanResidentLight {
    bool busy()const{return false;} uint32_t capacity()const{return 72;}
    struct Handle {uint32_t slot,generation;};
    struct PreviewSkySeed {Handle handle;std::array<uint32_t,32> top;};
    bool recordStreamPreviewSky(VkCommandBuffer,uint32_t,VulkanChunkStreamGpu&,Handle,std::span<const uint32_t>,std::span<const uint32_t>,std::span<const PreviewSkySeed>,bool,std::optional<int32_t>){return false;}
    bool recordStreamPreviewBlock(VkCommandBuffer,uint32_t,VulkanChunkStreamGpu&,Handle,std::span<const uint32_t>,std::span<const uint8_t>,bool){return false;}
    bool publishStreamCore(VkCommandBuffer,uint32_t,VulkanChunkStreamGpu&,StreamBatch&){return false;}
};
struct ResidentSkylightScheduler {
    struct Boundary {bool hasSky;int32_t highest;};struct Selection {std::vector<ChunkKey> keys;};
    void observe(VulkanChunkStreamGpu&,const StreamBatch&){} void setBoundary(int32_t,Boundary){}
    static constexpr uint32_t defaultProbeBudget=32;
    Selection select(VulkanChunkStreamGpu&,uint32_t,uint32_t,std::span<const uint32_t>){return {};}
    bool record(VkCommandBuffer,uint32_t,VulkanChunkStreamGpu&,StreamBatch&,VulkanResidentLight&,const Selection&,std::span<const uint32_t>){return false;}
    bool recordedCurrent(const VulkanChunkStreamGpu&,const StreamBatch&,ChunkKey)const{return false;}
    void reset(){}
};
}
''')
    (p/'test.cpp').write_text(code+main)
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-pthread','-I',str(p),'-I',str(root/'src'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test'),d],check=True)
