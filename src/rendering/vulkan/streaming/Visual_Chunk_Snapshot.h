#pragma once
#include "rendering/vulkan/streaming/VulkanPreparedChunkFrame.h"
#include "world/chunks/Chunk.h"
#include <iterator>
namespace OptiCraft::Vulkan {
inline std::shared_ptr<const PreparedChunk> capture_visual_chunk(const Chunk& c,ChunkKey k,
    const PreparedChunkRevision& expected,bool compact_capture=true){
        auto result=std::make_shared<PreparedChunk>();
        result->key=k;
        result->instance=expected.instance;
        result->blocksVersion=expected.blocks;
        result->meshVersion=expected.mesh;
        result->interactiveEpoch=expected.interactive;
        result->containsBlocks=c.has_blocks();
        const auto& grid=c.get_blocks();
        result->blocksUniform=grid.is_uniform();
        result->paletteIds=grid.palette();
        result->overlayReference=c.overlay_reference();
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
        const auto& light=c.get_light_grid();
        result->lightUniform=light.is_uniform();
        light.pack_capture_words(result->lightWords);
        return result;
}
}
