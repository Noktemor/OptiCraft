#pragma once
#include "world/chunks/Chunk_Residency_Plan.h"
#include "world/generation/Structure_Silhouette.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>
#include <algorithm>
#include <optional>
#include <limits>
#include <memory>
#include <cstdlib>
#include <string_view>

namespace Chunk_Residency {
// Automatic surface hints are useful for a long view, but close gameplay
// must remain exact. Explicit 1 retains the original experimental radius;
// explicit 0 (or an invalid value) disables the proxy entirely.
enum class SurfaceProxyMode:uint8_t {Auto,Off,Force};
inline SurfaceProxyMode surface_proxy_mode()noexcept{
    static const auto mode=[](){
        const char* value=std::getenv("OPTICRAFT_ORGASM_SURFACE_PROXY");
        return !value?SurfaceProxyMode::Auto:(std::string_view(value)=="1"?SurfaceProxyMode::Force:SurfaceProxyMode::Off);
    }();
    return mode;
}
constexpr int surface_proxy_min_distance(SurfaceProxyMode mode,int radius)noexcept{
    if(mode==SurfaceProxyMode::Force&&radius>=4)return 4;
    if(mode==SurfaceProxyMode::Auto&&radius>=12)return 8;
    return std::numeric_limits<int>::max();
}
// Purely visual, approximate region sample. Not a Chunk, not a storage
// record, never a collision or lighting source. Coordinates are global so
// overlapping halo samples of adjoining tiles agree.
struct SurfaceCell {
    int16_t top=0;
    std::array<int16_t,4> neighbor{};
    std::array<std::array<int16_t,2>,4> fineNeighbor{}; // -X,+X,-Z,+Z top Y
    uint16_t material=0;
    bool water=false;
};
// Allocated for 4x4 or 8x8 region tiers. Fine samples identify exact
// per-column readiness and 16-block seams, independent of the coarse 2x2
// representative heights. The smaller tier uses only its logical prefix.
struct SuperSurfaceDetail {
    std::array<int16_t,64> columnTop{};
    std::array<std::array<int16_t,4>,64> fineTop{};
    std::array<uint8_t,64> fineWater{};
    std::array<std::array<std::array<int16_t,8>,4>,4> edgeTop{};
    std::array<std::array<uint8_t,4>,4> edgeWater{};
};
struct SurfaceStructures {
    std::vector<Structure_Silhouette::Column> columns;
};
inline bool structure_proxy_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_STRUCTURE_PROXY");
        return !v||v[0]!='0';
    }();return enabled;
}
struct SurfaceTile {
    int x=0,z=0; // base in column coordinates
    uint8_t span=1; // 1: 32x32; 2: 64x64; 4: 128x128; 8: 256x256
    std::array<SurfaceCell,4> cells{};
    std::shared_ptr<const SuperSurfaceDetail> superDetail{};
    std::shared_ptr<const SurfaceStructures> structures{};
    // Exclusions are set only by the owning chunk manager. They are copied
    // into each immutable frame, leaving other proven child columns intact.
    uint64_t excludedColumns=0;
    static constexpr uint64_t full_mask(int span)noexcept{
        return span==8?~uint64_t{0}:span==4?0xffffu:span==2?0x0fu:1u;
    }
    uint64_t coverage_mask()const noexcept{return full_mask(span)&~excludedColumns;}
    bool bounds(int cx,int cz)const noexcept{
        return cx>=x&&cz>=z&&int64_t(cx)<int64_t(x)+span&&int64_t(cz)<int64_t(z)+span;
    }
    bool contains(int cx,int cz)const noexcept{
        return bounds(cx,cz)&&(coverage_mask()&(uint64_t{1}<<((cz-z)*span+(cx-x))));
    }
    bool exclude_column(int cx,int cz)noexcept{
        if(!contains(cx,cz))return false;
        excludedColumns|=uint64_t{1}<<((cz-z)*span+(cx-x));return true;
    }
    std::pair<int,int> cellColumn(size_t i)const noexcept{
        return {x+int(i%2)*int(span)/2,z+int(i/2)*int(span)/2};
    }

};
inline void attach_structure_column(SurfaceTile& tile,Structure_Silhouette::Column column){
    if(column.empty())return;
    auto data=std::make_shared<SurfaceStructures>();data->columns.push_back(std::move(column));
    tile.structures=std::move(data);
}
template<class Lookup>
void gather_surface_structures(SurfaceTile& tile,Lookup child)noexcept{
    try{
    std::shared_ptr<SurfaceStructures> data;
    for(int dz=0;dz<tile.span;++dz)for(int dx=0;dx<tile.span;++dx){
        const auto* c=child(tile.x+dx,tile.z+dz);
        if(!c||!c->structures)continue;
        for(const auto& v:c->structures->columns){
            if(!tile.contains(v.x,v.z))continue;
            if(!data)data=std::make_shared<SurfaceStructures>();
            data->columns.push_back(v);
        }
    }
    tile.structures=std::move(data);
    }catch(...){/* Optional structure data cannot prevent terrain publication. */}
}
inline bool surface_column_retain_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_RETAIN_PROXY_COLUMNS");
        return !v||v[0]!='0';
    }();return enabled;
}
inline bool macro_surface_enabled()noexcept{
    static const bool on=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_MACRO_SURFACE");
        return !v||v[0]!='0';
    }();return on;
}
inline constexpr size_t max_surface_tiles=192;
inline bool extended_horizon_enabled()noexcept{
    static const bool on=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_EXTENDED_HORIZON");
        return !v||v[0]!='0';
    }();return on;
}
inline bool dense_horizon_enabled()noexcept{
    static const bool on=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_DENSE_HORIZON");
        return v&&v[0]!='0';
    }();return on;
}
constexpr size_t surface_tile_budget(int radius,bool extended,bool dense=false)noexcept{
    return extended?(radius>=32?(dense?192u:128u):radius>=24?96u:64u):64u;
}
struct SurfaceFrame {
    uint64_t revision=0;
    int dimension=0;
    std::vector<SurfaceTile> tiles;
    // Renderer is the only producer of acknowledgements. Tiles stay immutable.
    // Each bit belongs to this exact frame/index, never a newer reused index.
    using AckWords=std::array<uint64_t,max_surface_tiles/64>;
    mutable std::array<std::atomic<uint64_t>,max_surface_tiles/64> completed{};
    void acknowledge(size_t index)const noexcept{
        if(index<max_surface_tiles&&index<tiles.size())
            completed[index/64].fetch_or(uint64_t{1}<<(index%64),std::memory_order_release);
    }
    AckWords acknowledgements()const noexcept{
        AckWords out{};
        for(size_t i=0;i<out.size();++i)out[i]=completed[i].load(std::memory_order_acquire);
        return out;
    }
    static bool acknowledged(const AckWords& bits,size_t index)noexcept{
        return index<max_surface_tiles&&(bits[index/64]&(uint64_t{1}<<(index%64)));
    }
};
struct SurfaceHint {
    Mask priority=0;
    std::optional<SurfaceTile> preview{};
    SurfaceHint()=default;
    SurfaceHint(Mask m):priority(m){}
};

