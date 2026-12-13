#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>
#include <string>
#include <stdexcept>
#include <map>
#include <atomic>
#include <thread>
#include "world/chunks/Gpu_Persistence_Region_Inbox.h"
#include "rendering/vulkan/streaming/GpuRecoveryWords.h"
#include "world/chunks/Gpu_Claim_Read_View.h"
#include "world/chunks/Gpu_Claim_Publication_Inbox.h"
// Limited stand: actual OwnedColumnProducer + real publication mailbox;
// world eligibility, certificates and Vulkan submission are deterministic mocks.
namespace glm {struct ivec3{int x=0,y=0,z=0;bool operator==(const ivec3&)const=default;};}
enum class Dimension_Id:uint16_t{Terra=0};
struct Gpu_Owned_Worldgen_Identity{uint64_t seed=1,epoch=1;};
struct World_Generator{
 bool owned_gpu_identity_current(const Gpu_Owned_Worldgen_Identity&)const{return true;}
 Dimension_Id get_dimension_id()const{return Dimension_Id::Terra;}
};
struct Gpu_Base_Region{static constexpr size_t levels_reserved=9;static constexpr uint32_t enabled=1;static size_t words(size_t n){return n;}std::vector<uint32_t> data;};
struct Gpu_Material_Column{double surface_height=0;uint32_t padding=1;};
struct Gpu_Overlay_Work{size_t level=0;bool valid_certified_snapshot_input()const{return true;}};
struct Gpu_Certified_Base{};
struct Gpu_Owned_Worldgen_Input{};
struct Gpu_Owned_Column_Batch{
 Gpu_Owned_Worldgen_Identity identity;int x=0,z=0;std::array<Gpu_Material_Column,1024> columns{};std::vector<int> ys;Gpu_Base_Region region;
 std::shared_ptr<int> cave;bool cpuPreparedRegion=false;std::vector<Gpu_Overlay_Work> overlays;std::vector<int> fp32References;
 static std::optional<Gpu_Owned_Column_Batch> build(const std::vector<Gpu_Owned_Worldgen_Input>&){return std::nullopt;}
};
struct Gpu_Owned_Column_Certificates{
 std::array<std::optional<Gpu_Certified_Base>,9> levels{};
 static std::optional<Gpu_Owned_Column_Certificates> route(const Gpu_Owned_Column_Batch& b,const std::vector<Gpu_Certified_Base>&){Gpu_Owned_Column_Certificates out;for(size_t i=0;i<b.ys.size();++i)out.levels[i].emplace();return out;}
};
struct Gpu_Village_Parity_Reference{static uint64_t world_token(uint64_t,uint64_t,uint32_t){return 5;}};
inline bool worldgenParityAuditEnabled(){return false;}
#define LOG_INFO(...) ((void)0)
struct Region_File {
 struct Key{int x=0,y=0,z=0;};
 std::atomic<bool> entered{false},allow{true},success{true},written{false};
 bool recovery_snapshot_cached(const Key&)const{return written.load();}
 Key key{};uint32_t block=0,meta=0;std::atomic<unsigned> batches{0},lastCount{0};
};
struct Chunk_Manager{
 using Inbox=OptiCraft::Gpu_Claim_Publication_Inbox;
 using Gpu_Persistence_Region_Request=OptiCraft::Gpu_Persistence_Region_Inbox<Region_File>;
 Gpu_Persistence_Region_Request persistenceInbox;
 std::shared_ptr<Region_File> region=std::make_shared<Region_File>();
 Gpu_Persistence_Region_Request::Handle request_gpu_chunk_persistence_region(glm::ivec3 p,Dimension_Id d,uint64_t id){return persistenceInbox.submit({p.x,p.y,p.z,static_cast<uint16_t>(d),id});}
 struct Gpu_Generation_Request{glm::ivec3 position;Dimension_Id dimension;uint64_t claim,generation;std::shared_ptr<Region_File> recovery_region{};};
 std::shared_ptr<World_Generator> world=std::make_shared<World_Generator>();std::shared_ptr<OptiCraft::Gpu_Claim_Read_View> view=std::make_shared<OptiCraft::Gpu_Claim_Read_View>();Inbox inbox;
 struct Claim {bool bound=false;};std::map<uint64_t,Claim> claims;uint64_t m_generation_id=1;int directBinds=0,ownerBinds=0;bool ownerContext=false,eligible=true;std::vector<Gpu_Generation_Request> cancels;
 // Match real method's names for extraction of the drain body below.
 struct ClaimProxy{bool bound=false;};struct ClaimMapProxy{Chunk_Manager* self;ClaimProxy at(glm::ivec3){return {self->claims.empty()?false:self->claims.begin()->second.bound};}} m_gpu_chunk_claims{this};
 Inbox& m_gpu_claim_publication_inbox=inbox;
 const World_Generator* world_generator()const{return world.get();}
 std::shared_ptr<const World_Generator> world_generator_snapshot()const{return world;}
 std::shared_ptr<const OptiCraft::Gpu_Claim_Read_View> gpu_claim_read_view()const{return view;}
 glm::ivec3 gpu_world_window()const{return {};}
 void grant(Gpu_Generation_Request r){claims[r.claim]={};view->grant(r.position.x,r.position.y,r.position.z,r.claim,r.generation);}
 bool gpu_chunk_claim_current(glm::ivec3,uint64_t id)const{return claims.contains(id);}
 bool bind_gpu_chunk_claim(glm::ivec3,Dimension_Id,uint64_t id){if(ownerContext)++ownerBinds;else ++directBinds;auto it=claims.find(id);if(!eligible||it==claims.end()||it->second.bound)return false;it->second.bound=true;return true;}
 bool release_gpu_chunk_claim(glm::ivec3 p,uint64_t id){auto it=claims.find(id);if(it==claims.end()||!it->second.bound)return false;claims.erase(it);view->revoke(p.x,p.y,p.z,id);return true;}
 bool cancel_gpu_chunk_claim(glm::ivec3 p,uint64_t id){auto it=claims.find(id);if(it==claims.end()||it->second.bound)return false;claims.erase(it);view->revoke(p.x,p.y,p.z,id);return true;}
 bool defer_gpu_chunk_claim_cancel(glm::ivec3 p,uint64_t id,uint64_t gen){cancels.push_back({p,Dimension_Id::Terra,id,gen});return true;}
 Inbox::Ticket request_gpu_claim_publication(glm::ivec3 p,Dimension_Id d,uint64_t id,uint64_t gen){return inbox.submit({p.x,p.y,p.z,static_cast<uint16_t>(d),id,gen});}
 void drain_gpu_generation_stop(bool closing=false){(void)closing;} // stop request exercised separately
 size_t drain_gpu_claim_publications(bool closing=false);
 void update(){ownerContext=true;drain_gpu_claim_publications();persistenceInbox.drain([&](const auto& r){return claims.contains(r.claim)&&claims.at(r.claim).bound?region:nullptr;});for(auto r:cancels)if(r.generation==m_generation_id)cancel_gpu_chunk_claim(r.position,r.claim);cancels.clear();ownerContext=false;}
};
#ifdef OC_PUBLICATION_NEW
#include "owner_drain.inc"
#else
inline size_t Chunk_Manager::drain_gpu_claim_publications(bool){return 0;}
#endif
namespace OptiCraft::Vulkan {
struct OwnedRecoveryJob {
 std::shared_ptr<Region_File> region;Region_File::Key key;GpuRecoveryWords words;
 static bool write(const OwnedRecoveryJob& job){auto& r=*job.region;r.entered=true;while(!r.allow.load())std::this_thread::yield();if(!r.success)return false;r.key=job.key;r.block=job.words.blocks[0];r.meta=job.words.metadata[0];r.written=true;return true;}
};
struct OwnedRecoveryBatch {
 static constexpr size_t capacity=2;std::array<std::shared_ptr<const OwnedRecoveryJob>,capacity> jobs{};size_t count=0;
 static bool write(const OwnedRecoveryBatch& batch){auto& r=*batch.jobs[0]->region;++r.batches;r.lastCount=batch.count;for(size_t i=0;i<batch.count;++i)if(!OwnedRecoveryJob::write(*batch.jobs[i]))return false;return true;}
};
struct OverlaySnapshot{bool ready=true;uint64_t ticket=8;glm::ivec3 villageChunk;uint64_t villageWorldEpoch=0;};
struct ChunkKey{int32_t dimension=0,x=0,y=0,z=0;};
struct LiveChunkPacket{ChunkKey position;uint64_t chunkInstance=0,blocksVersion=0,meshVersion=0,priority=0;uint32_t meshKinds=0;std::vector<uint32_t> lightWords,blockWords,metaWords;bool gpuBlockLightOwned=false;uint64_t lightOwnershipRevision=0;struct Ref{std::weak_ptr<OverlaySnapshot> source;uint64_t ticket=0;} overlayReference;};
inline constexpr uint32_t kSurfaceLodFlag=4;
class VulkanChunkStreamGpu{public:
 struct OwnershipToken{ChunkKey key;};bool accept=true,throws=false;int submissions=0;std::shared_ptr<OverlaySnapshot> retained;LiveChunkPacket captured;
 std::optional<OwnershipToken> submitOwnedDiskSnapshot(LiveChunkPacket&& p){++submissions;if(throws)throw std::runtime_error("GPU");if(!accept)return {};captured=std::move(p);return OwnershipToken{captured.position};}
 std::optional<OwnershipToken> submitOwnedGpuSnapshot(LiveChunkPacket&& p){++submissions;if(throws)throw std::runtime_error("GPU");if(!accept)return std::nullopt;retained=p.overlayReference.source.lock();if(!retained)return std::nullopt;captured=std::move(p);return OwnershipToken{captured.position};}
};
class ClaimedGpuChunk{Chunk_Manager* manager_;VulkanChunkStreamGpu::OwnershipToken owner_;uint64_t claim_;bool durable_;public:ClaimedGpuChunk(Chunk_Manager*m,VulkanChunkStreamGpu::OwnershipToken o,uint64_t c,bool durable=false):manager_(m),owner_(o),claim_(c),durable_(durable){}bool recoverySnapshotDurable()const{return durable_;}uint64_t claim()const{return claim_;}auto owner()const{return owner_;}};
inline std::optional<ClaimedGpuChunk> submitClaimedGpuChunk(Chunk_Manager&m,VulkanChunkStreamGpu&s,uint64_t id,LiveChunkPacket&& p){glm::ivec3 pos{p.position.x,p.position.y,p.position.z};if(!m.bind_gpu_chunk_claim(pos,Dimension_Id::Terra,id))return {};try{if(auto o=s.submitOwnedGpuSnapshot(std::move(p)))return ClaimedGpuChunk{&m,*o,id};}catch(...){m.release_gpu_chunk_claim(pos,id);throw;}m.release_gpu_chunk_claim(pos,id);return {};}
class VulkanMaterialWorldgen{public:
 enum class SnapshotPoll{Pending,Ready,Failed};std::weak_ptr<OverlaySnapshot> lastSnapshot;bool enabled()const{return true;}bool overlaySnapshotAvailable()const{return true;}
 template<class... A>bool start_base_certificate_async(A&&...){return true;}
 template<class... A>SnapshotPoll poll_base_certificate(A&&...){return SnapshotPoll::Ready;}
 bool start_overlay_certified(const Gpu_Overlay_Work&,const Gpu_Certified_Base&){return true;}
 SnapshotPoll poll_overlay_snapshot(std::shared_ptr<OverlaySnapshot>& out,GpuRecoveryWords* words=nullptr){if(words){words->blocks.fill(0x12345678);words->metadata.fill(0xAABBCCDD);}out=std::make_shared<OverlaySnapshot>();lastSnapshot=out;return SnapshotPoll::Ready;}
 void abandon(){}
};
}
