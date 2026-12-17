#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>
#include "utils/configs/Config_World.h"

// The block channel attenuates by at least one per edge, so no source or
// changed obstacle outside the 3x3x3 chunk neighbourhood can affect a cell.
// NOT valid for direct sky (unbounded vertical dependency).
namespace Block_Light_Dependency {
static_assert(Config::max_light_level<=Config::chunk_size && Config::max_light_level<=Config::chunk_height);
inline constexpr size_t count=26;
using Position=std::array<int32_t,3>;
struct Record {
    uint32_t sector=0,bytes=0,format=0,crc=0;
    bool operator==(const Record&) const=default;
};
struct Stamp {
    Position center{};
    std::array<Record,count> records{};
    bool operator==(const Stamp&) const=default;
};
// The center record is deliberately excluded: its blocks and future light
// snapshot must be bound by the same COW payload. Canonical order y,z,x.
inline bool neighbours(Position p,std::array<Position,count>& out) noexcept {
    for(auto v:p)if(v==std::numeric_limits<int32_t>::min()||v==std::numeric_limits<int32_t>::max())return false;
    size_t i=0;
    for(int y=-1;y<=1;++y)for(int z=-1;z<=1;++z)for(int x=-1;x<=1;++x){
        if(x||y||z)out[i++]={p[0]+x,p[1]+y,p[2]+z};
    }
    return true;
}
// Versioned wire encoding, ready to embed in a future resolved-light record.
// The caller must separately bind dimension/preset and optical rule version.
// CRC is a non-adversarial corruption check, not a cryptographic identity.
inline constexpr std::array<uint8_t,8> magic{'O','P','L','D','E','P',1,0};
inline constexpr size_t wire_size=magic.size()+12+count*16;
inline std::vector<uint8_t> encode(const Stamp& s){
    std::vector<uint8_t> b; b.reserve(wire_size);b.insert(b.end(),magic.begin(),magic.end());
    auto put=[&](uint32_t v){for(unsigned j=0;j<4;++j)b.push_back(uint8_t(v>>(8*j)));};
    for(auto v:s.center)put(uint32_t(v));
    for(const auto& r:s.records){put(r.sector);put(r.bytes);put(r.format);put(r.crc);}
    return b;
}
inline bool decode(std::span<const uint8_t> b,Stamp& out) noexcept {
    if(b.size()!=wire_size)return false;
    for(size_t i=0;i<magic.size();++i)if(b[i]!=magic[i])return false;
    size_t p=magic.size();auto get=[&](){uint32_t v=0;for(unsigned j=0;j<4;++j)v|=uint32_t(b[p++])<<(8*j);return v;};
    Stamp tmp;
    for(auto& v:tmp.center)v=static_cast<int32_t>(get());
    std::array<Position,count> positions;
    if(!neighbours(tmp.center,positions))return false;
    for(auto& r:tmp.records){r={get(),get(),get(),get()};if(!r.sector||!r.bytes||r.format>8)return false;}
    out=tmp;return true;
}
}