// Sampling at the globally aligned centers (-8,8,24,40) gives both adjacent
// tiles the same border pair, including for negative coordinates. Vertical
// walls are emitted on the higher side only. Water is a render-only surface.
template<class Height,class Material>
SurfaceTile sample_surface_tile(int x,int z,Height height,Material material,int sea,uint16_t waterId){
    SurfaceTile tile;tile.x=x;tile.z=z;
    constexpr int step=Config::chunk_size/2;
    std::array<int,16> grid{};
    const auto coord=[](int c,int i){return int(std::clamp(int64_t(c)*Config::chunk_size+i*step-step/2,
        int64_t(std::numeric_limits<int>::min()),int64_t(std::numeric_limits<int>::max())));};
    for(int j=0;j<4;++j)for(int i=0;i<4;++i)
        grid[j*4+i]=std::clamp(height(coord(x,i),coord(z,j)),
                               Config::world_min_y,Config::world_max_y);
    const auto top=[&](int i){return int16_t(std::max(grid[i],sea)+1);};
    for(int j=1;j<=2;++j)for(int i=1;i<=2;++i){
        const int k=j*4+i;
        auto& c=tile.cells[(j-1)*2+i-1];
        c.top=top(k);c.water=grid[k]<sea;
        c.material=c.water?waterId:material(coord(x,i),coord(z,j),grid[k]);
        c.neighbor={top(k-1),top(k+1),top(k-4),top(k+4)};
        for(size_t dir=0;dir<4;++dir)c.fineNeighbor[dir]={c.neighbor[dir],c.neighbor[dir]};
    }
    return tile;
}
// Parent requires four child columns AND their halo. It represents the highest
// sampled cell in each 32x32 quadrant (conservative silhouette). Fine edge
// heights are retained independently so the renderer can stitch a parent to
// the two 16-block faces of an adjacent fine column without a gap.
inline SurfaceCell representative(const SurfaceTile& tile)noexcept{
    auto result=tile.cells[0];bool allWater=result.water;
    for(auto c:tile.cells){if(c.top>result.top||(c.top==result.top&&result.water&&!c.water))result=c;allWater&=c.water;}
    result.water=allWater;return result;
}
template<class Lookup>
std::optional<SurfaceTile> aggregate_surface_region(int x,int z,Lookup child){
    if(x%2||z%2)return {};
    const SurfaceTile* grid[4][4]{};
    for(int j=0;j<4;++j)for(int i=0;i<4;++i){
        if((i==0||i==3)&&(j==0||j==3))continue;
        grid[j][i]=child(x+i-1,z+j-1);
        if(!grid[j][i]||grid[j][i]->span!=1)return {};
    }
    SurfaceTile tile;tile.x=x;tile.z=z;tile.span=2;
    for(int j=1;j<=2;++j)for(int i=1;i<=2;++i){
        auto& c=tile.cells[(j-1)*2+i-1];c=representative(*grid[j][i]);
        const std::array<const SurfaceTile*,4> adj{grid[j][i-1],grid[j][i+1],grid[j-1][i],grid[j+1][i]};
        for(size_t d=0;d<4;++d)c.neighbor[d]=representative(*adj[d]).top;
        c.fineNeighbor[0]={adj[0]->cells[1].top,adj[0]->cells[3].top};
        c.fineNeighbor[1]={adj[1]->cells[0].top,adj[1]->cells[2].top};
        c.fineNeighbor[2]={adj[2]->cells[2].top,adj[2]->cells[3].top};
        c.fineNeighbor[3]={adj[3]->cells[0].top,adj[3]->cells[1].top};
    }
    gather_surface_structures(tile,child);
    return tile;
}

