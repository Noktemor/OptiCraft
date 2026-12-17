#pragma once
#include "world/lighting/Resolved_Block_Light_Cache.h"
#include "world/lighting/Resolved_Sky_Proof.h"
#include <bit>

// Complete-world sky channel. Direct 15 travels down without attenuation;
// after the first attenuating edge all remaining paths have length <=14.
// Thus a 14-cell halo plus the exact highest opaque Y in its columns suffices.
// A missing saved chunk is NOT air: the caller must prove every dependency.
namespace Resolved_Sky_Light_Cache {
namespace R=Resolved_Block_Light_Cache;
namespace C=Local_Block_Light_Cache;
using R::Digest; using R::Levels; using R::Snapshot; using R::Bytes;
using Position=R::D::Position;
inline constexpr int n=Config::chunk_size,h=Config::chunk_height,r=Config::max_light_level-1;
inline constexpr int sx=n+2*r,sy=h+2*r,sz=sx;
static_assert(sx<=64 && r<n && r<h && Config::max_light_level==15);
inline constexpr std::array<uint8_t,8> magic{'O','P','S','F',1,0x53,0xA9,15};
using Resolved_Sky_Proof::max_dependencies;
using Resolved_Sky_Proof::first_y;
using Resolved_Sky_Proof::valid;
using Resolved_Sky_Proof::dependency_count;
using Resolved_Sky_Proof::key_at;
using Resolved_Sky_Proof::Stamp;
inline constexpr size_t max_bytes=20+max_dependencies*16+C::max_bytes;
inline bool split(std::span<const uint8_t> bytes,Stamp& out,std::span<const uint8_t>& field){
    if(bytes.size()<20||bytes.size()>max_bytes||!std::equal(magic.begin(),magic.end(),bytes.begin()))return false;
    Stamp tmp;size_t p=8;
    for(auto& v:tmp.center){v=std::bit_cast<int32_t>(C::get32(bytes,p));p+=4;}
    const auto count=dependency_count(tmp.center);
    if(!count||bytes.size()<=p+count*16)return false;
    tmp.optics.resize(count);
    for(auto& d:tmp.optics)for(auto& v:d){v=0;for(unsigned j=0;j<8;++j)v|=uint64_t(bytes[p++])<<(j*8);}
    C::Parts parts;auto payload=bytes.subspan(p);
    if(!C::split(payload,parts)||!parts.sky.empty()||!parts.optics.empty())return false;
    out=std::move(tmp);field=payload;return true;
}
inline Snapshot encode(const Stamp& stamp,const Levels& levels){
    if(!dependency_count(stamp.center)||stamp.optics.size()!=dependency_count(stamp.center))return {};
    auto payload=C::encode_local({},{},{},{},levels);if(!payload)return {};
    auto bytes=std::make_shared<Bytes>();bytes->reserve(20+stamp.optics.size()*16+payload->size());
    bytes->insert(bytes->end(),magic.begin(),magic.end());for(auto v:stamp.center)C::put32(*bytes,uint32_t(v));
    for(const auto& d:stamp.optics)for(auto v:d)R::put64(*bytes,v);
    bytes->insert(bytes->end(),payload->begin(),payload->end());return bytes;
}
inline bool restore(std::span<const uint8_t> bytes,const Stamp& stamp,Levels& out){
    Stamp stored;std::span<const uint8_t> field;C::Parts p;
    return split(bytes,stored,field)&&stored==stamp&&C::split(field,p)&&C::restore_local(p,{},{},{},out);
}
// Worker-owned, fixed size scratch. Feed one verified chunk at a time; no
// retention of the entire vertical stack, no world access in the SIMD wave.
class Solver {
    Position center_{};size_t next_=0;
    std::array<int16_t,sx*sz> tops_{};
    std::array<uint64_t,sy*sz> open_{},direct_{};
    std::array<uint8_t,sx*sy*sz> values_{};
    Light_Block_Wave wave_{sx,sy,sz};
public:
    void reset(Position p){center_=p;next_=0;tops_.fill(Config::world_min_y-1);open_.fill(0);}
    bool add(Position p,const Chunk_Block_Grid& grid,std::span<const bool> t){
        if(next_>=dependency_count(center_)||p!=key_at(center_,next_))return false;
        if(grid.any_used_block([&](Block_ID id){return id>=t.size();}))return false;
        ++next_;
        const int ox=r+(p[0]-center_[0])*n,oz=r+(p[2]-center_[2])*n;
        const int base=p[1]*h,oy=r+base-center_[1]*h;
        const int x0=std::max(0,-ox),x1=std::min(n,sx-ox),z0=std::max(0,-oz),z1=std::min(n,sz-oz);
        const int valid_h=std::min(h,Config::world_max_y-base+1);
        const bool all_open=!grid.any_used_block([&](Block_ID id){return !t[id];});
        const bool all_closed=!all_open&&!grid.any_used_block([&](Block_ID id){return t[id];});
        const uint64_t mask=(~uint64_t{0}>>(64-(x1-x0)))<<(ox+x0);
        if(all_closed){
            for(int z=z0;z<z1;++z){auto* top=tops_.data()+(oz+z)*sx+ox+x0;
                for(int x=x0;x<x1;++x)top[x-x0]=std::max(top[x-x0],int16_t(base+valid_h-1));}
            return true;
        }
        if(all_open){
            for(int y=std::max(0,-oy);y<std::min(valid_h,sy-oy);++y)
                for(int z=z0;z<z1;++z)open_[(oy+y)*sz+oz+z]|=mask;
            return true;
        }
        std::array<Block_ID,n> row;
        std::array<uint8_t,n> transparency;
        for(int y=valid_h-1;y>=0;--y){
            const bool in=oy+y>=0&&oy+y<sy;
            for(int z=z0;z<z1;++z){
                auto* top=tops_.data()+(oz+z)*sx+ox+x0;
                // Above the halo, once all columns have a known higher roof,
                // no lower voxel in this row can change the direct sky seeds.
                if(!in&&std::all_of(top,top+(x1-x0),[&](int16_t v){return v>=base+y;}))continue;
                grid.unpack_row(y,z,row.data());uint64_t bits=0;
                for(int x=x0;x<x1;++x)transparency[x]=uint8_t(t[row[x]]);
                Light_DOD::update_sky_roof(top,transparency.data()+x0,int16_t(base+y),size_t(x1-x0));
                if(in)for(int x=x0;x<x1;++x)bits|=uint64_t(transparency[x])<<(ox+x);
                if(in)open_[(oy+y)*sz+oz+z]|=bits;
            }
        }
        return true;
    }
    bool finish(Levels& out){
        if(!dependency_count(center_)||next_!=dependency_count(center_))return false;
        direct_.fill(0);bool any=false,indirect=false;
        for(int y=0;y<sy;++y)for(int z=0;z<sz;++z){
            const auto open=open_[y*sz+z];if(!open)continue;
            const int world_y=center_[1]*h+y-r;
            const auto* top=tops_.data()+z*sx;
            const uint64_t direct=Light_DOD::direct_sky_word(top,int16_t(world_y),sx)&open;
            direct_[y*sz+z]=direct;any|=direct!=0;indirect|=(open&~direct)!=0;
        }
        if(!any){out.fill(0);return true;}
        if(!indirect){ // No shaded transparent receivers: copy only the target.
            constexpr uint64_t full=(uint64_t{1}<<n)-1;
            for(int y=0;y<h;++y)for(int z=0;z<n;++z){
                const uint64_t bits=(direct_[(y+r)*sz+z+r]>>r)&full;
                auto* row=out.data()+(y*n+z)*n;
                if(bits==full||!bits)std::fill_n(row,n,uint8_t(bits?15:0));
                else for(int x=0;x<n;++x)row[x]=uint8_t(((bits>>x)&1)*15);
            }
            return true;
        }
        wave_.reset();values_.fill(0);
        for(int y=0;y<sy;++y)for(int z=0;z<sz;++z){
            wave_.set_transparent_word(0,y,z,open_[y*sz+z]);
            wave_.seed_full_word(0,y,z,direct_[y*sz+z]);
        }
        while(!wave_.done())wave_.advance(4096,values_.data());
        for(int y=0;y<h;++y)for(int z=0;z<n;++z)
            std::copy_n(values_.data()+((y+r)*sz+z+r)*sx+r,n,out.data()+(y*n+z)*n);
        return true;
    }
};
}
