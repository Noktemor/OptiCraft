#pragma once
#include "world/lighting/Resolved_Block_Light_Cache.h"
#include "world/lighting/Resolved_Sky_Light_Cache.h"
#include "world/chunks/Chunk_Height_Map.h"
#include <atomic>

// The writer may certify a field that the simulation already computed, but
// must never mistake a partially propagated resident field for a final field.
// For the attenuating channel, a 15-cell guard shell isolates the target:
// arbitrary light <=15 at the outer shell cannot contribute to the target.
// Checking the fixed-point equation inside the shell is sufficient (every
// dependency decreases the level by one). Sky uses actual roof heights as
// the only source of level 15. The certificate performs no propagation.
namespace Light_Save_Certificate {
namespace R=Resolved_Block_Light_Cache;
namespace S=Resolved_Sky_Light_Cache;
using Levels=R::Levels;
using Position=R::D::Position;
inline constexpr int n=Config::chunk_size,h=Config::chunk_height,r=Config::max_light_level;
inline constexpr int sx=n+2*r,sy=h+2*r,sz=sx;
static_assert(r<n&&r<h&&sx<=64);
struct Layer { Chunk_Block_Grid blocks; Chunk_Light_Grid light; };
struct Roof { Chunk_Height_Map tops; R::Digest optics; };
struct Halo {
    Position center{};
    std::array<Layer,R::count> layers;
    // Missing layers have no graph vertices. Attachment and restoration
    // require that the dimension index still has no record at that key.
    uint32_t absent=0;
    // Above the 3x3x3 halo, only roofs matter. Canonical sky order, without
    // the layers at/below center+1. Empty means no complete sky certificate.
    std::vector<Roof> upper_roofs;
    bool sky_complete=false;
};
struct Snapshot {
    Chunk_Light_Grid target;
    std::shared_ptr<const Halo> halo;
};
using Snapshot_Ptr=std::shared_ptr<const Snapshot>;
// IO worker acknowledges only durably attached channels. A rejected or
// failed optional write is not success; the owner may retry later.
inline constexpr uint8_t block_saved=1, sky_saved=2, pending=0xff;
struct Receipt {
    std::atomic<uint8_t> channels{pending};
};
using Receipt_Ptr=std::shared_ptr<Receipt>;
struct Encoded { R::Snapshot block; S::Snapshot sky; };

// Zero-incoming local solution test. A live field including external light
// is accepted as a local field only when it exactly satisfies this equation.
// Strictly decreasing edges imply uniqueness, including source removal.
inline bool local_block(const Chunk_Block_Grid& blocks,const Chunk_Light_Grid& light,
                        std::span<const bool> t,std::span<const uint8_t> e,Levels& out){
    if(blocks.any_used_block([&](Block_ID id){return id>=t.size()||id>=e.size()||e[id]>15;}))return false;
    if(!blocks.any_used_block([&](Block_ID id){return e[id]!=0;}))return false; // no local cache needed
    static thread_local std::array<Block_ID,R::Levels{}.size()> ids;
    blocks.unpack(ids.data());light.unpack(out.data());
    for(auto& v:out)v&=15u;
    const auto idx=[](int x,int y,int z){return size_t((y*n+z)*n+x);};
    for(int y=0;y<h;++y)for(int z=0;z<n;++z)for(int x=0;x<n;++x){
        const auto i=idx(x,y,z);const auto id=ids[i];unsigned expected=e[id];
        if(t[id]){
            unsigned adjacent=0;
            if(x)adjacent=std::max(adjacent,unsigned(out[i-1]));
            if(x+1<n)adjacent=std::max(adjacent,unsigned(out[i+1]));
            if(z)adjacent=std::max(adjacent,unsigned(out[i-n]));
            if(z+1<n)adjacent=std::max(adjacent,unsigned(out[i+n]));
            if(y)adjacent=std::max(adjacent,unsigned(out[i-n*n]));
            if(y+1<h)adjacent=std::max(adjacent,unsigned(out[i+n*n]));
            expected=std::max(expected,adjacent?adjacent-1:0);
        }
        if(out[i]!=expected)return false;
    }
    return true;
}

// Fixed-size DOD scratch used exclusively on the IO worker. No queue, graph
// traversal, world lookups or per-voxel allocations in the check.
struct Scratch {
    static constexpr size_t volume=size_t(sx)*sy*sz;
    std::array<uint8_t,volume> open{},emission{},block{},sky{};
    std::array<int16_t,sx*sz> tops{};
    std::array<uint8_t,Levels{}.size()> packed{};
    std::array<Block_ID,n> row{};
    std::array<int8_t,n*n> roof{};
    static constexpr size_t at(int x,int y,int z){return size_t((y*sz+z)*sx+x);}
    void add(const Layer& layer,Position p,Position center,std::span<const bool> t,std::span<const uint8_t> e){
        const int ox=r+(p[0]-center[0])*n,oy=r+(p[1]-center[1])*h,oz=r+(p[2]-center[2])*n;
        const int base=p[1]*h;
        layer.light.unpack(packed.data());
        const int x0=std::max(0,-ox),x1=std::min(n,sx-ox),z0=std::max(0,-oz),z1=std::min(n,sz-oz);
        for(int y=0;y<h;++y){
            if(base+y<Config::world_min_y||base+y>Config::world_max_y)continue;
            for(int z=z0;z<z1;++z){
                layer.blocks.unpack_row(y,z,row.data());
                for(int x=x0;x<x1;++x){
                    const auto id=row[x];const bool transparent=t[id];
                    if(!transparent){auto& top=tops[size_t(oz+z)*sx+ox+x];top=std::max(top,int16_t(base+y));}
                    if(oy+y<0||oy+y>=sy)continue;
                    const auto i=at(ox+x,oy+y,oz+z);const uint8_t v=packed[size_t((y*n+z)*n+x)];
                    open[i]=uint8_t(transparent);emission[i]=e[id];block[i]=v&15u;sky[i]=v>>4;
                }
            }
        }
    }
    void add_roof(const Roof& layer,Position p,Position center){
        const int ox=r+(p[0]-center[0])*n,oz=r+(p[2]-center[2])*n;
        const int base=p[1]*h;
        layer.tops.unpack(roof);
        for(int z=std::max(0,-oz);z<std::min(n,sz-oz);++z)
            for(int x=std::max(0,-ox);x<std::min(n,sx-ox);++x){
                const int v=roof[z*n+x];if(v<0)continue;
                // Partial top layer: ignore no invalid cells silently. A
                // caller must have constructed roof maps from world cells.
                auto& top=tops[size_t(oz+z)*sx+ox+x];top=std::max(top,int16_t(base+v));
            }
    }
    bool fixed_point(bool sky_channel,Position center)const noexcept {
        const auto& values=sky_channel?sky:block;
        unsigned difference=0;
        for(int y=1;y<sy-1;++y){
            const int wy=center[1]*h+y-r;
            for(int z=1;z<sz-1;++z){
                // Inner X loop has only independent contiguous loads and a
                // reduction. The compiler can auto-vectorize it.
                for(int x=1;x<sx-1;++x){
                    const auto i=at(x,y,z);
                    uint8_t neighbour=std::max(values[i-1],values[i+1]);
                    neighbour=std::max(neighbour,values[i-sx]);
                    neighbour=std::max(neighbour,values[i+sx]);
                    neighbour=std::max(neighbour,values[i-sx*sz]);
                    neighbour=std::max(neighbour,values[i+sx*sz]);
                    const uint8_t step=uint8_t(std::max(neighbour,uint8_t{1})-1u);
                    const uint8_t seed=sky_channel?uint8_t(wy>tops[z*sx+x]?15:0):emission[i];
                    const uint8_t mask=uint8_t(0u-unsigned(open[i]));
                    const uint8_t expected=uint8_t((std::max(seed,step)&mask)|((sky_channel?0u:seed)&~mask));
                    difference|=unsigned(values[i]^expected);
                }
            }
        }
        return difference==0;
    }
    void extract(bool sky_channel,Levels& out)const noexcept {
        const auto& values=sky_channel?sky:block;
        for(int y=0;y<h;++y)for(int z=0;z<n;++z)
            std::copy_n(values.data()+at(r,y+r,z+r),n,out.data()+size_t((y*n+z)*n));
    }
};
inline Encoded certify(const Halo& halo,std::span<const bool> t,std::span<const uint8_t> e){
    Encoded result;R::Stamp stamp;stamp.center=halo.center;
    std::array<Position,R::D::count> neighbours;
    if(!R::D::neighbours(halo.center,neighbours))return result;
    if(!S::valid(halo.center)||(halo.absent&1u)||(halo.absent>>R::count))return result;
    static thread_local Scratch scratch;
    scratch.open.fill(0);scratch.emission.fill(0);scratch.block.fill(0);scratch.sky.fill(0);
    scratch.tops.fill(Config::world_min_y-1);
    for(size_t i=0;i<R::count;++i){
        const auto p=i?neighbours[i-1]:halo.center;
        if((halo.absent&(1u<<i))||p[1]<Config::world_min_chunk_y||p[1]>Config::world_max_chunk_y){
            stamp.optics[i]=Resolved_Light_Proof::no_record;
            continue;
        }
        const auto& layer=halo.layers[i];
        if(!R::fingerprint(layer.blocks,t,e,stamp.optics[i])||stamp.optics[i]==Resolved_Light_Proof::no_record)return result;
        scratch.add(layer,i?neighbours[i-1]:halo.center,halo.center,t,e);
    }
    static thread_local Levels levels;
    if(scratch.fixed_point(false,halo.center)){
        scratch.extract(false,levels);result.block=R::encode(stamp,halo.layers[0].blocks,t,e,levels);
    }
    if(!halo.sky_complete)return result;
    S::Stamp sky_stamp{halo.center,std::vector<R::Digest>(S::dependency_count(halo.center))};
    const size_t upper=size_t(std::max(0,Config::world_max_chunk_y-halo.center[1]-1))*9;
    if(halo.upper_roofs.size()!=upper)return result;
    for(size_t i=0;i<upper;++i){
        const auto p=S::key_at(halo.center,i);const auto& roof=halo.upper_roofs[i];
        if(roof.optics==Resolved_Light_Proof::no_record){
            sky_stamp.optics[i]=roof.optics;continue;
        }
        // Don't certify partial world-top summaries that contain out-of-world roofs.
        const int valid_h=std::min(h,Config::world_max_y-p[1]*h+1);
        roof.tops.unpack(scratch.roof);
        if(std::any_of(scratch.roof.begin(),scratch.roof.end(),[&](int v){return v>=valid_h;}))return result;
        scratch.add_roof(roof,p,halo.center);sky_stamp.optics[i]=roof.optics;
    }
    for(size_t i=upper;i<sky_stamp.optics.size();++i){
        const auto p=S::key_at(halo.center,i);
        if(p==halo.center)sky_stamp.optics[i]=stamp.optics[0];
        else {const auto it=std::find(neighbours.begin(),neighbours.end(),p);if(it==neighbours.end())return result;sky_stamp.optics[i]=stamp.optics[size_t(it-neighbours.begin())+1];}
    }
    if(scratch.fixed_point(true,halo.center)){
        scratch.extract(true,levels);result.sky=S::encode(sky_stamp,levels);
    }
    return result;
}
}
