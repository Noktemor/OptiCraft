#pragma once
#include "world/lighting/Resolved_Light_Proof.h"
#include "world/storage/Checkpoint_Integrity.h"
#include <span>
#include <array>
#include <cstdlib>

// Canonical optical content fingerprint shared by generation, disk and the
// owner proof. The byte encoding and XXH3 inputs are unchanged from OPCR v4.
// Uniform optical palettes need no voxel unpack; heterogeneous chunks use
// thread-local contiguous streams, with no heap allocation in the kernel.
namespace Light_Optical_Digest {
using Digest=Resolved_Light_Proof::Digest;
inline Digest uniform(uint8_t optical) noexcept {
    const auto h=XXH3_128bits(&optical,1);
    return {h.low64,h.high64};
}
inline Digest opaque_zero() noexcept {
    static const Digest result=uniform(0);
    return result;
}
template<class Grid>
bool fingerprint(const Grid& blocks,std::span<const bool> transparent,
                 std::span<const uint8_t> emission,Digest& out,
                 std::span<uint16_t> shared={},bool* unpacked=nullptr) {
    if(unpacked)*unpacked=false;
    const auto optical=[&](uint16_t id)->uint8_t {
        if(id>=transparent.size()||id>=emission.size()||emission[id]>15)return 255;
        return uint8_t((uint8_t(transparent[id])<<4)|emission[id]);
    };
    if(blocks.any_used_block([&](uint16_t id){return optical(id)==255;}))return false;
    const uint8_t first=optical(static_cast<uint16_t>(blocks.get(0,0,0)));
    if(!blocks.any_used_block([&](uint16_t id){return optical(id)!=first;})){
        out=uniform(first);return true;
    }
    constexpr size_t count=Resolved_Light_Proof::Levels{}.size();
    static thread_local std::array<uint16_t,count> flat;
    static thread_local std::array<uint8_t,count> optical_cells;
    // Callers that supplied a shared flat field still receive that field
    // using the old path. Otherwise decode the optical byte projection
    // directly, preserving the canonical byte stream and XXH3 digest.
    if constexpr(requires{blocks.palette();blocks.unpack_palette_bytes(std::span<const uint8_t>{},std::span<uint8_t>{});}){
        static const bool direct=[]{
            const char* v=std::getenv("OPTICRAFT_LIGHT_DIRECT_OPTICS");return !v||v[0]!='0';
        }();
        if(direct&&shared.size()!=count&&blocks.palette().size()<=count){
            std::array<uint8_t,count> map;
            const auto& palette=blocks.palette();
            for(size_t i=0;i<palette.size();++i)map[i]=optical(palette[i]);
            if(blocks.unpack_palette_bytes(std::span<const uint8_t>(map).first(palette.size()),optical_cells)){
                const auto h=XXH3_128bits(optical_cells.data(),optical_cells.size());
                out={h.low64,h.high64};return true;
            }
        }
    }
    auto* cells=shared.size()==count?shared.data():flat.data();
    blocks.unpack(cells);
    if(unpacked&&shared.size()==count)*unpacked=true;
    for(size_t i=0;i<count;++i)optical_cells[i]=optical(cells[i]);
    const auto h=XXH3_128bits(optical_cells.data(),optical_cells.size());
    out={h.low64,h.high64};return true;
}
}
