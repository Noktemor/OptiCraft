#pragma once
#include "world/chunks/Orgasm_Far_Horizon.h"
#include <span>
#include <bit>
namespace Chunk_Residency {
// Independent render-only cuboid tops, in world block coordinates. The
// footprint is a partition of the original horizon, never a gameplay voxel.
struct Far_Voxel_Patch {
    int x,z,w,d; float top; uint16_t material; bool water:1; bool caveFloor:1=false; uint8_t waterDepth=0;
};
// Visual depth uses already available analytic terrain underneath sea level.
// 0 is unspecified (e.g. inland rivers whose bed was not sampled).
constexpr uint8_t far_water_depth_band(float depth) noexcept {
    return depth<=0.f?0:depth<=2.f?1:depth<=5.f?2:depth<=10.f?3:depth<=19.f?4:depth<=35.f?5:6;
}
constexpr float far_water_light_tag(uint8_t band) noexcept {return band?320.f+band:256.f;}
inline bool far_water_depth_enabled() noexcept {
    static const bool enabled=[]{
        for(const char* name:{"OPTICRAFT_ORGASM_FAR_WATER_DEPTH","OPTICRAFT_ORGASM_FAR_WATER_SHADING","OPTICRAFT_ORGASM_FAR_SHADING"})
            if(const char* v=std::getenv(name);v&&v[0]=='0')return false;
        return true;
    }();return enabled;
}
static_assert(sizeof(Far_Voxel_Patch)==24);
inline bool far_voxels_enabled() noexcept {
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_VOXELS");
        return !v||v[0]!='0';
    }();return enabled;
}
inline bool far_continuous_enabled() noexcept {
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_CONTINUOUS");
        return !v||v[0]!='0';
    }();return enabled;
}
inline int far_voxel_subdivisions(const Far_Horizon_Frame& f,const Far_Horizon_Cell& c) noexcept {
    const int distance=far_horizon_distance(f.centerX,f.centerZ,c.x,c.z,c.w,c.d);
    return std::max(int(c.detailN),far_horizon_voxel_subdivisions(distance,f.fine,f.middleDetail));
}
inline Far_Voxel_Patch far_voxel_patch(const Far_Horizon_Frame& f,
        const Far_Horizon_Cell& c,int i,int j) noexcept {
    const int n=far_voxel_subdivisions(f,c);
    constexpr int size=Config::chunk_size;
    const int w=c.w*size/n,d=c.d*size/n;
    const int coarseDistance=far_horizon_distance(f.centerX,f.centerZ,c.x,c.z,c.w,c.d);
    const int ordinaryN=far_horizon_voxel_subdivisions(coarseDistance,f.fine,f.middleDetail);
    const int distance=f.refined&&c.detailN>ordinaryN?
        far_horizon_distance(f.detailCenterX,f.detailCenterZ,c.x,c.z,c.w,c.d):coarseDistance;
    const int baseStep=distance<16?1:distance<32?2:distance<64?4:distance<128?8:16;
    const int step=(c.reliefDetail||c.shoreDetail)?std::max(1,baseStep/2):baseStep;
    const float u=(i+.5f)/n,v=(j+.5f)/n;
    const auto& h=c.terrain;
    const size_t slot=size_t(j)*n+i;
    const bool extended=n>8&&c.fineOffset!=UINT32_MAX&&size_t(c.fineOffset)+slot<f.fineSamples.size();
    const bool sampled=c.detailN==n&&(n<=8||extended);
    const auto sample=extended?f.fineSamples[size_t(c.fineOffset)+slot]:
        n<=8?Far_Surface_Sample{c.detailHeight[slot],c.detailMaterial[slot]}:Far_Surface_Sample{};
    float terrain=sampled?float(sample.height):(1-v)*((1-u)*h[0]+u*h[1])+v*((1-u)*h[2]+u*h[3]);
    const size_t cutAt=size_t(c.fineOffset)+slot;
    const bool cave=extended&&sample.material!=f.waterId&&cutAt<f.entranceFloor.size()&&
        f.entranceFloor[cutAt]!=std::numeric_limits<int16_t>::min();
    if(cave)terrain=float(f.entranceFloor[cutAt]);
    const bool inland=sampled&&sample.material==f.waterId;
    const bool water=inland||terrain<f.sea;
    const float top=water?std::max(float(f.sea),terrain)+1.f-.125f:float(std::clamp(
        int(std::floor((terrain+1.f)/step+.5f))*step,f.sea+1,Config::world_max_y+1));
    const uint8_t depth=water&&far_water_depth_enabled()?far_water_depth_band(float(f.sea)-terrain):0;
    return {c.x*size+i*w,c.z*size+j*d,w,d,top,water?f.waterId:(cave?f.entranceMaterial:(sampled?sample.material:c.material)),water,cave,depth};
}
// Complete sampled cells need no interpolation. Prepare their shape and
// distance-dependent terrace once; preserve the direct patch contract.
inline bool fill_far_sampled_cell(const Far_Horizon_Frame& f,const Far_Horizon_Cell& c,int n,
        std::span<Far_Voxel_Patch> out)noexcept{
    const size_t count=size_t(n)*n;
    if(n<=0||n>32||c.detailN!=n||out.size()!=count||
       (n>8&&(c.fineOffset==UINT32_MAX||size_t(c.fineOffset)+count>f.fineSamples.size())))return false;
    constexpr int size=Config::chunk_size;
    const int w=c.w*size/n,d=c.d*size/n,x0=c.x*size,z0=c.z*size;
    const int coarseDistance=far_horizon_distance(f.centerX,f.centerZ,c.x,c.z,c.w,c.d);
    const int ordinaryN=far_horizon_voxel_subdivisions(coarseDistance,f.fine,f.middleDetail);
    const int distance=f.refined&&c.detailN>ordinaryN?
        far_horizon_distance(f.detailCenterX,f.detailCenterZ,c.x,c.z,c.w,c.d):coarseDistance;
    const int baseShift=distance<16?0:distance<32?1:distance<64?2:distance<128?3:4;
    const int shift=c.reliefDetail||c.shoreDetail?std::max(0,baseShift-1):baseShift;
    const int step=1<<shift;
    const bool extended=n>8,depthEnabled=far_water_depth_enabled();
    for(int j=0;j<n;++j)for(int i=0;i<n;++i){
        const size_t slot=size_t(j)*n+i,cutAt=size_t(c.fineOffset)+slot;
        const auto sample=extended?f.fineSamples[cutAt]:Far_Surface_Sample{c.detailHeight[slot],c.detailMaterial[slot]};
        const bool cave=extended&&sample.material!=f.waterId&&cutAt<f.entranceFloor.size()&&
            f.entranceFloor[cutAt]!=std::numeric_limits<int16_t>::min();
        const int terrain=cave?int(f.entranceFloor[cutAt]):int(sample.height);
        const bool water=sample.material==f.waterId||terrain<f.sea;
        const float top=water?float(std::max(f.sea,terrain))+1.f-.125f:
            float(std::clamp(((terrain+1+step/2)>>shift)*step,f.sea+1,Config::world_max_y+1));
        const uint8_t depth=water&&depthEnabled?far_water_depth_band(float(f.sea)-float(terrain)):0;
        out[slot]={x0+i*w,z0+j*d,w,d,top,water?f.waterId:(cave?f.entranceMaterial:sample.material),water,cave,depth};
    }
    return true;
}
// Merge only exact-equal flat top faces within one adaptive cell. The
// callback receives the original patch and its rectangle multiplier so UV
// repetition remains at the original scale, not the merged rectangle size.
// Render-only shelter strength derived from the same terraces. No new
// worldgen samples, no changes to voxel heights or authoritative light.
template<class Lookup>
uint8_t far_voxel_top_shelter(std::span<const Far_Voxel_Patch> grid,int n,int i,int j,Lookup lookup) noexcept {
    const auto& p=grid[j*n+i];
    if(p.water||p.caveFloor)return 0;
    uint8_t mask=0;
    const auto add=[&](const Far_Voxel_Patch& q,int extent,uint8_t bit){
        if(q.water)return;
        const float rise=q.top-p.top;
        if(rise>=std::max(1.f,float(extent)*.25f))mask|=bit;
    };
    const auto edge=[&](int x,int z,int extent,uint8_t bit){
        Far_Voxel_Patch q{};if(lookup(x,z,q))add(q,extent,bit);
    };
    if(i>0)add(grid[j*n+i-1],p.w,1);else edge(p.x-1,p.z+p.d/2,p.w,1);
    if(i+1<n)add(grid[j*n+i+1],p.w,2);else edge(p.x+p.w,p.z+p.d/2,p.w,2);
    if(j>0)add(grid[(j-1)*n+i],p.d,4);else edge(p.x+p.w/2,p.z-1,p.d,4);
    if(j+1<n)add(grid[(j+1)*n+i],p.d,8);else edge(p.x+p.w/2,p.z+p.d,p.d,8);
    return mask;
}
constexpr float far_shelter_light_tag(uint8_t mask,int extent) noexcept {
    if(!mask||extent<1||extent>16||(extent&(extent-1)))return 240.f;
    int level=0;for(;extent>1;extent>>=1)++level;
    return 330.f+16.f*level+mask;
}
template<bool WithShelter,class Emit>
size_t far_voxel_greedy_tops_impl(std::span<const Far_Voxel_Patch> grid,int n,Emit emit,
                                std::span<const uint8_t> shelter){
    std::array<uint64_t,16> used{};size_t count=0;
    static const bool rowMaskEnabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_GREEDY_ROW_MASK");return !v||v[0]!='0';
    }();
    const bool rowMask=rowMaskEnabled&&n<=32&&n>0&&!(n&(n-1));
    const auto marked=[&](size_t k){return (used[k>>6]&(uint64_t{1}<<(k&63)))!=0;};
    const auto mark=[&](size_t k){used[k>>6]|=uint64_t{1}<<(k&63);};
    for(int j=0;j<n;++j)for(int i=0;i<n;++i){
        if(marked(j*n+i))continue;
        const auto& p=grid[j*n+i];
        const auto equal=[&](int x,int z){
            const auto& q=grid[z*n+x];
            return !marked(z*n+x)&&q.top==p.top&&q.material==p.material&&q.water==p.water&&q.caveFloor==p.caveFloor&&q.waterDepth==p.waterDepth&&q.w==p.w&&q.d==p.d&&
                (!WithShelter||shelter[z*n+x]==shelter[j*n+i]);
        };
        int w=1,d=1;
        while(i+w<n&&equal(i+w,j))++w;
        while(j+d<n){
            bool row=true;for(int k=0;k<w;++k)if(!equal(i+k,j+d)){row=false;break;}
            if(!row)break;++d;
        }
        if(rowMask){
            // The aligned power-of-two row fits in one 64-bit word.
            const uint64_t mask=(uint64_t{1}<<w)-1;
            for(int z=0;z<d;++z){const auto k=size_t(j+z)*n+i;used[k>>6]|=mask<<(k&63);}
        }else for(int z=0;z<d;++z)for(int x=0;x<w;++x)mark((j+z)*n+i+x);
        emit(p,w,d);++count;
    }
    return count;
}
template<class Emit>
size_t far_voxel_greedy_tops(std::span<const Far_Voxel_Patch> grid,int n,Emit emit,
                           std::span<const uint8_t> shelter={}){
    if(!shelter.empty()&&shelter.size()==grid.size())
        return far_voxel_greedy_tops_impl<true>(grid,n,emit,shelter);
    return far_voxel_greedy_tops_impl<false>(grid,n,emit,{});
}
inline int far_voxel_column(int x) noexcept {
    constexpr int s=Config::chunk_size;
    return x>=0?x/s:(x+1)/s-1;
}
template<class Owner> 
inline bool far_voxel_at(const Far_Horizon_Frame& f,Owner owner,int x,int z,Far_Voxel_Patch& p) noexcept {
    const auto k=owner(far_voxel_column(x),far_voxel_column(z));
    if(k<0)return false;
    const auto& c=f.cells[size_t(k)];
    const int n=far_voxel_subdivisions(f,c),s=Config::chunk_size;
    p=far_voxel_patch(f,c,(x-c.x*s)/(c.w*s/n),(z-c.z*s)/(c.d*s/n));return true;
}
// Split a vertical wall at adjacent patch boundaries; only the higher side
// owns the visible face. Equal heights never emit duplicate internal faces.
template<class Lookup,class Emit>
inline void far_voxel_wall_lookup(const Far_Voxel_Patch& p,int dir,Lookup& lookup,Emit& emit){
    const bool alongZ=dir<2;
    int pos=alongZ?p.z:p.x;
    const int end=pos+(alongZ?p.d:p.w);
    while(pos<end){
        const int x=dir==0?p.x-1:dir==1?p.x+p.w:pos;
        const int z=dir==2?p.z-1:dir==3?p.z+p.d:pos;
        Far_Voxel_Patch q{};
        const bool neighbor=lookup(x,z,q);
        const int next=neighbor?std::min(end,alongZ?q.z+q.d:q.x+q.w):end;
        const float low=neighbor?q.top:float(Config::world_min_y);
        if(low<p.top)emit(dir,pos,next,low);
        pos=next;
    }
}
template<class Lookup,class Emit>
inline void far_voxel_walls_lookup(const Far_Voxel_Patch& p,Lookup lookup,Emit emit){
    for(int dir=0;dir<4;++dir)far_voxel_wall_lookup(p,dir,lookup,emit);
}
// All patches of a single cell are a regular rectangular partition. Interior
// neighbors have the same extent and are contiguous in the local row-major
// cache; only cell boundaries require the variable-width global lookup.
template<class Lookup,class Emit>
inline void far_voxel_grid_walls(std::span<const Far_Voxel_Patch> grid,int n,int i,int j,Lookup lookup,Emit emit){
    const int k=j*n+i;
    const auto& p=grid[k];
    const auto internal=[&](int dir,int neighbor){
        const float low=grid[neighbor].top;
        if(low<p.top){
            const bool alongZ=dir<2;
            const int pos=alongZ?p.z:p.x;
            emit(dir,pos,pos+(alongZ?p.d:p.w),low);
        }
    };
    if(i>0)internal(0,k-1);else far_voxel_wall_lookup(p,0,lookup,emit);
    if(i+1<n)internal(1,k+1);else far_voxel_wall_lookup(p,1,lookup,emit);
    if(j>0)internal(2,k-n);else far_voxel_wall_lookup(p,2,lookup,emit);
    if(j+1<n)internal(3,k+n);else far_voxel_wall_lookup(p,3,lookup,emit);
}
template<class Owner,class Emit>
inline void far_voxel_walls(const Far_Horizon_Frame& f,const Far_Voxel_Patch& p,Owner owner,Emit emit){
    far_voxel_walls_lookup(p,[&](int x,int z,Far_Voxel_Patch& q){return far_voxel_at(f,owner,x,z,q);},emit);
}
// Immutable, dense, flat patch cache for one visual revision. Every lookup
// reproduces the same patch; no per-face interpolation or height quantization.
struct Far_Voxel_Lookup_Plan{
    uint16_t w=0,d=0;
    uint8_t shiftW=255,shiftD=255;
    static Far_Voxel_Lookup_Plan make(const Far_Horizon_Cell& c,int n)noexcept{
        constexpr int s=Config::chunk_size;
        const unsigned w=unsigned(c.w*s/n),d=unsigned(c.d*s/n);
        return {uint16_t(w),uint16_t(d),
                std::has_single_bit(w)?uint8_t(std::countr_zero(w)):uint8_t(255),
                std::has_single_bit(d)?uint8_t(std::countr_zero(d)):uint8_t(255)};
    }
    int i(int offset)const noexcept{return shiftW!=255&&offset>=0?(offset>>shiftW):offset/w;}
    int j(int offset)const noexcept{return shiftD!=255&&offset>=0?(offset>>shiftD):offset/d;}
};
struct Far_Voxel_Patch_Cache {
    struct Range {uint32_t first=0;uint8_t n=0;Far_Voxel_Lookup_Plan plan{};};
    static_assert(sizeof(Range)<=12);
    std::vector<Range> ranges;
    std::vector<Far_Voxel_Patch> patches;
    void build(const Far_Horizon_Frame& f,std::stop_token stop={}){
        ranges.resize(f.cells.size());
        size_t total=0;
        for(size_t i=0;i<f.cells.size();++i){
            const int n=far_voxel_subdivisions(f,f.cells[i]);
            ranges[i]={uint32_t(total),uint8_t(n),Far_Voxel_Lookup_Plan::make(f.cells[i],n)};total+=size_t(n)*n;
        }
        patches.resize(total);
        static const bool sampledGrid=[]{
            const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SAMPLED_GRID");return !v||v[0]!='0';
        }();
        for(size_t k=0;k<f.cells.size();++k){
            if(stop.stop_requested())return;
            const auto& c=f.cells[k];const auto r=ranges[k];
            if(sampledGrid&&fill_far_sampled_cell(f,c,r.n,
                    std::span<Far_Voxel_Patch>(patches).subspan(r.first,size_t(r.n)*r.n)))continue;
            for(int j=0;j<r.n;++j)for(int i=0;i<r.n;++i)
                patches[r.first+j*r.n+i]=far_voxel_patch(f,c,i,j);
        }
    }
    std::span<const Far_Voxel_Patch> grid(size_t k)const noexcept{
        const auto r=ranges[k];return {patches.data()+r.first,size_t(r.n)*r.n};
    }
    template<class Owner>
    bool at(const Far_Horizon_Frame& f,Owner owner,int x,int z,Far_Voxel_Patch& p)const noexcept{
        const auto k=owner(far_voxel_column(x),far_voxel_column(z));
        if(k<0)return false;
        const auto& c=f.cells[size_t(k)];const auto r=ranges[size_t(k)];
        constexpr int s=Config::chunk_size;
        static const bool plannedLookup=[]{
            const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_PLANNED_LOOKUP");return !v||v[0]!='0';
        }();
        const int dx=x-c.x*s,dz=z-c.z*s;
        const int i=plannedLookup?r.plan.i(dx):dx/(c.w*s/r.n),
                  j=plannedLookup?r.plan.j(dz):dz/(c.d*s/r.n);
        p=patches[r.first+j*r.n+i];return true;
    }
};
}
