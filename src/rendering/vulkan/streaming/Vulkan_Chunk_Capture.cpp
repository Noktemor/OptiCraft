#include "rendering/vulkan/streaming/Vulkan_Chunk_Capture.h"
#include "rendering/vulkan/streaming/MeshResidency.h"
#include "world/chunks/Chunk_Manager.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <string_view>
#include <unordered_set>

namespace OptiCraft::Vulkan {

bool Vulkan_Chunk_Capture::needs_refresh(uint64_t dirty,uint64_t interactive,Clock::time_point now) const noexcept {
    return m_selection_capacity!=m_capacity.load(std::memory_order_acquire) ||
           m_last_dirty!=dirty || m_last_interactive!=interactive ||
           (m_pending && now-m_last_capture_time>=std::chrono::milliseconds(50));
}

void Vulkan_Chunk_Capture::reset() {
    m_exchange.invalidate();
    m_cache.clear();
    m_selected_keys.clear();
    m_last_dirty=m_last_interactive=UINT64_MAX;
    m_selection_epoch=m_selection_dirty=UINT64_MAX;
    m_selection_dimension=INT32_MIN;
    m_selection_capacity=0;
    m_selection_center={};
    m_pending=false;
    m_last_selection_time=m_last_capture_time={};
}

void Vulkan_Chunk_Capture::publish(const Chunk_Manager& world,std::span<const Renderable_Chunk> residents,
                                  glm::vec3 eye,const Request& request) {
    const int32_t dimension=request.dimension;
    const std::array<int32_t,3> center{
        int32_t(std::floor(double(eye.x)/Config::chunk_size)),
        int32_t(std::floor(double(eye.y)/Config::chunk_height)),
        int32_t(std::floor(double(eye.z)/Config::chunk_size))};
    const auto now=Clock::now();
    const uint64_t dirty=Chunk::dirty_event_count();
    const size_t capture_capacity=m_capacity.load(std::memory_order_acquire);
    const bool rescan=m_selection_epoch!=request.chunk_epoch ||
        m_selection_capacity!=capture_capacity ||
        m_selection_dimension!=dimension ||m_selection_center!=center ||
        (m_selection_dirty!=dirty &&
         now-m_last_selection_time>=std::chrono::milliseconds(100));
    if(rescan) {
        std::vector<ChunkKey> keys;
        keys.reserve(residents.size());
        std::unordered_set<ChunkKey,ChunkKeyHash> solid;
        solid.reserve(residents.size());
        for(const auto& member:residents){
            const auto p=member.position;
            const auto* c=world.get_chunk(p.x,p.y,p.z);
            if(!c)continue;
            const ChunkKey key{dimension,p.x,p.y,p.z};
            keys.push_back(key);
            if(c->has_blocks())solid.insert(key);
        }
        std::erase_if(keys,[&](const ChunkKey& k){return !solid.contains(k) && !needsAirHalo(k,solid);});
        const auto nearer=[&](const ChunkKey& a,const ChunkKey& b){
            const auto dist=[&](const ChunkKey& p){
                const double x=double(p.x)-center[0],y=double(p.y)-center[1],z=double(p.z)-center[2];
                return x*x+y*y+z*z;
            };
            const auto da=dist(a), db=dist(b);
            if(da!=db)return da<db;
            if(a.x!=b.x)return a.x<b.x;
            if(a.y!=b.y)return a.y<b.y;
            return a.z<b.z;
        };
        // Match the actual graphics slot budget. A second smaller hard cap
        // silently removes visible CPU chunks (including terrain columns).
        // Per-update packing remains independently bounded below.
        if(keys.size()>capture_capacity){
            std::nth_element(keys.begin(),keys.begin()+capture_capacity,keys.end(),nearer);
            keys.resize(capture_capacity);
        }
        std::sort(keys.begin(),keys.end(),nearer);
        m_selected_keys=std::move(keys);
        m_selection_center=center;
        m_selection_epoch=request.chunk_epoch;
        m_selection_capacity=capture_capacity;
        m_selection_dimension=dimension;
        m_selection_dirty=dirty;
        m_last_selection_time=now;
    }
    const auto& keys=m_selected_keys;
    const auto probe=[&](const ChunkKey& k)->std::optional<PreparedChunkRevision>{
        const auto* c=world.get_chunk(k.x,k.y,k.z);
        if(!c)return std::nullopt;
        return PreparedChunkRevision{c->get_instance_id(),c->get_blocks_version(),
                                     c->get_dirty_epoch(),c->interactive_mesh_epoch()};
    };
    static const bool compact_capture=[]{
        const char* flag=std::getenv("OPTICRAFT_VULKAN_COMPACT_CAPTURE");
        return !flag || std::string_view(flag)!="0";
    }();
    const auto capture=[&](const ChunkKey& k,const PreparedChunkRevision& expected)
        ->std::shared_ptr<const PreparedChunk>{
        const auto* c=world.get_chunk(k.x,k.y,k.z);
        // Один поиск чанка внутри захвата; версия всё равно сверяется
        // ещё раз после копирования, перед передачей владельцу графики.
        if(!c || PreparedChunkRevision{c->get_instance_id(),c->get_blocks_version(),
            c->get_dirty_epoch(),c->interactive_mesh_epoch()}!=expected)return {};
        auto result=std::make_shared<PreparedChunk>();
        result->key=k;
        result->instance=expected.instance;
        result->blocksVersion=expected.blocks;
        result->meshVersion=expected.mesh;
        result->interactiveEpoch=expected.interactive;
        result->containsBlocks=c->has_blocks();
        const auto& grid=c->get_blocks();
        result->blocksUniform=grid.is_uniform();
        result->paletteIds=grid.palette();
        result->overlayReference=c->overlay_reference();
        if(result->blocksUniform){
            const auto id=uint32_t(static_cast<uint16_t>(grid.uniform_block()));
            result->blockWords={id|(id<<16u)};
        }else if(compact_capture && grid.palette_index_bits()<16){
            result->blockPaletteBits=grid.palette_index_bits();
            grid.copy_palette_words(result->blockPaletteWords);
        }else{
            std::array<uint16_t,kChunkVoxels> blocks{};
            grid.unpack(blocks.data());
            result->blockWords.resize(kChunkBlockWords);
            packBlockIds(blocks,result->blockWords);
        }
        const auto& entries=grid.packed_meta_entries();
        if(compact_capture&&!entries.empty()){
            const auto present=[](uint32_t entry){return Chunk_MetaWord::value(entry)!=0;};
            const size_t count=std::count_if(entries.begin(),entries.end(),present);
            if(count==0)result->metaWords={0u};
            else if(count<kChunkVoxels/4){
                // Capture owns its copy. GPU upload retains its dense/uniform ABI.
                if(count==entries.size())result->packedSparseMeta=entries;
                else{
                    result->packedSparseMeta.reserve(count);
                    std::copy_if(entries.begin(),entries.end(),
                                 std::back_inserter(result->packedSparseMeta),present);
                }
            }else result->metaWords=packChunkMetadataWords(entries);
        }else result->metaWords=packChunkMetadataWords(entries);
        const auto& light=c->get_light_grid();
        result->lightUniform=light.is_uniform();
        light.pack_capture_words(result->lightWords);
        if(probe(k)!=std::optional<PreparedChunkRevision>{expected})return {};
        return result;
    };
    // Interactive edits take precedence over streaming. The normal budget is
    // 16 captures/tick (not 16 uploads per Vulkan present). When edits are
    // pending allow 32, still bounding worst-case synchronous CPU work.
    const size_t budget=m_last_interactive!=UINT64_MAX &&
        Chunk::interactive_event_count()!=m_last_interactive?32u:16u;
    m_cache.update(keys,probe,capture,budget);
    m_last_capture_time=Clock::now();
    // Continue bounded population even if the game is paused and no revision
    // changed. Otherwise the initial 16 sources would remain the only ones.
    m_pending=m_cache.pending()>0;
    PreparedChunkFrame frame;
    frame.dimension=request.dimension;
    frame.simulationTick=request.tick;
    frame.world_identity=request.world_generation;
    frame.chunkSetEpoch=request.chunk_epoch;
    frame.feedRevision=request.feed_revision;
    frame.dirtyEpoch=Chunk::dirty_event_count();
    frame.interactiveEpoch=Chunk::interactive_event_count();
    frame.captureEpoch=m_cache.revision();
    frame.selectionCapacity=m_selection_capacity;
    frame.pending=m_cache.pending();
    frame.chunks=m_cache.snapshot();
    if(request.measure_payload)
        for(const auto& [_,chunk]:frame.chunks){
            const auto bytes=chunk->payloadBytes();
            for(size_t i=0;i<bytes.size();++i)frame.payloadBytes[i]+=bytes[i];
        }
    m_exchange.publish(std::move(frame));
    m_last_dirty=Chunk::dirty_event_count();
    m_last_interactive=Chunk::interactive_event_count();
}

} // namespace OptiCraft::Vulkan
