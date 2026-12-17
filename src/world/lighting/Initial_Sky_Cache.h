#pragma once
#include "world/lighting/Chunk_Light_Grid.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

// Only worker-owned initial DIRECT sky, never a resolved resident light field.
// The latter depends on unloaded neighbours and must not use this cache.
namespace Initial_Sky_Cache {
using Bytes = std::vector<uint8_t>;
using Snapshot = std::shared_ptr<const Bytes>;
inline constexpr size_t direct_max_bytes = 8192;
inline constexpr size_t max_bytes = 32768; // OPCR optional light envelope bound
// Bump whenever terrain height, sky rules or the initial seed algorithm changes.
inline constexpr std::array<uint8_t,8> magic{'O','P','S','K','Y',1,0x53,0xA9};
struct Context {
    // seed, generator algorithm, dimension, biome, terrain flags, x/y/z.
    std::array<uint32_t,8> words{};
    std::string_view preset;
};
inline void put32(Bytes& b,uint32_t v) {
    for(unsigned i=0;i<4;++i)b.push_back(uint8_t(v>>(8*i)));
}
inline uint32_t get32(std::span<const uint8_t> b,size_t p) {
    return uint32_t(b[p])|(uint32_t(b[p+1])<<8)|(uint32_t(b[p+2])<<16)|(uint32_t(b[p+3])<<24);
}
inline bool has_magic(std::span<const uint8_t> b) {
    return b.size()>=magic.size() && std::equal(magic.begin(),magic.end(),b.begin());
}
// Direct seed wire payloads may contain only 0/15 sky and zero block light.
// Normally these are uniform, layered or cutoff fields; never admit lateral light.
inline bool direct_payload(std::span<const uint8_t> p) {
    if(p.size()<3||p[0]!=1)return false;
    const auto direct=[](uint8_t b){return b==0||b==0xf0;};
    if(p[1]==0)return p.size()==3&&direct(p[2]);
    if(p[1]==1||p[1]==3)return p[2]==0&&std::all_of(p.begin()+3,p.end(),direct);
    if(p[1]==2)return p[2]==0; // codec checks cutoff bounds
    if(p[1]==4){
        if(p[2]!=0||(p.size()-3)%3)return false;
        for(size_t i=3;i<p.size();i+=3)if(!direct(p[i]))return false;
        return true;
    }
    return false;
}
// Exact optical properties for the used palette; no probabilistic hash match.
// The blocks themselves are bound to this record by OPCR's payload CRC/COW.
inline Snapshot encode(const Context& c,std::span<const uint16_t> palette,
                       std::span<const bool> transparent,const Chunk_Light_Grid& light) {
    constexpr size_t header=magic.size()+8*4+4+4;
    if(c.preset.size()>direct_max_bytes-header||palette.size()>(direct_max_bytes-header-c.preset.size())/3)return {};
    std::vector<uint16_t> ids(palette.begin(),palette.end());
    std::sort(ids.begin(),ids.end());ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
    if(!ids.empty()&&size_t(ids.back())>=transparent.size())return {};
    Bytes payload;light.encode_light_payload(payload);
    if(!direct_payload(payload)||header+c.preset.size()+ids.size()*3+payload.size()>direct_max_bytes)return {};
    auto b=std::make_shared<Bytes>();b->reserve(header+c.preset.size()+ids.size()*3+payload.size());
    b->insert(b->end(),magic.begin(),magic.end());
    for(auto w:c.words)put32(*b,w);
    put32(*b,uint32_t(c.preset.size()));b->insert(b->end(),c.preset.begin(),c.preset.end());
    put32(*b,uint32_t(ids.size()));
    for(uint16_t id:ids){b->push_back(uint8_t(id));b->push_back(uint8_t(id>>8));b->push_back(transparent[id]?1:0);}
    b->insert(b->end(),payload.begin(),payload.end());return b;
}
inline bool restore(std::span<const uint8_t> b,const Context& c,std::span<const uint16_t> palette,
                    std::span<const bool> transparent,Chunk_Light_Grid& out) {
    if(b.size()>direct_max_bytes||b.size()<magic.size()+8*4+8||!has_magic(b))return false;
    size_t p=magic.size();for(auto w:c.words){if(get32(b,p)!=w)return false;p+=4;}
    const size_t n=get32(b,p);p+=4;
    if(n!=c.preset.size()||n>b.size()-p||!std::equal(c.preset.begin(),c.preset.end(),b.begin()+p,
         [](char a,uint8_t v){return uint8_t(a)==v;}))return false;
    p+=n;if(b.size()-p<4)return false;
    const size_t count=get32(b,p);p+=4;
    if(count>(b.size()-p)/3)return false;
    const size_t start=p;
    const auto id_at=[&](size_t k){return uint16_t(uint16_t(b[start+k*3])|(uint16_t(b[start+k*3+1])<<8));};
    for(size_t i=0;i<count;++i)if(b[start+i*3+2]>1||(i&&id_at(i-1)>=id_at(i)))return false;
    for(uint16_t id:palette){
        if(size_t(id)>=transparent.size())return false;
        size_t lo=0,hi=count;
        while(lo<hi){const size_t m=lo+(hi-lo)/2;if(id_at(m)<id)lo=m+1;else hi=m;}
        if(lo==count||id_at(lo)!=id||b[start+lo*3+2]!=uint8_t(transparent[id]))return false;
    }
    p+=count*3;
    const auto payload=b.subspan(p);
    if(!direct_payload(payload))return false;
    return out.decode_light_payload(payload);
}
// Rebind an unchanged direct field to a new palette after the caller has
// compared the actual optical cells. Preserve the original generator context.
inline Snapshot rebind(std::span<const uint8_t> b,std::span<const uint16_t> old_palette,
                       std::span<const uint16_t> new_palette,std::span<const bool> transparent) {
    constexpr size_t prefix=magic.size()+8*4;
    if(b.size()<prefix+8||b.size()>direct_max_bytes||!has_magic(b))return {};
    Context c{};
    for(size_t i=0;i<c.words.size();++i)c.words[i]=get32(b,magic.size()+i*4);
    const size_t n=get32(b,prefix);
    if(n>b.size()-prefix-8)return {};
    c.preset={reinterpret_cast<const char*>(b.data()+prefix+4),n};
    Chunk_Light_Grid light;
    if(!restore(b,c,old_palette,transparent,light))return {};
    return encode(c,new_palette,transparent,light);
}

}
