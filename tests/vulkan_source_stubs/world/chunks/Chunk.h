#pragma once
#include "rendering/vulkan/streaming/VulkanPreparedChunkFrame.h"
#include "world/chunks/Chunk_MetaWord.h"
#include <array>
#include <atomic>
#include <vector>
#include <algorithm>
#include <cstdint>
struct FakeBlocks {
    std::vector<uint16_t> paletteIds{1};
    std::array<uint16_t,OptiCraft::Vulkan::kChunkVoxels> cells{};
    std::vector<uint32_t> metadata{};
    bool uniform=false;
    const std::vector<uint16_t>& palette()const{return paletteIds;}
    bool is_uniform()const{return uniform;}
    uint16_t uniform_block()const{return paletteIds[0];}
    void unpack(uint16_t* dst)const{std::copy(cells.begin(),cells.end(),dst);}
    void unpack_meta(uint8_t* dst)const{
        std::fill_n(dst,cells.size(),0);
        for(size_t i=0;i+1<metadata.size();i+=2)dst[metadata[i]]=uint8_t(metadata[i+1]);
    }
    std::vector<uint32_t> packed_meta_entries()const{
        std::vector<uint32_t> out;
        for(size_t i=0;i+1<metadata.size();i+=2)out.push_back(Chunk_MetaWord::make(metadata[i],uint8_t(metadata[i+1])));
        return out;
    }
    uint8_t palette_index_bits()const{return paletteIds.size()==2?1:16;}
    void copy_palette_words(std::vector<uint64_t>& out)const{
        out.assign(cells.size()/64,0);
        for(size_t i=0;i<cells.size();++i)if(cells[i]==paletteIds[1])out[i/64]|=uint64_t(1)<<(i%64);
    }
};
struct FakeLights {
    std::array<uint8_t,OptiCraft::Vulkan::kChunkVoxels> cells{};
    bool uniform=false;
    bool is_uniform()const{return uniform;}
    uint8_t get(int,int,int)const{return cells[0];}
    void unpack(uint8_t* dst)const{std::copy(cells.begin(),cells.end(),dst);}
    void pack_capture_words(std::vector<uint32_t>& out)const {
        if(uniform){out={uint32_t(cells[0])*0x01010101u};return;}
        out.resize(cells.size()/4);
        for(size_t i=0;i<out.size();++i)
            out[i]=uint32_t(cells[4*i])|(uint32_t(cells[4*i+1])<<8)|
                  (uint32_t(cells[4*i+2])<<16)|(uint32_t(cells[4*i+3])<<24);
    }
};
class Chunk {
public:
    FakeBlocks blocks;
    FakeLights light;
    uint64_t instance=1,bv=1,mv=1,edit=0;
    bool has=true;
    const FakeBlocks& get_blocks()const{return blocks;}
    const FakeLights& get_light_grid()const{return light;}
    bool has_blocks()const{return has;}
    uint64_t get_instance_id()const{return instance;}
    uint64_t get_blocks_version()const{return bv;}
    uint64_t get_dirty_epoch()const{return mv;}
    uint64_t interactive_mesh_epoch()const{return edit;}
    OptiCraft::Vulkan::OverlayReference overlay_reference()const{return {};}
    static uint64_t dirty_event_count(){return dirtyCount;}
    static uint64_t interactive_event_count(){return interactiveCount;}
    inline static uint64_t dirtyCount=1;
    inline static uint64_t interactiveCount=0;
};