// Four parent-sized quadrants, each represented by its highest fine cell.
// Require all 16 columns and their adjacent cross halo (never fabricate a
// seam from a missing sample). Keep the exact-child surface levels and
// fine border heights so an exact mesh can replace only its own column.
template<class Lookup>
std::optional<SurfaceTile> aggregate_super_surface_region(int x,int z,Lookup child,int span=4){
    if((span!=4&&span!=8)||x%span||z%span)return {};
    const int side=span+2,half=span/2;
    const SurfaceTile* grid[10][10]{};
    for(int j=0;j<side;++j)for(int i=0;i<side;++i){
        if((i==0||i==side-1)&&(j==0||j==side-1))continue;
        grid[j][i]=child(x+i-1,z+j-1);
        if(!grid[j][i]||grid[j][i]->span!=1)return {};
    }
    auto detail=std::make_shared<SuperSurfaceDetail>();
    SurfaceTile tile;tile.x=x;tile.z=z;tile.span=uint8_t(span);
    for(int dz=0;dz<span;++dz)for(int dx=0;dx<span;++dx){
        const auto& column=*grid[dz+1][dx+1];
        const size_t k=dz*span+dx;
        detail->columnTop[k]=representative(column).top;
        for(size_t c=0;c<4;++c){
            detail->fineTop[k][c]=column.cells[c].top;
            if(column.cells[c].water)detail->fineWater[k]|=uint8_t(1u<<c);
        }
    }
    for(int qz=0;qz<2;++qz)for(int qx=0;qx<2;++qx){
        const size_t q=qz*2+qx;const int bx=1+qx*half,bz=1+qz*half;
        auto& out=tile.cells[q];out=representative(*grid[bz][bx]);
        bool allWater=out.water;
        for(int dz=0;dz<half;++dz)for(int dx=0;dx<half;++dx){
            auto c=representative(*grid[bz+dz][bx+dx]);
            if(c.top>out.top||(c.top==out.top&&out.water&&!c.water))out=c;
            allWater&=c.water;
        }
        out.water=allWater;
        for(size_t d=0;d<4;++d){
            for(int k=0;k<span;++k){
                const SurfaceCell* c=nullptr;
                switch(d){
                case 0:c=&grid[bz+k/2][bx-1]->cells[1+2*(k%2)];break;
                case 1:c=&grid[bz+k/2][bx+half]->cells[2*(k%2)];break;
                case 2:c=&grid[bz-1][bx+k/2]->cells[2+k%2];break;
                default:c=&grid[bz+half][bx+k/2]->cells[k%2];break;
                }
                detail->edgeTop[q][d][k]=c->top;
                if(c->water)detail->edgeWater[q][d]|=uint8_t(1u<<k);
            }
            out.neighbor[d]=*std::max_element(detail->edgeTop[q][d].begin(),detail->edgeTop[q][d].begin()+span);
        }
    }
    tile.superDetail=std::move(detail);
    gather_surface_structures(tile,child);
    return tile;
}
constexpr size_t super_quadrant(int x,int z,int span=4)noexcept {return size_t((z/(span/2))*2+x/(span/2));}
constexpr size_t super_column(int x,int z,int span=4)noexcept {return size_t(z*span+x);}
constexpr uint64_t super_quadrant_mask(int span,size_t q)noexcept{
    const int half=span/2,bx=int(q%2)*half,bz=int(q/2)*half;
    uint64_t mask=0;const uint64_t row=(uint64_t{1}<<half)-1u;
    for(int z=0;z<half;++z)mask|=row<<((bz+z)*span+bx);
    return mask;
}
inline float super_fine_height(const SuperSurfaceDetail& detail,size_t column,size_t fine)noexcept{
    return float(detail.fineTop[column][fine])-((detail.fineWater[column]&(1u<<fine))?.125f:0.f);
}
inline float super_edge_height(const SuperSurfaceDetail& detail,size_t quadrant,size_t direction,size_t segment)noexcept{
    return float(detail.edgeTop[quadrant][direction][segment])-((detail.edgeWater[quadrant][direction]&(1u<<segment))?.125f:0.f);
}

}
