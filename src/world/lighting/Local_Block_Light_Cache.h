#pragma once
#include "world/lighting/Initial_Sky_Cache.h"
#include "world/lighting/Light_Block_Wave.h"

// Local contribution ONLY: sources and optical cells within one chunk, zero
// incoming boundary. Exact under max-composition with the resident boundary
// solver; never persist a resident field whose neighbours may be missing.
// The OPCR record binds the cache to the same immutable block snapshot.
namespace Local_Block_Light_Cache {
using namespace Initial_Sky_Cache;
inline constexpr std::array<uint8_t,8> local_magic{'O','P','L','O','C',1,0x53,0xA9};
inline constexpr size_t count=Chunk_Light_Grid::voxel_count;
inline constexpr size_t packed_size=(count+1)/2;
static_assert(count%2==0);
using Levels=std::array<uint8_t,count>;
inline bool is_local(std::span<const uint8_t> b){return b.size()>=local_magic.size()&&std::equal(local_magic.begin(),local_magic.end(),b.begin());}
inline bool supported(std::span<const uint8_t> b){return has_magic(b)||is_local(b);}
inline bool has_emitter(std::span<const uint16_t> palette,std::span<const uint8_t> emission){
    return std::any_of(palette.begin(),palette.end(),[&](uint16_t id){return id<emission.size()&&emission[id]!=0;});
}
inline void solve(std::span<const uint16_t,count> blocks,std::span<const bool> transparent,
                  std::span<const uint8_t> emission,Levels& out){
    constexpr size_t n=Config::chunk_size,h=Config::chunk_height;
    out.fill(0);
    static thread_local Light_Block_Wave wave(n,h,n);
    wave.reset();
    static_assert(n<=64);
    for(size_t y=0;y<h;++y)for(size_t z=0;z<n;++z){
        uint64_t mask=0;
        for(size_t x=0;x<n;++x){
            const auto id=blocks[(y*n+z)*n+x];
            if(id<transparent.size())mask|=uint64_t(transparent[id])<<x;
            if(id<emission.size()&&emission[id])wave.seed(x,y,z,emission[id]);
        }
        wave.set_transparent_word(0,y,z,mask);
    }
    while(!wave.done())wave.advance(4096,out.data());
}
// Independent direct-sky payload can be reused even if the local optics have
// changed. Structural corruption rejects the envelope, not the block record.
struct Parts {std::span<const uint8_t> sky,optics,levels;};
inline bool split(std::span<const uint8_t> b,Parts& p){
    constexpr size_t head=local_magic.size()+8;
    if(b.size()<head||b.size()>max_bytes||!is_local(b))return false;
    const size_t sky_n=get32(b,local_magic.size()),ids=get32(b,local_magic.size()+4);
    if(sky_n>b.size()-head||ids>(b.size()-head-sky_n)/4)return false;
    const size_t start=head+sky_n;
    p={b.subspan(head,sky_n),b.subspan(start,ids*4),b.subspan(start+ids*4)};
    if(sky_n&&!has_magic(p.sky))return false;
    return !p.levels.empty();
}
inline Snapshot encode_local(const Snapshot& sky,std::span<const uint16_t> palette,
                  std::span<const bool> transparent,std::span<const uint8_t> emission,const Levels& levels){
    std::vector<uint16_t> ids(palette.begin(),palette.end());
    std::sort(ids.begin(),ids.end());ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
    for(auto id:ids)if(id>=transparent.size()||id>=emission.size()||emission[id]>15)return {};
    const size_t sky_n=sky?sky->size():0;
    if(sky_n&& !has_magic(*sky))return {};
    const bool uniform=std::all_of(levels.begin(),levels.end(),[&](uint8_t v){return v==levels.front();});
    const size_t header=local_magic.size()+8+sky_n+ids.size()*4;
    if(header+2>max_bytes)return {};
    auto b=std::make_shared<Bytes>();
    b->insert(b->end(),local_magic.begin(),local_magic.end());put32(*b,uint32_t(sky_n));put32(*b,uint32_t(ids.size()));
    if(sky)b->insert(b->end(),sky->begin(),sky->end());
    for(auto id:ids){b->push_back(uint8_t(id));b->push_back(uint8_t(id>>8));b->push_back(uint8_t(transparent[id]));b->push_back(emission[id]);}
    if(uniform){if(levels.front()>15)return {};b->push_back(0);b->push_back(levels.front());}
    else{
        // Sparse/structured fields: RLE, only if smaller than packed nibbles.
        b->push_back(2);size_t i=0;
        while(i<count){
            size_t j=i+1;while(j<count&&j-i<65535&&levels[j]==levels[i])++j;
            if(levels[i]>15)return {};
            if(b->size()+3>=header+1+packed_size||b->size()+3>max_bytes)break;
            const auto n=j-i;b->push_back(levels[i]);b->push_back(uint8_t(n));b->push_back(uint8_t(n>>8));i=j;
        }
        if(i!=count){
            if(header+1+packed_size>max_bytes)return {};
            b->resize(header+1+packed_size);(*b)[header]=1;
            if(std::any_of(levels.begin(),levels.end(),[](uint8_t v){return v>15;}))return {};
            Light_DOD::pack_block_nibbles(b->data()+header+1,levels.data(),packed_size);
        }
    }
    return b;
}
inline bool restore_local(const Parts& p,std::span<const uint16_t> palette,
                          std::span<const bool> transparent,std::span<const uint8_t> emission,Levels& out){
    if(p.optics.size()%4||p.levels.empty())return false;
    const auto id_at=[&](size_t i){return uint16_t(p.optics[i*4]|(uint16_t(p.optics[i*4+1])<<8));};
    const size_t n=p.optics.size()/4;
    for(size_t i=0;i<n;++i)if(p.optics[i*4+2]>1||p.optics[i*4+3]>15||(i&&id_at(i-1)>=id_at(i)))return false;
    for(auto id:palette){
        if(id>=transparent.size()||id>=emission.size())return false;
        size_t lo=0,hi=n;while(lo<hi){auto m=(lo+hi)/2;if(id_at(m)<id)lo=m+1;else hi=m;}
        if(lo==n||id_at(lo)!=id||p.optics[lo*4+2]!=uint8_t(transparent[id])||p.optics[lo*4+3]!=emission[id])return false;
    }
    if(p.levels[0]==0&&p.levels.size()==2&&p.levels[1]<=15){out.fill(p.levels[1]);return true;}
    if(p.levels[0]==2){
        if((p.levels.size()-1)%3||p.levels.size()>=packed_size+1)return false;
        size_t total=0;
        for(size_t i=1;i<p.levels.size();i+=3){
            const size_t n=size_t(p.levels[i+1])|(size_t(p.levels[i+2])<<8);
            if(!n||p.levels[i]>15||n>count-total)return false;total+=n;
        }
        if(total!=count)return false;
        size_t at=0;for(size_t i=1;i<p.levels.size();i+=3){const size_t n=size_t(p.levels[i+1])|(size_t(p.levels[i+2])<<8);std::fill_n(out.data()+at,n,p.levels[i]);at+=n;}
        return true;
    }
    if(p.levels[0]!=1||p.levels.size()!=packed_size+1)return false;
    Light_DOD::unpack_block_nibbles(out.data(),p.levels.data()+1,packed_size);
    return true;
}
}
