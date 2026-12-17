#pragma once
#include "world/lighting/Resolved_Light_Proof.h"
#include "world/lighting/Local_Block_Light_Cache.h"
#include "world/chunks/Chunk.h"

// Durable BLOCK channel only. A stamp describes the actual optical cells of
// the complete saved halo, not its physical sectors, block IDs or metadata.
// XXH3-128 is a non-adversarial content fingerprint, not an exact proof or MAC.
// No resident field may be adopted without separately excluding live edits.
namespace Resolved_Block_Light_Cache {
namespace D=Block_Light_Dependency;
namespace C=Local_Block_Light_Cache;
using Digest=Resolved_Light_Proof::Digest;
using Levels=Resolved_Light_Proof::Levels;
using Snapshot=C::Snapshot;
using Bytes=C::Bytes;
inline constexpr size_t count=D::count+1;
inline constexpr std::array<uint8_t,8> magic{'O','P','R','L',1,0x53,0xA9,uint8_t(Config::max_light_level)};
inline constexpr size_t stamp_size=8+12+count*16;
inline constexpr size_t max_bytes=stamp_size+C::max_bytes;
using Stamp=Resolved_Light_Proof::Stamp;
// Canonical optical byte 0: opaque and non-emitting at every cell.
Digest opaque_zero_digest() noexcept;
bool fingerprint(const Chunk_Block_Grid& blocks,std::span<const bool> transparent,
                 std::span<const uint8_t> emission,Digest& out);
inline void put64(Bytes& b,uint64_t v){for(unsigned i=0;i<8;++i)b.push_back(uint8_t(v>>(i*8)));}
inline bool split(std::span<const uint8_t> bytes,Stamp& out,std::span<const uint8_t>& field){
    if(bytes.size()<=stamp_size||bytes.size()>max_bytes||!std::equal(magic.begin(),magic.end(),bytes.begin()))return false;
    Stamp tmp;size_t p=8;
    for(auto& v:tmp.center){v=static_cast<int32_t>(C::get32(bytes,p));p+=4;}
    std::array<D::Position,D::count> keys;
    if(!D::neighbours(tmp.center,keys))return false;
    for(auto& d:tmp.optics)for(auto& v:d){v=0;for(unsigned j=0;j<8;++j)v|=uint64_t(bytes[p++])<<(8*j);}
    auto payload=bytes.subspan(p);C::Parts parts;
    if(!C::split(payload,parts)||!parts.sky.empty())return false;
    out=tmp;field=payload;return true;
}
inline Snapshot encode(const Stamp& stamp,const Chunk_Block_Grid& center,
                        std::span<const bool> t,std::span<const uint8_t> e,const Levels& levels){
    auto encoded=C::encode_local({},center.palette(),t,e,levels);
    if(!encoded)return {};
    auto b=std::make_shared<Bytes>();b->reserve(stamp_size+encoded->size());
    b->insert(b->end(),magic.begin(),magic.end());
    for(auto v:stamp.center)C::put32(*b,uint32_t(v));
    for(const auto& d:stamp.optics)for(auto v:d)put64(*b,v);
    b->insert(b->end(),encoded->begin(),encoded->end());return b;
}
inline bool restore(std::span<const uint8_t> bytes,const Stamp& stamp,Levels& out){
    Stamp stored;std::span<const uint8_t> field;C::Parts p;
    return split(bytes,stored,field)&&stored==stamp&&C::split(field,p)&&C::restore_local(p,{},{},{},out); // stamp already binds the actual optical cells
}
// The persisted field is independent of residency: all paths of nonzero
// block light into the target lie inside this halo (max level minus one).
// A 60^3 volume instead of 96^3 for 32^3 chunks. No world/hash access in wave.
inline void solve(const std::array<Chunk_Block_Grid,count>& chunks,std::span<const bool> t,
                  std::span<const uint8_t> e,Levels& out){
    constexpr int n=Config::chunk_size,h=Config::chunk_height,r=Config::max_light_level-1;
    constexpr int sx=n+2*r,sy=h+2*r,sz=sx;
    static_assert(r>0); // caller has checked every optical ID before solve
    // No emitter in the entire dependency halo => no propagation or scratch work.
    if(std::none_of(chunks.begin(),chunks.end(),[&](const auto& g){
        return g.any_used_block([&](Block_ID id){return e[id]!=0;});
    })){out.fill(0);return;}
    static_assert(sx<=64,"single-word X rows");
    static thread_local Light_Block_Wave wave(sx,sy,sz);
    static thread_local std::vector<uint8_t> values(size_t(sx)*sy*sz);
    static thread_local std::array<uint64_t,sy*sz> masks;
    wave.reset();std::fill(values.begin(),values.end(),0);masks.fill(0);
    size_t k=1;
    const auto seed_chunk=[&](const Chunk_Block_Grid& grid,int ox,int oy,int oz){
        const bool emits=grid.any_used_block([&](Block_ID id){return e[id]!=0;});
        const bool any_open=grid.any_used_block([&](Block_ID id){return t[id];});
        if(!emits&&!any_open)return;
        const bool all_open=any_open&&!grid.any_used_block([&](Block_ID id){return !t[id];});
        const int x0=std::max(0,-ox),x1=std::min(n,sx-ox);
        const int y0=std::max(0,-oy),y1=std::min(h,sy-oy);
        const int z0=std::max(0,-oz),z1=std::min(n,sz-oz);
        const uint64_t open_mask=(~uint64_t{0}>>(64-(x1-x0)))<<(ox+x0);
        std::array<Block_ID,n> row;
        for(int y=y0;y<y1;++y)for(int z=z0;z<z1;++z){
            auto& mask=masks[(oy+y)*sz+oz+z];
            if(all_open)mask|=open_mask;
            if(all_open&&!emits)continue;
            grid.unpack_row(y,z,row.data());
            if(any_open&&!all_open){
                uint64_t local=0;
                for(int x=x0;x<x1;++x)local|=uint64_t(t[row[x]])<<(x-x0);
                mask|=local<<(ox+x0);
            }
            if(emits)for(int x=x0;x<x1;++x)if(e[row[x]])wave.seed(ox+x,oy+y,oz+z,e[row[x]]);
        }
    };
    seed_chunk(chunks[0],r,r,r);
    for(int y=-1;y<=1;++y)for(int z=-1;z<=1;++z)for(int x=-1;x<=1;++x){
        if(x||y||z)seed_chunk(chunks[k++],r+x*n,r+y*h,r+z*n);
    }
    for(int y=0;y<sy;++y)for(int z=0;z<sz;++z)wave.set_transparent_word(0,y,z,masks[y*sz+z]);
    while(!wave.done())wave.advance(4096,values.data());
    for(int y=0;y<h;++y)for(int z=0;z<n;++z)
        std::copy_n(values.data()+((y+r)*sz+z+r)*sx+r,n,out.data()+(y*n+z)*n);
}
}
