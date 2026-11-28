#pragma once
#include "utils/logging/Logger.h"
namespace OptiCraft::Vulkan {
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
inline constexpr bool worldgenParityAuditEnabled(){return true;}
#else
inline constexpr bool worldgenParityAuditEnabled(){return false;}
#endif
}
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/chunks/Chunk.h"
#include "utils/logging/Logger.h"
#include <atomic>
#include <span>
namespace OptiCraft::Vulkan {
struct WorldgenParityCounters {
 std::atomic<uint64_t> chunks{0},mismatchedChunks{0},mismatchedBlocks{0},mismatchedMetadata{0};
};
inline WorldgenParityCounters worldgenParityCounters;
// Diagnostic only: observe the GPU result without replacing it with CPU output.
inline void auditWorldgenWords(const World_Generator& generator,int cx,int cy,int cz,
 std::span<const uint32_t> blocks,std::span<const uint32_t> metadata){
 Chunk_Block_Grid expected;generator.generate_chunk(expected,cx,cy,cz);
 std::vector<uint32_t> commands;Generation_Overlay overlay(cx,cy,cz,commands);collect_generation_overlay(generator,overlay);
 overlay.replay([&](int x,int y,int z,Block_Types id){expected.set(x,y,z,id);},[&](int x,int y,int z,uint8_t meta){expected.set_meta(x,y,z,meta);});
 uint64_t blockErrors=0,metaErrors=0;
 for(int i=0;i<32768;++i){int x=i%32,z=(i/32)%32,y=i/1024;
  blockErrors+=((blocks[i/2]>>((i%2)*16))&65535u)!=uint32_t(expected.get(x,y,z));
  metaErrors+=((metadata[i/4]>>((i%4)*8))&255u)!=expected.get_meta(x,y,z);
 }
 auto& c=worldgenParityCounters;++c.chunks;c.mismatchedChunks+=uint64_t(blockErrors!=0||metaErrors!=0);c.mismatchedBlocks+=blockErrors;c.mismatchedMetadata+=metaErrors;
 LOG_INFO("Worldgen GPU audit dimension="+std::string(generator.get_dimension().name)+" chunk="+std::to_string(cx)+","+std::to_string(cy)+","+std::to_string(cz)+
  " block_mismatches="+std::to_string(blockErrors)+" metadata_mismatches="+std::to_string(metaErrors)+
  " total_chunks="+std::to_string(c.chunks.load())+" mismatched_chunks="+std::to_string(c.mismatchedChunks.load())+
  " mismatched_blocks="+std::to_string(c.mismatchedBlocks.load())+" mismatched_metadata="+std::to_string(c.mismatchedMetadata.load()));
}
}
#endif
