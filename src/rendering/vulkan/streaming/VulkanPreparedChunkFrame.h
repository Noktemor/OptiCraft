#pragma once

#include "rendering/vulkan/streaming/GpuWorldCore.h"
#include "world/generation/Gpu_Overlay_Reference.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace OptiCraft::Vulkan {
// Captured exclusively by the world owner. No pointers or references to live
// Chunk, palette, light grid, or GL resources cross this boundary.
struct PreparedChunk final {
    ChunkKey key{};
    uint64_t instance=0, blocksVersion=0, meshVersion=0, interactiveEpoch=0;
    bool containsBlocks=false, blocksUniform=false, lightUniform=false;
    std::vector<uint16_t> paletteIds;
    std::vector<uint32_t> blockWords, metaWords, lightWords;
    std::vector<uint64_t> blockPaletteWords;
    std::vector<uint32_t> packedSparseMeta;
    uint8_t blockPaletteBits=0;

    void writeUploadBlockWords(std::vector<uint32_t>& out) const {
        if(!blockPaletteBits){out=blockWords;return;}
        out.resize(kChunkBlockWords);
        const auto unpack=[&]<unsigned Bits>(){
            constexpr uint32_t mask=(1u<<Bits)-1u;
            constexpr unsigned pairsPerWord=32u/Bits;
            size_t i=0;
            for(uint64_t packed:blockPaletteWords)for(unsigned pair=0;pair<pairsPerWord;++pair){
                const auto a=uint32_t(paletteIds[packed&mask]);
                const auto b=uint32_t(paletteIds[(packed>>Bits)&mask]);
                out[i++]=a|(b<<16u);
                packed>>=Bits*2;
            }
        };
        switch(blockPaletteBits){
            case 1:unpack.template operator()<1>();break;
            case 2:unpack.template operator()<2>();break;
            case 4:unpack.template operator()<4>();break;
            case 8:unpack.template operator()<8>();break;
        }
    }
    void writeUploadMetaWords(std::vector<uint32_t>& out) const {
        if(packedSparseMeta.empty())out=metaWords;
        else out=packChunkMetadataWords(packedSparseMeta);
    }
    std::array<size_t,3> payloadBytes() const noexcept {
        return {blockWords.capacity()*sizeof(uint32_t)+blockPaletteWords.capacity()*sizeof(uint64_t)
                    +paletteIds.capacity()*sizeof(uint16_t),
                (metaWords.capacity()+packedSparseMeta.capacity())*sizeof(uint32_t),
                lightWords.capacity()*sizeof(uint32_t)};
    }
    // Light may be one repeated word, one word per Y plane, or a full
    // packed volume. Only the existing one-word/dense formats reach the GPU.
    void writeUploadLightWords(std::vector<uint32_t>& out) const {
        if(!lightUniform && lightWords.size()==kChunkSide){
            constexpr size_t wordsPerLayer=kChunkSide*kChunkSide/4;
            out.resize(kChunkVoxels/4);
            for(size_t y=0;y<kChunkSide;++y)
                std::fill_n(out.data()+y*wordsPerLayer,wordsPerLayer,lightWords[y]);
        }else out=lightWords;
    }
    OverlayReference overlayReference;
    uint64_t get_instance_id() const noexcept { return instance; }
    uint64_t get_blocks_version() const noexcept { return blocksVersion; }
    uint64_t get_dirty_epoch() const noexcept { return meshVersion; }
    uint64_t interactive_mesh_epoch() const noexcept { return interactiveEpoch; }
    bool has_blocks() const noexcept { return containsBlocks; }
    OverlayReference overlay_reference() const noexcept { return overlayReference; }
};

struct PreparedChunkRevision final {
    uint64_t instance=0, blocks=0, mesh=0, interactive=0;
    friend bool operator==(const PreparedChunkRevision&,const PreparedChunkRevision&)=default;
};
inline PreparedChunkRevision revision_of(const PreparedChunk& c) noexcept {
    return {c.instance,c.blocksVersion,c.meshVersion,c.interactiveEpoch};
}

struct PreparedChunkFrame final {
    int32_t dimension=0;
    uint64_t simulationTick=0, worldGeneration=0;
    uint64_t world_identity=0;
    uint64_t chunkSetEpoch=0, dirtyEpoch=0, interactiveEpoch=0, captureEpoch=0;
    uint64_t feedRevision=0;
    size_t selectionCapacity=0, pending=0; // immutable diagnostics for graphics owner
    std::unordered_map<ChunkKey,std::shared_ptr<const PreparedChunk>,ChunkKeyHash> chunks;
    std::array<size_t,3> payloadBytes{}; // prepared blocks (incl palette), metadata, light
    const PreparedChunk* get_chunk(int x,int y,int z) const noexcept {
        auto it=chunks.find({dimension,x,y,z});
        return it==chunks.end()?nullptr:it->second.get();
    }
    uint64_t vulkan_resident_epoch() const noexcept {return captureEpoch;}
};

class PreparedChunkExchange final {
public:
    using Handle=std::shared_ptr<const PreparedChunkFrame>;
    [[nodiscard]] Handle acquire() const noexcept {return current_.load(std::memory_order_acquire);}
    void publish(PreparedChunkFrame frame) {
        frame.worldGeneration=generation_;
        current_.store(std::make_shared<const PreparedChunkFrame>(std::move(frame)),std::memory_order_release);
    }
    void invalidate() noexcept {
        ++generation_;
        current_.store({},std::memory_order_release);
    }
private:
    uint64_t generation_=0; // single world-owner writer
    std::atomic<Handle> current_{};
};

// Retains only immutable snapshots of a bounded, prioritized chunk set.
// Probe returns the live revision on the world owner's thread, or nullopt if
// the chunk was evicted. Capture packs its CPU arrays before publication.
// An old or replaced instance is erased immediately, even when budget=0;
// otherwise Vulkan could consume stale bytes from a newly loaded world.
class PreparedChunkCache final {
public:
    template<class Probe,class Capture>
    size_t update(std::span<const ChunkKey> desired,Probe&& probe,Capture&& capture,size_t budget) {
        std::unordered_set<ChunkKey,ChunkKeyHash> selected(desired.begin(),desired.end());
        bool changed=false;
        for(auto it=cache_.begin();it!=cache_.end();) {
            if(!selected.contains(it->first)){it=cache_.erase(it);changed=true;}
            else ++it;
        }
        struct Pending {ChunkKey key;PreparedChunkRevision rev;size_t order;bool interactive;bool missing;};
        std::vector<Pending> pending;
        pending.reserve(desired.size());
        for(size_t i=0;i<desired.size();++i) {
            const auto key=desired[i];
            const auto rev=probe(key);
            auto old=cache_.find(key);
            if(!rev) {
                if(old!=cache_.end()){cache_.erase(old);changed=true;}
                continue;
            }
            if(old!=cache_.end() && revision_of(*old->second)==*rev)continue;
            const bool interactive=rev->interactive!=0 &&
                (old==cache_.end() || old->second->interactiveEpoch!=rev->interactive);
            // Keep the last valid revision of the SAME instance visible until
            // the bounded replacement capture has completed. Otherwise a
            // burst of edits could make GPU geometry disappear for a frame.
            // A different instance at the same coordinates must be removed.
            if(old!=cache_.end() && old->second->instance!=rev->instance){
                cache_.erase(old);changed=true;old=cache_.end();
            }
            pending.push_back({key,*rev,i,interactive,old==cache_.end()});
        }
        const auto ordinary=std::stable_partition(pending.begin(),pending.end(),[](const Pending& p){return p.interactive;});
        const auto refresh=std::stable_partition(ordinary,pending.end(),[](const Pending& p){return p.missing;});
        size_t produced=0,attempted=0;
        // Count attempts, not only successful captures. Invalid snapshots must
        // not turn a bounded streaming update into a full-world packing pass.
        auto consume=[&](auto& it,auto end,size_t limit){
            for(;it!=end && attempted<limit;++it){
                ++attempted;
                const auto& p=*it;
                auto captured=capture(p.key,p.rev);
                if(!captured || captured->key!=p.key || revision_of(*captured)!=p.rev)continue;
                cache_.insert_or_assign(p.key,std::move(captured));
                ++produced;changed=true;
            }
        };
        auto edit= pending.begin();
        consume(edit,ordinary,budget);
        auto fresh=ordinary;
        auto stale=refresh;
        // A constantly changing nearby light grid must not starve new terrain.
        // Split the remaining budget when both queues have work, then lend any
        // unused quota to the other queue. Interactive edits remain first.
        const size_t freshLimit=refresh!=pending.end()
            ?attempted+(budget-attempted+1)/2:budget;
        consume(fresh,refresh,freshLimit);
        consume(stale,pending.end(),budget);
        consume(fresh,refresh,budget);
        pending_=pending.size()-produced;
        if(changed)++revision_;
        return produced;
    }
    void clear() {cache_.clear();pending_=0;++revision_;}
    uint64_t revision() const noexcept {return revision_;}
    size_t size() const noexcept {return cache_.size();}
    size_t pending() const noexcept {return pending_;}
    std::unordered_map<ChunkKey,std::shared_ptr<const PreparedChunk>,ChunkKeyHash> snapshot() const {return cache_;}
private:
    std::unordered_map<ChunkKey,std::shared_ptr<const PreparedChunk>,ChunkKeyHash> cache_;
    uint64_t revision_=0;
    size_t pending_=0;
};
} // namespace OptiCraft::Vulkan
