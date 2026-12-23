#pragma once
#include <bit>
#include "utils/configs/Config_World.h"
#include "world/chunks/Orgasm_Far_Sky.h"
#include "world/chunks/Orgasm_Far_Entrance.h"
#include "world/chunks/Orgasm_Far_Settlement.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace Chunk_Residency {
inline bool far_horizon_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_HORIZON");
        return !v||v[0]!='0';
    }();return enabled;
}
inline constexpr int far_horizon_side=500;
inline constexpr int far_horizon_protected_radius=3;
inline bool far_section_mask_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SECTION_MASK");return !v||v[0]!='0';}();
    return enabled;
}
inline bool far_vertical_below_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_VERTICAL_BELOW");return !v||v[0]!='0';}();
    return enabled&&far_section_mask_enabled();
}
inline int far_below_cutoff(int playerSection,int nearRadius)noexcept{
    if(!far_vertical_below_enabled()||nearRadius>128||nearRadius<0)return INT32_MIN;
    return std::max(Config::world_min_chunk_y,playerSection-1);
}
// Preserve the old whole-section safety band when feet are near the
// boundary or descending. At a high stationary position the next lower
// section can be tens of blocks below the body, outside interaction and
// forecast margin; let its visual-only surface stay continuous.
inline bool far_adaptive_below_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_ADAPTIVE_BELOW");return !v||v[0]!='0';
    }();return enabled;
}
inline int far_below_cutoff_at(int playerSection,int nearRadius,float feetY,float velocityY,float lead)noexcept{
    const int old=far_below_cutoff(playerSection,nearRadius);
    if(old==INT32_MIN||!far_adaptive_below_enabled()||!std::isfinite(feetY)||
       !std::isfinite(velocityY)||!std::isfinite(lead))return old;
    const double local=double(feetY)-double(playerSection)*Config::chunk_height;
    if(local<0.0||local>=Config::chunk_height)return old;
    // At least 16 blocks of separation from the entire section and the
    // predicted downward travel. No visual sample can supply collision.
    const double margin=16.05+std::max(0.0,-double(velocityY))*std::clamp(double(lead),.35,2.0);
    return local>=margin?std::max(old,playerSection):old;
}
// A bounded, visual-only hold for a previously verified natural surface
// undergoing liquid simulation before its first drawable mesh. Not proof of
// unmodified storage and never admitted into the authoritative chunk plan.
struct Far_Protected_Holds {
    int x=0,z=0;uint64_t bits=0;
    static constexpr int radius=far_horizon_protected_radius,side=2*radius+1;
    bool contains(int cx,int cz)const noexcept{
        const int64_t dx=int64_t(cx)-x+radius,dz=int64_t(cz)-z+radius;
        return dx>=0&&dz>=0&&dx<side&&dz<side&&(bits&(uint64_t{1}<<(dz*side+dx)));
    }
    void set(int cx,int cz)noexcept{
        const int64_t dx=int64_t(cx)-x+radius,dz=int64_t(cz)-z+radius;
        if(dx>=0&&dz>=0&&dx<side&&dz<side)bits|=uint64_t{1}<<(dz*side+dx);
    }
    void erase(int cx,int cz)noexcept{
        const int64_t dx=int64_t(cx)-x+radius,dz=int64_t(cz)-z+radius;
        if(dx>=0&&dz>=0&&dx<side&&dz<side)bits&=~(uint64_t{1}<<(dz*side+dx));
    }
    void recenter(int cx,int cz)noexcept{
        if(cx==x&&cz==z)return;const auto old=*this;x=cx;z=cz;bits=0;
        for(int dz=-radius;dz<=radius;++dz)for(int dx=-radius;dx<=radius;++dx)
            if(old.contains(cx+dx,cz+dz))set(cx+dx,cz+dz);
    }
};
inline constexpr float far_horizon_projection=far_horizon_side/2.f*Config::chunk_size*1.414214f+512.f;
// Render-only owner evidence for the near window. The renderer subtracts
// local previews and already-published exact sections before uploading it.
struct Far_Horizon_Window {
    int x=0,z=0,side=0;
    std::vector<uint32_t> bits;
    // A separate render-only permission: unknown/refined columns can show
    // sections well below the player, but never the interaction band.
    int belowExclusive=INT32_MIN;
    std::vector<uint32_t> belowBits;
    bool bounds(int cx,int cz)const noexcept{return cx>=x&&cz>=z&&int64_t(cx)<int64_t(x)+side&&int64_t(cz)<int64_t(z)+side;}
    size_t index(int cx,int cz)const noexcept{return size_t(cz-z)*side+cx-x;}
    bool contains(int cx,int cz)const noexcept{
        if(!bounds(cx,cz))return false;const auto i=index(cx,cz);return i/32<bits.size()&&(bits[i/32]&(uint32_t{1}<<(i%32)));
    }
    void set(int cx,int cz)noexcept{if(bounds(cx,cz)){const auto i=index(cx,cz);bits[i/32]|=uint32_t{1}<<(i%32);}}
    void erase(int cx,int cz)noexcept{if(bounds(cx,cz)){const auto i=index(cx,cz);bits[i/32]&=~(uint32_t{1}<<(i%32));}}
    bool below_only(int cx,int cz)const noexcept{
        if(!bounds(cx,cz))return false;
        const auto i=index(cx,cz);return i/32<belowBits.size()&&(belowBits[i/32]&(uint32_t{1}<<(i%32)));
    }
    bool allows_below(int cx,int cy,int cz)const noexcept{
        return cy<belowExclusive&&below_only(cx,cz);
    }
    void mark_below(int cx,int cz)noexcept{
        if(!bounds(cx,cz))return;
        const auto i=index(cx,cz);if(i/32<belowBits.size())belowBits[i/32]|=uint32_t{1}<<(i%32);
    }
};
struct Far_Horizon_Tree {int x,y,z;uint8_t species,variant;};
struct Far_Surface_Sample {int16_t height;uint16_t material;};
struct Far_Horizon_Cell {
    int x=0,z=0;uint16_t w=0,d=0; // half-open in column coordinates
    // NW, NE, SW, SE. Heights are world-block top faces.
    std::array<int16_t,4> top{},terrain{};
    uint16_t material=0;bool water=false;
    uint8_t detailN=0;
    uint32_t fineOffset=UINT32_MAX;
    std::array<int16_t,64> detailHeight{};
    std::array<uint16_t,64> detailMaterial{};
    uint32_t firstTree=0;uint16_t treeCount=0;bool treeRefined=false,reliefDetail=false,shoreDetail=false,materialDetail=false;
    uint8_t baseTreeSpacing=0;bool baseTreeComplete=false;
    uint16_t woodlandCount=0,woodlandQueries=0;bool woodlandComplete=false;
};
struct Far_Horizon_Frame;
// One previous view's dropped exact terrain samples, bounded and independent
// of the previous frame. No retained renderer mesh, tree/sky data or chain.
struct Far_Turn_History {
    struct Range {uint32_t offset=UINT32_MAX;uint8_t n=0;};
    static constexpr size_t maxSamples=65536;
    const Far_Horizon_Frame* source=nullptr;
    int centerX=0,centerZ=0;bool hydrology=true;
    std::vector<Range> ranges;
    std::vector<Far_Surface_Sample> samples;
};
struct Far_Horizon_Frame {
    int centerX=0,centerZ=0,sea=0;
    uint16_t waterId=0;bool fine=true,middleDetail=true,outerDetail=true;
    uint32_t coveredColumns=0,refinedSamples=0,reusedSamples=0,requestedSamples=0;
    uint32_t coarseReusedCells=0,coarseReusedSamples=0;
    uint32_t carriedCells=0,carriedSamples=0;
    uint32_t baseTreeQueries=0,baseTreeReusedCells=0,baseTreeReusedTrees=0;
    uint64_t coarseOwner=0,coarseGeneration=0;
    bool coarseHydrology=false,coarseRepresentative=false,coarseTreeSampling=false;
    uint32_t reliefSamples=0,reliefReusedSamples=0,shoreSamples=0,shoreReusedSamples=0,materialSamples=0,materialReusedSamples=0;
    uint32_t riverSamples=0,riverReusedSamples=0,riverSampleQueries=0,riverReusedQueries=0;
    uint32_t extraTrees=0,treeFreshQueries=0,treeReusedCells=0;
    uint32_t woodlandTrees=0,woodlandFreshQueries=0,woodlandReusedCells=0;bool refined=false,refinementHydrology=true,landmarksReady=false;
    int detailCenterX=0,detailCenterZ=0,detailViewOctant=-1;
    bool detailViewSensitive=false;
    std::shared_ptr<const Far_Horizon_Frame> coarseSource;
    std::vector<Far_Surface_Sample> fineSamples;
    std::vector<uint64_t> riverMasks; // exact sampled coarse footprints, indexed by cell
    std::shared_ptr<const Far_Turn_History> turnHistory;
    uint32_t historyReusedSamples=0,historyStoredSamples=0,historyBytes=0;
    std::vector<std::shared_ptr<const Far_Entrance_Tile>> entranceTiles;
    std::vector<int16_t> entranceFloor;
    uint32_t entranceFreshTiles=0,entranceReusedTiles=0,entranceCutPatches=0;
    uint16_t entranceMaterial=0;
    std::vector<Far_Horizon_Cell> cells;
    std::vector<Far_Horizon_Tree> trees;
    std::shared_ptr<const Far_Sky_Frame> sky;
    std::shared_ptr<const Far_Settlement_Frame> settlements;
};
// The renderer may prepare an immutable CPU-only loading mesh directly
// from the producer's result. No GPU object or game-owned chunk crosses
// this callback.
using Far_Loading_Mesh_Sink=std::function<void(std::shared_ptr<const Far_Horizon_Frame>,std::stop_token)>;
inline bool far_fine_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_FINE");return !v||v[0]!='0';
    }();return enabled;
}
inline bool far_middle_detail_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_MIDDLE_DETAIL");return !v||v[0]!='0';
    }();return enabled;
}
constexpr int far_horizon_voxel_subdivisions(int distance,bool fine=true,bool middleDetail=true)noexcept{
    return fine?(distance<8?8:distance<(middleDetail?64:32)?4:2):(distance<16?4:distance<128?2:1);
}
inline bool far_outer_detail_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_OUTER_DETAIL");return !v||v[0]!='0';
    }();return enabled;
}
constexpr int far_horizon_detail_radius(bool fine,bool middleDetail,bool outerDetail=false)noexcept{
    return fine&&middleDetail?(outerDetail?far_horizon_side/2+1:64):32;
}
inline bool far_outer_trees_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_OUTER_TREES");return !v||v[0]!='0';
    }();return enabled;
}
constexpr int far_horizon_stride(int distance)noexcept{
    return distance<16?1:distance<32?2:distance<64?4:distance<128?8:16;
}
inline int far_horizon_distance(int cx,int cz,int x,int z,int w,int d)noexcept{
    const int dx=cx<x?x-cx:cx>=x+w?cx-(x+w-1):0;
    const int dz=cz<z?z-cz:cz>=z+d?cz-(z+d-1):0;
    return std::max(dx,dz);
}
// Pure, immutable rendering data; no block, light, persistence or collision
// admission. Every column in the half-open 500x500 square belongs to one cell.
template<class Detail>
auto far_surface_detail(Detail& detail,int x,int z,int footprint){
    if constexpr(std::is_invocable_v<Detail,int,int,int>)return detail(x,z,footprint);
    else return detail(x,z);
}
// A caller that supplies an unchanged, deterministic source policy can
// reuse overlapping immutable base surface samples. Identity is mandatory.
struct Far_Horizon_Base_Reuse {
    std::shared_ptr<const Far_Horizon_Frame> previous;
    uint64_t owner=0,generation=0;
    bool hydrology=false,treeSampling=false;
};
inline bool far_base_reuse_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_BASE_REUSE");return !v||v[0]!='0';
    }();return enabled;
}
inline bool far_base_tree_reuse_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_BASE_TREE_REUSE");return !v||v[0]!='0';
    }();return enabled;
}
template<class Height,class Material,class Detail=std::nullptr_t,class Tree=std::nullptr_t,class Sky=std::nullptr_t,class Settlements=std::nullptr_t>
std::shared_ptr<const Far_Horizon_Frame> build_far_horizon(int cx,int cz,Height height,Material material,
    int sea,uint16_t waterId,std::stop_token stop={},Detail detail=nullptr,Tree tree=nullptr,Sky sky=nullptr,Settlements settlements=nullptr,bool useDetailedRepresentative=false,Far_Horizon_Base_Reuse reuse={}){
    constexpr int half=far_horizon_side/2;
    constexpr int safe=(std::numeric_limits<int>::max()/Config::chunk_size)-1024;
    if(std::abs(int64_t(cx))>safe||std::abs(int64_t(cz))>safe)return {};
    const int minX=cx-half,minZ=cz-half,maxX=cx+half,maxZ=cz+half;
    auto frame=std::make_shared<Far_Horizon_Frame>();frame->centerX=cx;frame->centerZ=cz;frame->sea=sea;frame->waterId=waterId;frame->fine=far_fine_enabled();frame->middleDetail=far_middle_detail_enabled();frame->outerDetail=far_outer_detail_enabled();
    frame->coarseOwner=reuse.owner;frame->coarseGeneration=reuse.generation;
    frame->coarseHydrology=reuse.hydrology;frame->coarseRepresentative=useDetailedRepresentative;frame->coarseTreeSampling=reuse.treeSampling;
    frame->cells.reserve(8192);
    std::unordered_map<uint64_t,int> cache;cache.reserve(16384);
    const auto keyAt=[](int x,int z){return (uint64_t(uint32_t(x))<<32)|uint32_t(z);};
    auto previous=reuse.previous;
    if(previous&&previous->coarseSource)previous=previous->coarseSource;
    const bool canReuse=far_base_reuse_enabled()&&reuse.owner&&reuse.generation&&previous&&!previous->refined&&
        previous->coarseOwner==reuse.owner&&previous->coarseGeneration==reuse.generation&&
        previous->coarseHydrology==reuse.hydrology&&previous->coarseRepresentative==useDetailedRepresentative&&
        previous->sea==sea&&previous->waterId==waterId&&previous->fine==frame->fine&&
        previous->middleDetail==frame->middleDetail&&previous->outerDetail==frame->outerDetail&&
        std::abs(int64_t(previous->centerX)-cx)<far_horizon_side&&
        std::abs(int64_t(previous->centerZ)-cz)<far_horizon_side;
    std::unordered_map<uint64_t,size_t> oldCells;
    if(canReuse){
        oldCells.reserve(previous->cells.size());
        for(size_t k=0;k<previous->cells.size();++k){
            const auto& c=previous->cells[k];
            if(c.x+c.w<minX||c.x>maxX||c.z+c.d<minZ||c.z>maxZ)continue;
            oldCells.emplace(keyAt(c.x,c.z),k);
            cache.emplace(keyAt(c.x,c.z),c.terrain[0]);
            cache.emplace(keyAt(c.x+c.w,c.z),c.terrain[1]);
            cache.emplace(keyAt(c.x,c.z+c.d),c.terrain[2]);
            cache.emplace(keyAt(c.x+c.w,c.z+c.d),c.terrain[3]);
        }
    }
    const auto sample=[&](int x,int z){
        const uint64_t key=keyAt(x,z);
        if(auto it=cache.find(key);it!=cache.end())return it->second;
        const int h=std::clamp(height(x*Config::chunk_size,z*Config::chunk_size),Config::world_min_y,Config::world_max_y);
        cache.emplace(key,h);return h;
    };
    const auto visit=[&](auto&& self,int x,int z,int span)->void{
        if(stop.stop_requested())return;
        const int ax=std::max(x,minX),az=std::max(z,minZ),bx=std::min(x+span,maxX),bz=std::min(z+span,maxZ);
        if(ax>=bx||az>=bz)return;
        const int near=far_horizon_distance(cx,cz,ax,az,bx-ax,bz-az);
        if(span>far_horizon_stride(near)){
            const int h=span/2;
            self(self,x,z,h);self(self,x+h,z,h);self(self,x,z+h,h);self(self,x+h,z+h,h);return;
        }
        Far_Horizon_Cell c;c.x=ax;c.z=az;c.w=uint16_t(bx-ax);c.d=uint16_t(bz-az);
        if(canReuse){
            const auto found=oldCells.find(keyAt(ax,az));
            if(found!=oldCells.end()){
                const auto& old=previous->cells[found->second];
                int n=0;
                if constexpr(std::is_invocable_v<Detail,int,int>||std::is_invocable_v<Detail,int,int,int>){
                    if(near<far_horizon_detail_radius(frame->fine,frame->middleDetail,frame->outerDetail))
                        n=far_horizon_voxel_subdivisions(near,frame->fine,frame->middleDetail);
                }
                bool same=old.w==c.w&&old.d==c.d&&old.detailN==n;
                if(same&&n&&reuse.hydrology){
                    // Only the bounded center-relative hydro ring varies
                    // between base frames; test the actual patch centers.
                    const int w=c.w*Config::chunk_size/n,d=c.d*Config::chunk_size/n;
                    const auto hydroAt=[](int x,int z,int ox,int oz){
                        return std::max(std::abs(int64_t(x)-int64_t(ox)*Config::chunk_size),
                                        std::abs(int64_t(z)-int64_t(oz)*Config::chunk_size))<16*Config::chunk_size;
                    };
                    for(int j=0;j<n&&same;++j)for(int i=0;i<n;++i){
                        const int x=ax*Config::chunk_size+i*w+w/2,z=az*Config::chunk_size+j*d+d/2;
                        if(hydroAt(x,z,cx,cz)!=hydroAt(x,z,previous->centerX,previous->centerZ)){same=false;break;}
                    }
                }
                if(same){
                    c=old;c.firstTree=0;c.treeCount=0;c.treeRefined=false;
                    c.reliefDetail=false;c.shoreDetail=false;c.materialDetail=false;c.fineOffset=UINT32_MAX;c.baseTreeSpacing=0;c.baseTreeComplete=false;c.woodlandCount=0;c.woodlandQueries=0;c.woodlandComplete=false;
                    ++frame->coarseReusedCells;frame->coarseReusedSamples+=uint32_t(n*n);
                    frame->coveredColumns+=uint32_t(c.w)*c.d;frame->cells.push_back(c);return;
                }
            }
        }
        const std::array<int,4> h{sample(ax,az),sample(bx,az),sample(ax,bz),sample(bx,bz)};
        c.water=std::all_of(h.begin(),h.end(),[&](int y){return y<sea;});
        for(size_t i=0;i<4;++i){c.terrain[i]=int16_t(h[i]);c.top[i]=int16_t(std::max(h[i],sea)+1);}
        const int mx=ax*Config::chunk_size+(bx-ax)*Config::chunk_size/2;
        const int mz=az*Config::chunk_size+(bz-az)*Config::chunk_size/2;
        if(c.water)c.material=waterId;
        else if(!useDetailedRepresentative)c.material=material(mx,mz);
        if constexpr(std::is_invocable_v<Detail,int,int>||std::is_invocable_v<Detail,int,int,int>){
            // Real natural surface samples at the same bounded adaptive
            // patch centers; the outer ring keeps fewer, larger patches.
            // The corner estimate remains available as a low-detail option.
            if(near<far_horizon_detail_radius(frame->fine,frame->middleDetail,frame->outerDetail)){
                const int n=far_horizon_voxel_subdivisions(near,frame->fine,frame->middleDetail);
                const int w=c.w*Config::chunk_size/n,d=c.d*Config::chunk_size/n;
                c.detailN=uint8_t(n);
                for(int j=0;j<n;++j)for(int i=0;i<n;++i){
                    if(stop.stop_requested())return;
                    const auto v=far_surface_detail(detail,ax*Config::chunk_size+i*w+w/2,az*Config::chunk_size+j*d+d/2,std::max(w,d));
                    c.detailHeight[j*n+i]=int16_t(std::clamp(v.first,Config::world_min_y,Config::world_max_y));
                    c.detailMaterial[j*n+i]=uint16_t(v.second);
                }
            }
        }
        // Fully sampled voxel cells never use a separate coarse center
        // material. Keep the independent sample for unsampled/legacy cells,
        // while the fallback for complete detail can reuse its center patch.
        if(useDetailedRepresentative&&!c.water){
            const int n=c.detailN;
            c.material=n?c.detailMaterial[(n/2)*n+n/2]:material(mx,mz);
        }
        frame->coveredColumns+=uint32_t(c.w)*c.d;
        frame->cells.push_back(c);
    };
    visit(visit,cx-256,cz-256,512);
    if(stop.stop_requested()||frame->coveredColumns!=far_horizon_side*far_horizon_side)return {};
    if constexpr(std::is_invocable_v<Tree,int,int,int>){
        // Nearest real representatives first; bound optional silhouette
        // allocation without sacrificing the complete terrain footprint.
        constexpr size_t maxTrees=4096;
        const bool reuseTrees=canReuse&&reuse.treeSampling&&previous->coarseTreeSampling&&far_base_tree_reuse_enabled();
        const auto copyTrees=[&](Far_Horizon_Cell& c,int spacing,size_t limit){
            if(!reuseTrees)return false;
            const auto it=oldCells.find(keyAt(c.x,c.z));if(it==oldCells.end())return false;
            const auto& old=previous->cells[it->second];
            if(old.w!=c.w||old.d!=c.d||!old.baseTreeComplete||old.baseTreeSpacing!=spacing||
               old.treeCount>limit-frame->trees.size()||size_t(old.firstTree)+old.treeCount>previous->trees.size())return false;
            frame->trees.insert(frame->trees.end(),previous->trees.begin()+old.firstTree,previous->trees.begin()+old.firstTree+old.treeCount);
            c.treeCount=old.treeCount;c.baseTreeComplete=true;c.baseTreeSpacing=uint8_t(spacing);
            ++frame->baseTreeReusedCells;frame->baseTreeReusedTrees+=old.treeCount;return true;
        };
        const auto queryTree=[&](int x,int z,int step){++frame->baseTreeQueries;return tree(x,z,step);};
        std::vector<size_t> order;order.reserve(frame->cells.size());
        const auto distance=[&](size_t i){const auto& c=frame->cells[i];return far_horizon_distance(cx,cz,c.x,c.z,c.w,c.d);};
        for(size_t i=0;i<frame->cells.size();++i)if(distance(i)<32)order.push_back(i);
        std::stable_sort(order.begin(),order.end(),[&](size_t a,size_t b){return distance(a)<distance(b);});
        frame->trees.reserve(2048);
        for(size_t i:order){
            auto& c=frame->cells[i];const int step=frame->fine&&distance(i)<8?4:distance(i)<16?8:16;
            c.firstTree=uint32_t(frame->trees.size());
            if(copyTrees(c,step,maxTrees)){if(frame->trees.size()>=maxTrees)break;continue;}
            for(int z=c.z*Config::chunk_size;z<(c.z+c.d)*Config::chunk_size&&frame->trees.size()<maxTrees;z+=step)
              for(int x=c.x*Config::chunk_size;x<(c.x+c.w)*Config::chunk_size&&frame->trees.size()<maxTrees;x+=step){
                if(stop.stop_requested())return {};
                if(auto v=queryTree(x,z,step)){frame->trees.push_back(*v);++c.treeCount;}
              }
            c.baseTreeSpacing=uint8_t(step);c.baseTreeComplete=frame->trees.size()<maxTrees;
            if(frame->trees.size()>=maxTrees)break;
        }
        // Far forests must not terminate at a rectangular 32-column edge.
        // Keep near density untouched; a separate small budget samples real
        // anchors in disjoint, globally positioned subregions out to 96.
        if(frame->fine&&far_outer_trees_enabled()){
            constexpr size_t outerBudget=1024;
            const size_t limit=frame->trees.size()+outerBudget;
            order.clear();
            for(size_t k=0;k<frame->cells.size();++k)
                if(distance(k)>=32&&distance(k)<96)order.push_back(k);
            std::stable_sort(order.begin(),order.end(),[&](size_t a,size_t b){return distance(a)<distance(b);});
            frame->trees.reserve(limit);
            for(size_t k:order){
                auto& c=frame->cells[k];const int spacing=distance(k)<64?64:128;
                const int xmax=(c.x+c.w)*Config::chunk_size,zmax=(c.z+c.d)*Config::chunk_size;
                c.firstTree=uint32_t(frame->trees.size());
                if(copyTrees(c,spacing,limit)){if(frame->trees.size()>=limit)break;continue;}
                for(int z=c.z*Config::chunk_size;z<zmax&&frame->trees.size()<limit;z+=spacing)
                  for(int x=c.x*Config::chunk_size;x<xmax&&frame->trees.size()<limit;x+=spacing){
                    if(stop.stop_requested())return {};
                    const int w=std::min(spacing,xmax-x),d=std::min(spacing,zmax-z);
                    const int span=std::min({8,w,d});
                    const int mx=x+(w-span)/2,mz=z+(d-span)/2;
                    if(auto v=queryTree(mx,mz,span)){
                        frame->trees.push_back(*v);++c.treeCount;
                        // Spend extra samples only where a real tree was
                        // found: forest clumps, not uniformly scattered props.
                        // Each flank is a distinct subregion of this cell.
                        const int offset=spacing/4;
                        for(const auto delta:std::array{
                                std::array{-offset,0},std::array{offset,0},
                                std::array{0,-offset},std::array{0,offset}}){
                            if(frame->trees.size()>=limit)break;
                            if(stop.stop_requested())return {};
                            const int px=mx+delta[0],pz=mz+delta[1];
                            if(px<x||pz<z||px+span>x+w||pz+span>z+d)continue;
                            if(auto extra=queryTree(px,pz,span)){frame->trees.push_back(*extra);++c.treeCount;}
                        }
                    }
                  }
                c.baseTreeSpacing=uint8_t(spacing);c.baseTreeComplete=frame->trees.size()<limit;
                if(frame->trees.size()>=limit)break;
            }
        }
    }
    if constexpr(std::is_invocable_v<Sky,int,int,int,std::stop_token>)
        frame->sky=sky(cx,cz,half,stop);
    if constexpr(std::is_invocable_v<Settlements,int,int,int,std::stop_token>)
        frame->settlements=settlements(cx,cz,half,stop);
    if(stop.stop_requested())return {};
    return frame;
}
inline bool far_progressive_detail_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_PROGRESSIVE_DETAIL");
        return !v||v[0]!='0';
    }();
    return enabled;
}
// Second immutable image: the complete coarse footprint stays available while
// the worker samples finer real columns in nearest-first order. Only cells
// with existing source detail are eligible. All distant cells and source
// structure/sky objects remain identical.
// At ordinary speeds preserve full quality. During rapid travel an
// optional detail image becomes obsolete sooner, so use wider hysteresis
// and a smaller source budget; the complete base and exact queues never
// change. Restore the larger budget immediately on slowing down.
struct Far_Fine_Demand {int recenter=8;uint32_t samples=160000;};
constexpr Far_Fine_Demand far_fine_demand(float horizontalSpeedSquared,int pressure=0)noexcept{
    if(pressure>=3)return {24,0};
    if(horizontalSpeedSquared>=160.f*160.f||pressure>=2)return {16,96000};
    if(horizontalSpeedSquared>=80.f*80.f||pressure==1)return {12,128000};
    return {};
}
// The owner may call update several times between physical movement
// steps. Measure actual distance over wall-time windows instead of treating
// a single zero-displacement callback as a stop. Upgrades require two quiet
// windows, avoiding an expensive full-detail job on transient pauses.
class Far_Fine_Demand_Controller {
    using Clock=std::chrono::steady_clock;
    Clock::time_point last_{};
    double x_=0,z_=0,seconds_=0,distance_=0,netX_=0,netZ_=0;
    int motionBand_=0,quietWindows_=0,leadX_=0,leadZ_=0;
    bool initialized_=false,leadDiscontinuity_=false;
public:
    Far_Fine_Demand observe(double x,double z,Clock::time_point now,unsigned memoryPressure) noexcept{
        if(initialized_){
            const double dt=std::chrono::duration<double>(now-last_).count();
            const double dx=x-x_,dz=z-z_,length=std::hypot(dx,dz);
            if(dt<0||dt>.5||!std::isfinite(length)||length>std::max(256.,2048.*dt)){
                seconds_=0;distance_=0;netX_=netZ_=0;motionBand_=0;quietWindows_=0;leadX_=leadZ_=0;leadDiscontinuity_=false;
            }else{
                seconds_+=dt;distance_+=length;
                // Fine demand may still record a short relocation as motion.
                // It is not evidence of the direction of sustained travel.
                // Revoke a previously issued lead immediately, even at the
                // exact 256-block adaptive reset boundary.
                if(length>std::max(16.,600.*dt)){
                    leadX_=leadZ_=0;netX_=netZ_=0;leadDiscontinuity_=true;
                }else if(!leadDiscontinuity_){netX_+=dx;netZ_+=dz;}
                if(seconds_>=.25){
                    const double speed=distance_/seconds_;
                    const int band=speed>=160.?2:speed>=80.?1:0;
                    if(band>=motionBand_){motionBand_=band;quietWindows_=0;}
                    else if(++quietWindows_>=2){motionBand_=band;quietWindows_=0;}
                    // Only sustained net displacement may bias the next
                    // visual overview. A turn, zig-zag or stop cannot use
                    // path length alone as a direction certificate.
                    const double netSpeed=std::hypot(netX_,netZ_)/seconds_;
                    const double extent=std::max(std::abs(netX_),std::abs(netZ_));
                    if(!leadDiscontinuity_&&motionBand_==2&&netSpeed>=160.&&extent>0.){
                        leadX_=int(std::round(9.*netX_/extent));leadZ_=int(std::round(9.*netZ_/extent));
                    }else leadX_=leadZ_=0;
                    seconds_=0;distance_=0;netX_=netZ_=0;leadDiscontinuity_=false;
                }
            }
        }
        initialized_=true;last_=now;x_=x;z_=z;
        const float speed2=motionBand_==2?160.f*160.f:motionBand_==1?80.f*80.f:0.f;
        return far_fine_demand(speed2,int(memoryPressure));
    }
    std::pair<int,int> coarse_lead()const noexcept{return {leadX_,leadZ_};}
};
inline bool far_coarse_lead_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_COARSE_LEAD");return !v||v[0]!='0';
    }();return enabled;
}
inline bool far_adaptive_detail_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_ADAPTIVE_DETAIL");
        return !v||v[0]!='0';
    }();return enabled;
}
inline bool far_sample_reuse_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SAMPLE_REUSE");
        return !v||v[0]!='0';
    }();return enabled;
}
inline bool far_tree_recentering_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_RECENTER_TREES");return !v||v[0]!='0';
    }();return enabled;
}
template<class Tree>
bool refine_far_trees(Far_Horizon_Frame& frame,const Far_Horizon_Frame& source,
                      const std::shared_ptr<const Far_Horizon_Frame>& previous,
                      const std::vector<size_t>& nearest,int cx,int cz,uint32_t budget,Tree tree,std::stop_token stop){
    // The original forest remains immutable and visible. Densify whole
    // cells that moved into the player's inner ring but were outside the
    // coarse source's dense forest band. This keeps query groups disjoint.
    constexpr uint32_t maxExtra=1536;
    const uint32_t maxQueries=budget>=128000?4096:1024;
    struct Range{uint32_t first=0,count=0;};
    std::vector<Range> ranges(frame.cells.size());
    std::vector<Far_Horizon_Tree> extra;extra.reserve(maxExtra);
    const bool reuse=previous&&previous->refined&&previous->coarseSource.get()==&source&&
        previous->cells.size()==source.cells.size();
    for(size_t k:nearest){
        if(stop.stop_requested())return false;
        auto& c=frame.cells[k];const auto& base=source.cells[k];
        const int near=far_horizon_distance(cx,cz,c.x,c.z,c.w,c.d);
        if(near>=8)break;
        if(far_horizon_distance(source.centerX,source.centerZ,c.x,c.z,c.w,c.d)<16)continue;
        if(size_t(base.firstTree)+base.treeCount>source.trees.size())return false;
        auto& r=ranges[k];r.first=uint32_t(extra.size());
        if(reuse){
            const auto& old=previous->cells[k];
            if(old.treeRefined&&old.treeCount>=base.treeCount&&
               size_t(old.firstTree)+old.treeCount<=previous->trees.size()){
                const auto n=uint32_t(old.treeCount-base.treeCount);
                if(n<=maxExtra-extra.size()){
                    extra.insert(extra.end(),previous->trees.begin()+old.firstTree+base.treeCount,
                        previous->trees.begin()+old.firstTree+old.treeCount);
                    r.count=n;c.treeRefined=true;++frame.treeReusedCells;continue;
                }
            }
        }
        constexpr int step=8;
        const int x0=c.x*Config::chunk_size,z0=c.z*Config::chunk_size;
        const int x1=x0+c.w*Config::chunk_size,z1=z0+c.d*Config::chunk_size;
        const uint32_t queryCount=uint32_t((x1-x0)/step)*uint32_t((z1-z0)/step);
        if(queryCount>maxQueries-frame.treeFreshQueries||extra.size()>=maxExtra)continue;
        bool complete=true;
        for(int z=z0;z<z1&&complete;z+=step)for(int x=x0;x<x1;x+=step){
            if(stop.stop_requested())return false;
            ++frame.treeFreshQueries;
            const auto v=tree(x,z,step);
            if(!v||v->x<x||v->x>=x+step||v->z<z||v->z>=z+step)continue;
            const auto first=source.trees.begin()+base.firstTree,last=first+base.treeCount;
            if(std::any_of(first,last,[&](const auto& t){return t.x==v->x&&t.z==v->z;}))continue;
            if(extra.size()==maxExtra){complete=false;break;}
            extra.push_back(*v);
        }
        r.count=uint32_t(extra.size())-r.first;c.treeRefined=complete;
    }
    frame.extraTrees=uint32_t(extra.size());
    if(extra.empty())return true; // even negative (empty forest) results are cached by cell
    frame.trees.clear();frame.trees.reserve(source.trees.size()+extra.size());
    for(size_t k=0;k<frame.cells.size();++k){
        if(stop.stop_requested())return false;
        auto& c=frame.cells[k];const auto& base=source.cells[k];const auto& r=ranges[k];
        if(size_t(base.firstTree)+base.treeCount>source.trees.size())return false;
        c.firstTree=uint32_t(frame.trees.size());
        frame.trees.insert(frame.trees.end(),source.trees.begin()+base.firstTree,
                          source.trees.begin()+base.firstTree+base.treeCount);
        if(r.count)frame.trees.insert(frame.trees.end(),extra.begin()+r.first,extra.begin()+r.first+r.count);
        c.treeCount=uint16_t(base.treeCount+r.count);
    }
    return true;
}
inline bool far_woodland_detail_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_WOODLAND_DETAIL");return !v||v[0]!='0';
    }();return enabled;
}
template<class Tree>
bool refine_far_woodland(Far_Horizon_Frame& frame,const Far_Horizon_Frame& source,
        const std::shared_ptr<const Far_Horizon_Frame>& previous,int cx,int cz,
        bool allowFresh,Tree& tree,std::stop_token stop){
    // All candidates are real, occupied base cells. No fake trees, no
    // foreground density reduction and no work in the first overview.
    constexpr std::array<uint32_t,3> queryLimit{3072,2048,1024},treeLimit{640,512,256};
    std::array<uint32_t,3> logicalQueries{},admittedTrees{};
    struct Candidate{size_t k;int distance;bool ready;};
    struct Range{uint32_t first=0,count=0;};
    std::vector<Candidate> candidates;std::vector<Range> ranges(frame.cells.size());
    std::vector<Far_Horizon_Tree> extra;extra.reserve(1408);
    const bool reuse=previous&&previous->refined&&previous->coarseSource.get()==&source&&
        previous->cells.size()==source.cells.size();
    const bool fullRepeat=reuse&&previous->detailCenterX==cx&&previous->detailCenterZ==cz&&previous->requestedSamples>=160000;
    for(size_t k=0;k<frame.cells.size();++k){
        if(stop.stop_requested())return false;
        const auto& c=frame.cells[k];const auto& base=source.cells[k];
        const int dist=far_horizon_distance(cx,cz,c.x,c.z,c.w,c.d);
        if(dist<12||dist>=96||far_horizon_distance(source.centerX,source.centerZ,c.x,c.z,c.w,c.d)<16||
           c.treeRefined||!base.treeCount||c.treeCount!=base.treeCount)continue;
        if(size_t(base.firstTree)+base.treeCount>source.trees.size())return false;
        const bool ready=reuse&&previous->cells[k].woodlandComplete;
        if((!allowFresh||fullRepeat)&&!ready)continue;
        candidates.push_back({k,dist,ready});
    }
    // Independent distance bands avoid letting one near forest consume
    // all the queries. The existing base layout is globally aligned.
    std::stable_sort(candidates.begin(),candidates.end(),[&](const auto& a,const auto& b){
        const auto& x=source.cells[a.k];const auto& y=source.cells[b.k];
        const auto l=int64_t(x.treeCount)*y.w*y.d*(b.distance+16)*(a.ready?9:8);
        const auto r=int64_t(y.treeCount)*x.w*x.d*(a.distance+16)*(b.ready?9:8);
        return l==r?a.distance<b.distance:l>r;
    });
    constexpr int step=8;
    const auto floor8=[](int x){return x>=0?x/step*step:(x+1)/step*step-step;};
    for(const auto& candidate:candidates){
        if(stop.stop_requested())return false;
        const size_t k=candidate.k,band=candidate.distance<24?0:candidate.distance<48?1:2;
        if(logicalQueries[band]>=queryLimit[band]||admittedTrees[band]>=treeLimit[band])continue;
        auto& c=frame.cells[k];const auto& base=source.cells[k];
        const int x0=c.x*Config::chunk_size,z0=c.z*Config::chunk_size,x1=x0+c.w*Config::chunk_size,z1=z0+c.d*Config::chunk_size;
        std::vector<std::pair<int,int>> occupied,groups;
        occupied.reserve(base.treeCount);groups.reserve(size_t(base.treeCount)*8);
        for(size_t i=base.firstTree;i<size_t(base.firstTree)+base.treeCount;++i){
            const auto& t=source.trees[i];
            occupied.emplace_back(floor8(t.x),floor8(t.z));
        }
        std::sort(occupied.begin(),occupied.end());occupied.erase(std::unique(occupied.begin(),occupied.end()),occupied.end());
        for(const auto& [x,z]:occupied)for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){
            if(dx==0&&dz==0)continue;
            const std::pair<int,int> v{x+dx*step,z+dz*step};
            if(v.first<x0||v.second<z0||v.first+step>x1||v.second+step>z1||
                std::binary_search(occupied.begin(),occupied.end(),v))continue;
            groups.push_back(v);
        }
        std::sort(groups.begin(),groups.end());groups.erase(std::unique(groups.begin(),groups.end()),groups.end());
        if(groups.empty()||groups.size()>queryLimit[band]-logicalQueries[band])continue;
        const auto* old=candidate.ready?&previous->cells[k]:nullptr;
        auto& range=ranges[k];range.first=uint32_t(extra.size());
        if(old&&old->woodlandQueries==groups.size()&&old->treeCount==base.treeCount+old->woodlandCount&&
           size_t(old->firstTree)+old->treeCount<=previous->trees.size()){
            if(old->woodlandCount>treeLimit[band]-admittedTrees[band])continue;
            extra.insert(extra.end(),previous->trees.begin()+old->firstTree+base.treeCount,
                         previous->trees.begin()+old->firstTree+old->treeCount);
            ++frame.woodlandReusedCells;
        }else{
            if(!allowFresh||groups.size()>treeLimit[band]-admittedTrees[band])continue;
            std::vector<Far_Horizon_Tree> found;
            found.reserve(groups.size());
            for(const auto& [x,z]:groups){
                if(stop.stop_requested())return false;
                ++frame.woodlandFreshQueries;
                if(auto v=tree(x,z,step);v&&v->x>=x&&v->x<x+step&&v->z>=z&&v->z<z+step)found.push_back(*v);
            }
            if(found.size()>treeLimit[band]-admittedTrees[band]){
                logicalQueries[band]+=uint32_t(groups.size());continue;
            }
            extra.insert(extra.end(),found.begin(),found.end());
        }
        range.count=uint32_t(extra.size())-range.first;
        c.woodlandCount=uint16_t(range.count);c.woodlandQueries=uint16_t(groups.size());c.woodlandComplete=true;
        logicalQueries[band]+=uint32_t(groups.size());admittedTrees[band]+=range.count;
    }
    frame.woodlandTrees=uint32_t(extra.size());
    if(extra.empty())return true;
    auto original=std::move(frame.trees);frame.trees.clear();frame.trees.reserve(original.size()+extra.size());
    for(size_t k=0;k<frame.cells.size();++k){
        if(stop.stop_requested())return false;
        auto& c=frame.cells[k];const auto& r=ranges[k];
        if(size_t(c.firstTree)+c.treeCount>original.size())return false;
        const auto start=original.begin()+c.firstTree;
        const auto first=uint32_t(frame.trees.size());
        frame.trees.insert(frame.trees.end(),start,start+c.treeCount);
        if(r.count)frame.trees.insert(frame.trees.end(),extra.begin()+r.first,extra.begin()+r.first+r.count);
        c.firstTree=first;c.treeCount=uint16_t(c.treeCount+r.count);
    }
    return true;
}
inline bool far_detail_sticky_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_DETAIL_STICKY");return !v||v[0]!='0';
    }();return enabled;
}
// A small bounded preference for a ready compatible sample prevents two
// nearly equal far cells from trading detail at every recenter. A genuinely
// higher score still wins; budget and coordinate sample contracts are unchanged.
inline bool far_relief_detail_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_RELIEF_DETAIL");return !v||v[0]!='0';
    }();return enabled;
}
// Optional second-pass detail budget for rugged terrain outside the inner
// ring. Selection is based only on already prepared height samples. No
// extra game chunks/hydrology are admitted; the complete coarse image and
// near exact queues never depend on this pass.
template<class Detail>
bool refine_far_relief(Far_Horizon_Frame& frame,const Far_Horizon_Frame& source,
        const std::shared_ptr<const Far_Horizon_Frame>& previous,int cx,int cz,
        bool allowFresh,Detail& detail,std::stop_token stop){
    // A fixed allocation for each distance band prevents a rugged nearby
    // ridge from consuming the entire 500-column overview's detail budget.
    constexpr std::array<uint32_t,3> bandLimits{6144,6144,4096};
    std::array<uint32_t,3> bandSamples{};
    struct Candidate{size_t k;int relief,distance,n;bool ready;};
    std::vector<Candidate> candidates;candidates.reserve(frame.cells.size());
    const bool reuse=previous&&previous->refined&&previous->coarseSource.get()==&source&&
        previous->cells.size()==source.cells.size();
    for(size_t k=0;k<frame.cells.size();++k){
        if(stop.stop_requested())return false;
        const auto& base=source.cells[k];const auto& c=frame.cells[k];
        const int distance=far_horizon_distance(cx,cz,c.x,c.z,c.w,c.d);
        if(distance<32||!base.detailN||base.detailN>8)continue;
        const int n=std::max(c.w,c.d)<=8?8:4;
        if(c.detailN>=n)continue;
        int lo=std::min({int(base.terrain[0]),int(base.terrain[1]),int(base.terrain[2]),int(base.terrain[3])}),
            hi=std::max({int(base.terrain[0]),int(base.terrain[1]),int(base.terrain[2]),int(base.terrain[3])});
        for(size_t i=0;i<size_t(base.detailN)*base.detailN;++i){
            lo=std::min(lo,int(base.detailHeight[i]));hi=std::max(hi,int(base.detailHeight[i]));
        }
        // Ignore flat lowlands: detail should improve actual ridgelines and
        // banks instead of spending the same work on the entire horizon.
        if(hi-lo<std::max(12,int(std::max(c.w,c.d))*2))continue;
        if(!allowFresh&&(!reuse||!previous->cells[k].reliefDetail||previous->cells[k].detailN!=n))continue;
        const bool ready=far_detail_sticky_enabled()&&reuse&&previous->cells[k].reliefDetail&&previous->cells[k].detailN==n;
        candidates.push_back({k,hi-lo,distance,n,ready});
    }
    std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){
        const auto l=int64_t(a.relief)*(b.distance+32)*(a.ready?9:8),
                   r=int64_t(b.relief)*(a.distance+32)*(b.ready?9:8);
        return l==r?a.distance<b.distance:l>r;
    });
    for(const auto& candidate:candidates){
        if(stop.stop_requested())return false;
        const auto k=candidate.k;const int n=candidate.n;
        const size_t band=candidate.distance<64?0:candidate.distance<128?1:2;
        const uint32_t count=n*n;if(count>bandLimits[band]-bandSamples[band])continue;
        auto& c=frame.cells[k];const auto* old=reuse?&previous->cells[k]:nullptr;
        if(old&&old->reliefDetail&&old->detailN==n){
            c.detailHeight=old->detailHeight;c.detailMaterial=old->detailMaterial;
            frame.reliefReusedSamples+=count;
        }else{
            if(!allowFresh)continue;
            const int w=c.w*Config::chunk_size/n,d=c.d*Config::chunk_size/n;
            for(int j=0;j<n;++j)for(int i=0;i<n;++i){
                if(stop.stop_requested())return false;
                const int x=c.x*Config::chunk_size+i*w+w/2,z=c.z*Config::chunk_size+j*d+d/2;
                const auto value=far_surface_detail(detail,x,z,std::max(w,d));
                c.detailHeight[j*n+i]=int16_t(std::clamp(value.first,Config::world_min_y,Config::world_max_y));
                c.detailMaterial[j*n+i]=uint16_t(value.second);
            }
        }
        c.detailN=uint8_t(n);c.reliefDetail=true;c.fineOffset=UINT32_MAX;
        frame.reliefSamples+=count;bandSamples[band]+=count;
    }
    return true;
}
inline bool far_shore_detail_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SHORE_DETAIL");return !v||v[0]!='0';
    }();return enabled;
}
template<class Detail>
bool refine_far_shores(Far_Horizon_Frame& frame,const Far_Horizon_Frame& source,
        const std::shared_ptr<const Far_Horizon_Frame>& previous,int cx,int cz,
        bool allowFresh,Detail& detail,std::stop_token stop){
    constexpr std::array<uint32_t,3> limits{3072,3072,2048};
    std::array<uint32_t,3> used{};
    struct Candidate{size_t k;int mixture,distance,n;bool ready;};
    std::vector<Candidate> candidates;
    candidates.reserve(frame.cells.size());
    const bool reuse=previous&&previous->refined&&previous->coarseSource.get()==&source&&
        previous->cells.size()==source.cells.size();
    for(size_t k=0;k<frame.cells.size();++k){
        if(stop.stop_requested())return false;
        const auto& c=frame.cells[k];const auto& base=source.cells[k];
        const int distance=far_horizon_distance(cx,cz,c.x,c.z,c.w,c.d);
        if(distance<32||!base.detailN||base.detailN>8)continue;
        const int n=std::max(c.w,c.d)<=8?8:4;
        if(c.detailN>=n)continue; // already sufficiently refined by relief or near pass
        int water=0,count=0;
        const auto sample=[&](int h){water+=h<frame.sea;++count;};
        for(auto h:base.terrain)sample(h);
        for(size_t i=0;i<size_t(base.detailN)*base.detailN;++i)sample(base.detailHeight[i]);
        if(!water||water==count)continue; // only known mixed shoreline
        if(!allowFresh&&(!reuse||!previous->cells[k].shoreDetail||previous->cells[k].detailN!=n))continue;
        const int mix=(water*(count-water)*4096)/(count*count);
        const bool ready=far_detail_sticky_enabled()&&reuse&&previous->cells[k].shoreDetail&&previous->cells[k].detailN==n;
        candidates.push_back({k,mix,distance,n,ready});
    }
    std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){
        const auto l=int64_t(a.mixture)*(b.distance+32)*(a.ready?9:8),
                   r=int64_t(b.mixture)*(a.distance+32)*(b.ready?9:8);
        return l==r?a.distance<b.distance:l>r;
    });
    for(const auto& candidate:candidates){
        if(stop.stop_requested())return false;
        const size_t k=candidate.k,band=candidate.distance<64?0:candidate.distance<128?1:2;
        const int n=candidate.n;const uint32_t count=n*n;
        if(count>limits[band]-used[band])continue;
        auto& c=frame.cells[k];const auto* old=reuse?&previous->cells[k]:nullptr;
        if(old&&old->shoreDetail&&old->detailN==n){
            c.detailHeight=old->detailHeight;c.detailMaterial=old->detailMaterial;frame.shoreReusedSamples+=count;
        }else{
            if(!allowFresh)continue;
            const int w=c.w*Config::chunk_size/n,d=c.d*Config::chunk_size/n;
            for(int j=0;j<n;++j)for(int i=0;i<n;++i){
                if(stop.stop_requested())return false;
                const int x=c.x*Config::chunk_size+i*w+w/2,z=c.z*Config::chunk_size+j*d+d/2;
                const auto value=far_surface_detail(detail,x,z,std::max(w,d));
                c.detailHeight[j*n+i]=int16_t(std::clamp(value.first,Config::world_min_y,Config::world_max_y));
                c.detailMaterial[j*n+i]=uint16_t(value.second);
            }
        }
        c.detailN=uint8_t(n);c.shoreDetail=true;c.fineOffset=UINT32_MAX;
        frame.shoreSamples+=count;used[band]+=count;
    }
    return true;
}
inline bool far_material_detail_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_MATERIAL_DETAIL");return !v||v[0]!='0';
    }();return enabled;
}
// The score is only defined for a completely dry cell. Check the
// eligibility and the uniform-material case once before counting pairs.
// This preserves the original pair count and therefore candidate ordering.
inline int far_material_discordance(const int16_t* heights,const uint16_t* materials,
        int count,int sea,uint16_t water,bool fast=true)noexcept{
    if(count<=0)return 0;
    if(fast){
        bool mixed=false;
        const uint16_t first=materials[0];
        for(int i=0;i<count;++i){
            if(heights[i]<sea||materials[i]==water)return 0;
            mixed|=materials[i]!=first;
        }
        if(!mixed)return 0;
        int different=0;
        for(int i=1;i<count;++i)
            for(int j=0;j<i;++j)different+=materials[i]!=materials[j];
        return different;
    }
    int dry=0,different=0;
    for(int i=0;i<count;++i){
        if(heights[i]<sea||materials[i]==water)continue;
        ++dry;
        for(int j=0;j<i;++j)
            if(heights[j]>=sea&&materials[j]!=water&&materials[i]!=materials[j])++different;
    }
    return dry==count?different:0;
}
inline bool far_material_fast_score_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_FAST_MATERIAL_SCORE");return !v||v[0]!='0';}();
    return enabled;
}
template<class Detail>
bool refine_far_materials(Far_Horizon_Frame& frame,const Far_Horizon_Frame& source,
        const std::shared_ptr<const Far_Horizon_Frame>& previous,int cx,int cz,
        bool allowFresh,Detail& detail,std::stop_token stop,bool fastScore=far_material_fast_score_enabled()){
    constexpr std::array<uint32_t,3> limits{3072,3072,2048};
    std::array<uint32_t,3> used{};
    struct Candidate{size_t k;int mixture,distance,n;bool ready;};
    std::vector<Candidate> candidates;
    candidates.reserve(frame.cells.size());
    const bool reuse=previous&&previous->refined&&previous->coarseSource.get()==&source&&
        previous->cells.size()==source.cells.size();
    for(size_t k=0;k<frame.cells.size();++k){
        if(stop.stop_requested())return false;
        const auto& c=frame.cells[k];const auto& base=source.cells[k];
        const int distance=far_horizon_distance(cx,cz,c.x,c.z,c.w,c.d);
        if(distance<32||!base.detailN||base.detailN>8)continue;
        const int n=std::max(c.w,c.d)<=8?8:4;
        if(c.detailN>=n)continue; // already sufficiently refined by relief or near pass
        const int count=base.detailN*base.detailN;
        if(!allowFresh&&(!reuse||!previous->cells[k].materialDetail||previous->cells[k].detailN!=n))continue;
        // Water and uniform material cannot be candidates. A faster
        // eligibility pass leaves all existing priorities and budgets intact.
        const int different=far_material_discordance(base.detailHeight.data(),base.detailMaterial.data(),
            count,frame.sea,frame.waterId,fastScore);
        if(!different)continue;
        const int mix=(different*4096)/(count*count);
        const bool ready=far_detail_sticky_enabled()&&reuse&&previous->cells[k].materialDetail&&previous->cells[k].detailN==n;
        candidates.push_back({k,mix,distance,n,ready});
    }
    std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){
        const auto l=int64_t(a.mixture)*(b.distance+32)*(a.ready?9:8),
                   r=int64_t(b.mixture)*(a.distance+32)*(b.ready?9:8);
        return l==r?a.distance<b.distance:l>r;
    });
    for(const auto& candidate:candidates){
        if(stop.stop_requested())return false;
        const size_t k=candidate.k,band=candidate.distance<64?0:candidate.distance<128?1:2;
        const int n=candidate.n;const uint32_t count=n*n;
        if(count>limits[band]-used[band])continue;
        auto& c=frame.cells[k];const auto* old=reuse?&previous->cells[k]:nullptr;
        if(old&&old->materialDetail&&old->detailN==n){
            c.detailHeight=old->detailHeight;c.detailMaterial=old->detailMaterial;frame.materialReusedSamples+=count;
        }else{
            if(!allowFresh)continue;
            const int w=c.w*Config::chunk_size/n,d=c.d*Config::chunk_size/n;
            for(int j=0;j<n;++j)for(int i=0;i<n;++i){
                if(stop.stop_requested())return false;
                const int x=c.x*Config::chunk_size+i*w+w/2,z=c.z*Config::chunk_size+j*d+d/2;
                const auto value=far_surface_detail(detail,x,z,std::max(w,d));
                c.detailHeight[j*n+i]=int16_t(std::clamp(value.first,Config::world_min_y,Config::world_max_y));
                c.detailMaterial[j*n+i]=uint16_t(value.second);
            }
        }
        c.detailN=uint8_t(n);c.materialDetail=true;c.fineOffset=UINT32_MAX;
        frame.materialSamples+=count;used[band]+=count;
    }
    return true;
}
inline bool far_entrance_detail_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_ENTRANCE_DETAIL");return !v||v[0]!='0';
    }();return enabled;
}
template<class Entrance>
bool refine_far_entrances(Far_Horizon_Frame& frame,const Far_Horizon_Frame& source,
        const std::shared_ptr<const Far_Horizon_Frame>& previous,const std::vector<size_t>& order,
        int cx,int cz,bool allowFresh,Entrance& entrance,std::stop_token stop){
    constexpr size_t tileLimit=64;
    constexpr int16_t unknown=std::numeric_limits<int16_t>::min();
    const bool reuse=previous&&previous->refined&&previous->coarseSource.get()==&source;
    for(const auto k:order){
        if(stop.stop_requested())return false;
        const auto& c=frame.cells[k];
        const int dist=far_horizon_distance(cx,cz,c.x,c.z,c.w,c.d);
        if(dist>=8)break;
        if(dist<2||c.w!=1||c.d!=1||c.detailN<16||c.fineOffset==UINT32_MAX)continue;
        if(frame.entranceFreshTiles+frame.entranceReusedTiles>=tileLimit)break;
        std::shared_ptr<const Far_Entrance_Tile> tile;
        if(reuse)for(const auto& old:previous->entranceTiles)if(old&&old->x==c.x&&old->z==c.z){tile=old;break;}
        if(tile)++frame.entranceReusedTiles;
        else{
            if(!allowFresh)continue;
            ++frame.entranceFreshTiles;
            tile=entrance(c.x,c.z,stop);
            if(stop.stop_requested())return false;
            if(!tile||tile->x!=c.x||tile->z!=c.z)continue;
        }
        frame.entranceTiles.push_back(tile);
        if(tile->cuts.empty())continue;
        const int n=c.detailN,span=Config::chunk_size/n;
        if(size_t(c.fineOffset)+size_t(n)*n>frame.fineSamples.size())return false;
        for(int j=0;j<n;++j)for(int i=0;i<n;++i){
            const auto at=size_t(c.fineOffset)+j*n+i;const auto sample=frame.fineSamples[at];
            if(sample.material==frame.waterId||sample.height<=frame.sea)continue;
            // A coarse two-block patch is lowered only when each original
            // column is actually carved. No widened/invented opening.
            int floor=unknown;bool full=true;
            for(int z=0;z<span&&full;++z)for(int x=0;x<span;++x){
                const auto* cut=tile->find(i*span+x,j*span+z);
                if(!cut){full=false;break;}floor=std::max(floor,int(cut->floor));
            }
            if(!full||floor>=sample.height||floor<=frame.sea)continue;
            if(frame.entranceFloor.empty())frame.entranceFloor.assign(frame.fineSamples.size(),unknown);
            frame.entranceFloor[at]=int16_t(floor);frame.entranceMaterial=tile->material;++frame.entranceCutPatches;
        }
    }
    return true;
}
// Only constrained visual work needs a camera preference. A complete
// refinement keeps canonical ordering. Keep the protected inner rings
// strictly distance ordered; in farther narrow bands, prefer visible
// cells without skipping an entire nearer band or changing the LOD tier.
inline int far_refinement_view_octant(uint32_t budget,int octant)noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_VIEW_REFINE");return !v||v[0]!='0';}();
    return enabled&&budget<160000&&octant>=0&&octant<8?octant:-1;
}
constexpr int far_refinement_distance_band(int d)noexcept{
    return d<8?d:d<32?8+(d-8)/4*4:32+(d-32)/8*8;
}
constexpr int far_refinement_facing_rank(const Far_Horizon_Cell& c,int cx,int cz,int octant)noexcept{
    if(octant<0||octant>7)return -1;
    constexpr int vx[8]={-1,0,1,1,1,0,-1,-1},vz[8]={-1,-1,-1,0,1,1,1,0};
    const int64_t dx=2*(int64_t(c.x)-cx)+c.w-1,dz=2*(int64_t(c.z)-cz)+c.d-1;
    const int64_t dot=dx*vx[octant]+dz*vz[octant],cross=dx*vz[octant]-dz*vx[octant];
    if(dot<=0)return 0;
    return cross>=-dot&&cross<=dot?2:1;
}
// Existing coarse samples estimate projected terrain variation per finer
// sample. This is a visual priority only: no new terrain queries, no change
// to the canonical complete refinement, no change to near exact demand.
inline bool far_projected_refinement_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_PROJECTED_REFINE");return !v||v[0]!='0';}();
    return enabled;
}
inline uint64_t far_projected_refinement_score(const Far_Horizon_Cell& c,int distance)noexcept{
    const int n=c.detailN,goal=distance<2?32:distance<8?16:distance<32?8:4;
    if(n<1||n>8||goal<=n)return 0;
    int maxEdge=0,sum=0,edges=0;
    for(int z=0;z<n;++z)for(int x=0;x<n;++x){
        const int i=z*n+x,h=c.detailHeight[i];
        const auto edge=[&](int j){const int e=std::abs(h-int(c.detailHeight[j]));maxEdge=std::max(maxEdge,e);sum+=e;++edges;};
        if(x+1<n)edge(i+1);
        if(z+1<n)edge(i+n);
    }
    const int mean=edges?sum*16/edges:0;
    const uint64_t area=uint64_t(c.w*Config::chunk_size/goal)*(c.d*Config::chunk_size/goal);
    const uint64_t d=uint64_t(distance)+1;
    // Height variation / distance, weighted by projected patch area.
    // A small base term retains a preference for nearby smooth patches.
    return uint64_t(mean+4*maxEdge+8)*area*1000000/(d*d*d);
}
// Only mixed inland cells are candidates. Ocean shallows and uniformly
// wet lakes already have dedicated shore/depth paths. More samples are
// useful where a narrow inland channel crosses a coarse dry/wet patch.
inline int far_inland_transition_count(const Far_Horizon_Cell& c,int sea,uint16_t water)noexcept{
    const int n=c.detailN;
    if(n<2||n>8)return 0;
    const auto type=[&](int i){return c.detailHeight[i]<sea?0:c.detailMaterial[i]==water?1:2;};
    int edges=0;
    for(int j=0;j<n;++j)for(int i=0;i<n;++i){
        const int k=j*n+i,a=type(k);
        if(!a)continue;
        if(i+1<n&&a+type(k+1)==3)++edges;
        if(j+1<n&&a+type(k+n)==3)++edges;
    }
    return edges;
}
inline bool far_inland_detail_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_RIVER_DETAIL");return !v||v[0]!='0';}();
    return enabled;
}
// All water-bearing coarse patches and their eight-neighbor halo receive
// four real samples. Outside that halo retain the existing coarse patch
// verbatim; never interpolate or invent water. A separate output cap
// bounds renderer geometry even in sparsely wet cells.
inline uint64_t far_inland_refine_mask(const Far_Horizon_Cell& c,int sea,uint16_t water) noexcept {
    if(c.detailN!=8)return 0;
    uint64_t wet=0;
    for(size_t i=0;i<64;++i)if(c.detailHeight[i]>=sea&&c.detailMaterial[i]==water)wet|=uint64_t{1}<<i;
    constexpr uint64_t left=0x0101010101010101ull,right=0x8080808080808080ull;
    const uint64_t rows=wet|((wet&~left)>>1)|((wet&~right)<<1);
    return rows|(rows<<8)|(rows>>8);
}
inline bool far_inland_mask_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_RIVER_MASK");return !v||v[0]!='0';}();
    return enabled;
}
inline constexpr uint32_t far_inland_detail_budget=24576;
inline constexpr uint32_t far_inland_motion_budget=8192;
inline constexpr uint32_t far_inland_pressure_budget=4096;
template<class Detail,class Tree=std::nullptr_t,class Landmark=std::nullptr_t,class Entrance=std::nullptr_t>
std::shared_ptr<const Far_Horizon_Frame> refine_far_surface(
        const std::shared_ptr<const Far_Horizon_Frame>& source,int centerX,int centerZ,Detail detail,std::stop_token stop={},
        const std::shared_ptr<const Far_Horizon_Frame>& previous={},bool localHydrology=true,uint32_t sampleBudget=160000,Tree tree=nullptr,Landmark landmark=nullptr,Entrance entrance=nullptr,int viewOctant=-1,bool allowHistory=true){
    if(!source||source->refined||!source->fine||!source->middleDetail||!sampleBudget||stop.stop_requested())return {};
    auto frame=std::make_shared<Far_Horizon_Frame>(*source);
    frame->refined=true;frame->refinementHydrology=localHydrology;frame->detailCenterX=centerX;frame->detailCenterZ=centerZ;frame->coarseSource=source;
    const uint32_t maxSamples=std::min(160000u,sampleBudget);frame->requestedSamples=maxSamples;
    frame->detailViewOctant=far_refinement_view_octant(maxSamples,viewOctant);
    frame->detailViewSensitive=false;
    frame->turnHistory.reset();frame->historyReusedSamples=frame->historyStoredSamples=frame->historyBytes=0;
    std::vector<size_t> order;order.reserve(frame->cells.size());
    const auto distance=[&](size_t i){const auto& c=frame->cells[i];
        return far_horizon_distance(centerX,centerZ,c.x,c.z,c.w,c.d);};
    for(size_t i=0;i<frame->cells.size();++i)if(frame->cells[i].detailN&&distance(i)<128)order.push_back(i);
    const int facing=frame->detailViewOctant;
    std::stable_sort(order.begin(),order.end(),[&](size_t a,size_t b){
        const auto da=distance(a),db=distance(b);
        if(facing<0)return da<db;
        const int ba=far_refinement_distance_band(da),bb=far_refinement_distance_band(db);
        if(ba!=bb)return ba<bb;
        const int ra=far_refinement_facing_rank(frame->cells[a],centerX,centerZ,facing),
                  rb=far_refinement_facing_rank(frame->cells[b],centerX,centerZ,facing);
        return ra!=rb?ra>rb:da<db;
    });
    // Keep the original band ordering for optional tree/entrance lanes.
    // Only the constrained terrain budget uses projected-error ordering.
    const bool projected=facing>=0&&maxSamples>=96000&&far_projected_refinement_enabled();
    std::vector<size_t> projectedOrder;
    if(projected){
        struct Key {int distance=0,rank=0;uint64_t error=0;};
        std::vector<Key> keys(frame->cells.size());
        projectedOrder=order;
        for(const size_t k:order){
            const auto d=distance(k);
            keys[k]={d,far_refinement_facing_rank(frame->cells[k],centerX,centerZ,facing),
                far_projected_refinement_score(frame->cells[k],d)};
        }
        std::stable_sort(projectedOrder.begin(),projectedOrder.end(),[&](size_t a,size_t b){
            const auto& x=keys[a];const auto& y=keys[b];
            if(x.distance<8||y.distance<8){
                if(x.distance!=y.distance)return x.distance<y.distance;
                return x.rank>y.rank;
            }
            if(x.rank!=y.rank)return x.rank>y.rank;
            if(x.error!=y.error)return x.error>y.error;
            return x.distance<y.distance;
        });
    }
    const auto& terrainOrder=projected?projectedOrder:order;
    frame->fineSamples.reserve(65536);
    const bool reuse=far_sample_reuse_enabled()&&previous&&previous->refined&&previous->coarseSource==source&&
        previous->cells.size()==source->cells.size()&&previous->refinementHydrology==localHydrology;
    const auto hydro=[&](int cx,int cz,int x,int z){
        return localHydrology&&std::max(std::abs(int64_t(x)-int64_t(cx)*Config::chunk_size),
            std::abs(int64_t(z)-int64_t(cz)*Config::chunk_size))<16*Config::chunk_size;
    };
    static const bool historyEnabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_TURN_HISTORY");return !v||v[0]!='0';
    }();
    const bool keepHistory=projected&&allowHistory&&historyEnabled&&reuse&&previous->detailViewOctant>=0;
    const auto* history=keepHistory?previous->turnHistory.get():nullptr;
    if(history&&(history->source!=source.get()||history->hydrology!=localHydrology||
        history->ranges.size()!=source->cells.size()))history=nullptr;
    const auto wholeCompatible=[&](const Far_Horizon_Cell& c,int n,int oldX,int oldZ){
        if(!localHydrology||(centerX==oldX&&centerZ==oldZ))return true;
        const int w=c.w*Config::chunk_size/n,d=c.d*Config::chunk_size/n;
        const int x0=c.x*Config::chunk_size+w/2,z0=c.z*Config::chunk_size+d/2;
        const int x1=x0+(n-1)*w,z1=z0+(n-1)*d;
        const auto classify=[&](int cx,int cz){
            const int64_t x=int64_t(cx)*Config::chunk_size,z=int64_t(cz)*Config::chunk_size;
            const int64_t near=std::max(std::max(int64_t(x0)-x,x-int64_t(x1)),
                                        std::max(int64_t(z0)-z,z-int64_t(z1)));
            const int64_t far=std::max(std::max(std::abs(x-x0),std::abs(x-x1)),
                                       std::max(std::abs(z-z0),std::abs(z-z1)));
            return far<16*Config::chunk_size?1:near>=16*Config::chunk_size?0:-1;
        };
        const int cls=classify(centerX,centerZ);
        return cls>=0&&cls==classify(oldX,oldZ);
    };
    int lastSelectedBand=-1,lastSkippedBand=-1;
    for(const auto k:terrainOrder){
        if(stop.stop_requested())return {};
        auto& c=frame->cells[k];const int near=distance(k);
        const int n=near<2?32:near<8?16:near<32?8:4;
        if(n<=c.detailN)continue;
        const uint32_t count=uint32_t(n*n);
        const int band=far_refinement_distance_band(near);
        if(count>maxSamples-frame->refinedSamples){
            lastSkippedBand=band;
            if(lastSelectedBand==band||(projected&&near>=8))frame->detailViewSensitive=true;
            continue;
        }
        if(lastSkippedBand==band)frame->detailViewSensitive=true;
        lastSelectedBand=band;
        const int w=c.w*Config::chunk_size/n,d=c.d*Config::chunk_size/n;
        c.detailN=uint8_t(n);
        if(n>8)c.fineOffset=uint32_t(frame->fineSamples.size());
        const auto* old=reuse?&previous->cells[k]:nullptr;
        const bool reusable=old&&old->detailN==n&&
            (n<=8||(old->fineOffset!=UINT32_MAX&&size_t(old->fineOffset)+count<=previous->fineSamples.size()));
        // Same immutable source + identical sample footprint and hydrology
        // policy. A stationary turn also covers mixed ring-edge cells.
        if(reusable&&wholeCompatible(c,n,previous->detailCenterX,previous->detailCenterZ)){
            if(n>8)frame->fineSamples.insert(frame->fineSamples.end(),previous->fineSamples.begin()+old->fineOffset,
                previous->fineSamples.begin()+old->fineOffset+count);
            else{c.detailHeight=old->detailHeight;c.detailMaterial=old->detailMaterial;}
            frame->reusedSamples+=count;frame->refinedSamples+=count;continue;
        }
        const auto* hr=history&&n<=8?&history->ranges[k]:nullptr;
        const bool historyMatch=hr&&hr->n==n&&hr->offset!=UINT32_MAX&&size_t(hr->offset)+count<=history->samples.size();
        if(historyMatch&&wholeCompatible(c,n,history->centerX,history->centerZ)){
            for(size_t i=0;i<count;++i){const auto v=history->samples[size_t(hr->offset)+i];c.detailHeight[i]=v.height;c.detailMaterial[i]=v.material;}
            frame->historyReusedSamples+=count;frame->reusedSamples+=count;frame->refinedSamples+=count;continue;
        }
        for(int j=0;j<n;++j)for(int i=0;i<n;++i){
            if(stop.stop_requested())return {};
            const int x=c.x*Config::chunk_size+i*w+w/2,z=c.z*Config::chunk_size+j*d+d/2;
            const size_t slot=size_t(j)*n+i;
            Far_Surface_Sample sample{};
            if(reusable&&hydro(centerX,centerZ,x,z)==hydro(previous->detailCenterX,previous->detailCenterZ,x,z)){
                sample=n>8?previous->fineSamples[size_t(old->fineOffset)+slot]:
                    Far_Surface_Sample{old->detailHeight[slot],old->detailMaterial[slot]};
                ++frame->reusedSamples;
            }else if(historyMatch&&hydro(centerX,centerZ,x,z)==hydro(history->centerX,history->centerZ,x,z)){
                sample=history->samples[size_t(hr->offset)+slot];++frame->reusedSamples;++frame->historyReusedSamples;
            }else{
                const auto value=far_surface_detail(detail,x,z,std::max(w,d));
                sample={int16_t(std::clamp(value.first,Config::world_min_y,Config::world_max_y)),uint16_t(value.second)};
            }
            if(n>8)frame->fineSamples.push_back(sample);
            else{c.detailHeight[slot]=sample.height;c.detailMaterial[slot]=sample.material;}
        }
        frame->refinedSamples+=count;
    }
    // A bounded secondary lane allocates finer actual samples for visible
    // inland channels. It does not steal the ordinary near/relief budget,
    // with a smaller forward-prioritized tier during movement. Reuse must satisfy
    // the same immutable source and local hydrology contract.
    if(localHydrology&&far_inland_detail_enabled()){
        const uint32_t riverBudget=maxSamples>=160000?far_inland_detail_budget:
            maxSamples>=96000?far_inland_motion_budget:far_inland_pressure_budget;
        struct RiverCandidate{size_t k;int edge,distance,rank;uint64_t mask;uint32_t queries;bool reusable;};
        std::vector<RiverCandidate> candidates;
        for(size_t k=0;k<frame->cells.size();++k){
            if(stop.stop_requested())return {};
            const auto& c=frame->cells[k];const int d=distance(k);
            if(d<8||d>=16||c.w!=1||c.d!=1||c.detailN!=8)continue;
            const int edge=far_inland_transition_count(c,frame->sea,frame->waterId);
            if(!edge)continue;
            const auto* old=reuse?&previous->cells[k]:nullptr;
            const bool compatible=old&&old->detailN==16&&old->fineOffset!=UINT32_MAX&&
                size_t(old->fineOffset)+256<=previous->fineSamples.size()&&
                previous->riverMasks.size()==source->cells.size()&&previous->riverMasks[k]&&
                wholeCompatible(c,16,previous->detailCenterX,previous->detailCenterZ);
            if(maxSamples<96000&&!compatible)continue;
            const int rank=facing<0?0:far_refinement_facing_rank(c,centerX,centerZ,facing);
            const uint64_t mask=maxSamples<96000?previous->riverMasks[k]:
                far_inland_mask_enabled()?far_inland_refine_mask(c,frame->sea,frame->waterId):UINT64_MAX;
            const auto queries=uint32_t(std::popcount(mask)*4);
            if(queries)candidates.push_back({k,edge,d,rank,mask,queries,compatible});
        }
        // If the sparse set fits completely, retain the canonical full fine
        // representation rather than approximating unqueried land/shore.
        if(maxSamples>=96000&&candidates.size()<=riverBudget/256){
            for(auto& candidate:candidates){candidate.mask=UINT64_MAX;candidate.queries=256;}
        }
        for(auto& candidate:candidates){
            if(candidate.reusable&&previous->riverMasks[candidate.k]!=candidate.mask)candidate.reusable=false;
        }
        std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){
            if(a.rank!=b.rank)return a.rank>b.rank;
            const int l=a.edge*(b.distance+8),r=b.edge*(a.distance+8);
            return l!=r?l>r:a.distance<b.distance;
        });
        for(const auto& candidate:candidates){
            if(stop.stop_requested())return {};
            if(frame->riverSamples+256>riverBudget*3)break;
            if(frame->riverSampleQueries+candidate.queries>riverBudget)continue;
            if(frame->riverMasks.empty())frame->riverMasks.resize(frame->cells.size());
            frame->riverMasks[candidate.k]=candidate.mask;
            auto& c=frame->cells[candidate.k];constexpr int n=16;
            const int w=c.w*Config::chunk_size/n,d=c.d*Config::chunk_size/n;
            c.detailN=n;c.fineOffset=uint32_t(frame->fineSamples.size());
            if(candidate.reusable){
                const auto offset=previous->cells[candidate.k].fineOffset;
                frame->fineSamples.insert(frame->fineSamples.end(),previous->fineSamples.begin()+offset,
                    previous->fineSamples.begin()+offset+256);
                frame->riverReusedSamples+=256;frame->riverReusedQueries+=candidate.queries;
            }else{
                for(int z=0;z<n;++z)for(int x=0;x<n;++x){
                    if(stop.stop_requested())return {};
                    const size_t coarse=size_t(z/2)*8+x/2;
                    if(candidate.mask&(uint64_t{1}<<coarse)){
                        const auto v=far_surface_detail(detail,c.x*Config::chunk_size+x*w+w/2,
                            c.z*Config::chunk_size+z*d+d/2,std::max(w,d));
                        frame->fineSamples.push_back({int16_t(std::clamp(v.first,Config::world_min_y,Config::world_max_y)),uint16_t(v.second)});
                    }else frame->fineSamples.push_back({c.detailHeight[coarse],c.detailMaterial[coarse]});
                }
            }
            frame->riverSamples+=256;frame->riverSampleQueries+=candidate.queries;
        }
    }
    // Store only the exact primary terrain samples of the preceding view
    // which are absent or policy-incompatible in this new primary frame.
    // Its own secondary history is never copied; no frame chain is formed.
    if(keepHistory&&previous->detailViewOctant!=facing)try{
        auto saved=std::make_shared<Far_Turn_History>();
        saved->source=source.get();saved->centerX=previous->detailCenterX;saved->centerZ=previous->detailCenterZ;
        saved->hydrology=localHydrology;saved->ranges.resize(source->cells.size());
        saved->samples.reserve(Far_Turn_History::maxSamples);
        for(size_t k=0;k<source->cells.size();++k){
            if(stop.stop_requested())return {};
            const auto& before=previous->cells[k];const auto& after=frame->cells[k];
            const int n=before.detailN;
            if(n<1||n>8||n<=source->cells[k].detailN||before.reliefDetail||before.shoreDetail||before.materialDetail)continue;
            if(far_horizon_distance(previous->detailCenterX,previous->detailCenterZ,before.x,before.z,before.w,before.d)<8)continue;
            if(after.detailN==n&&wholeCompatible(after,n,previous->detailCenterX,previous->detailCenterZ))continue;
            const size_t count=size_t(n)*n;
            if(count>Far_Turn_History::maxSamples-saved->samples.size())break;
            saved->ranges[k]={uint32_t(saved->samples.size()),uint8_t(n)};
            for(size_t i=0;i<count;++i)saved->samples.push_back({before.detailHeight[i],before.detailMaterial[i]});
        }
        if(!saved->samples.empty()){
            frame->historyStoredSamples=uint32_t(saved->samples.size());
            frame->historyBytes=uint32_t(sizeof(Far_Turn_History)+saved->ranges.capacity()*sizeof(Far_Turn_History::Range)+
                saved->samples.capacity()*sizeof(Far_Surface_Sample));
            frame->turnHistory=std::move(saved);
        }
    }catch(const std::bad_alloc&){/* optional cache; primary frame is valid */}
    if(source->outerDetail&&far_relief_detail_enabled()&&
       !refine_far_relief(*frame,*source,previous,centerX,centerZ,maxSamples>=160000,detail,stop))return {};
    if(source->outerDetail&&far_shore_detail_enabled()&&
       !refine_far_shores(*frame,*source,previous,centerX,centerZ,maxSamples>=160000,detail,stop))return {};
    if(source->outerDetail&&far_material_detail_enabled()&&
       !refine_far_materials(*frame,*source,previous,centerX,centerZ,maxSamples>=160000,detail,stop))return {};
    if constexpr(std::is_invocable_v<Tree,int,int,int>){
        if(far_tree_recentering_enabled()&&!refine_far_trees(*frame,*source,previous,order,centerX,centerZ,sampleBudget,tree,stop))return {};
        if(far_woodland_detail_enabled()&&!refine_far_woodland(*frame,*source,previous,centerX,centerZ,maxSamples>=160000,tree,stop))return {};
    }
    if constexpr(std::is_invocable_v<Entrance,int,int,std::stop_token>){
        if(far_entrance_detail_enabled()&&!refine_far_entrances(*frame,*source,previous,order,centerX,centerZ,maxSamples>=160000,entrance,stop))return {};
    }
    if constexpr(std::is_invocable_v<Landmark,const std::shared_ptr<const Far_Settlement_Frame>&,std::stop_token>){
        if(far_landmarks_enabled()){
            if(previous&&previous->coarseSource==source&&previous->landmarksReady){
                frame->settlements=previous->settlements;frame->landmarksReady=true;
            }else try{
                frame->settlements=landmark(source->settlements,stop);
                if(stop.stop_requested())return {};
                frame->landmarksReady=true;
            }catch(const std::bad_alloc&){ /* preserve the ordinary refined image */ }
        }
    }
    return frame->refinedSamples||frame->riverSamples||frame->reliefSamples||frame->shoreSamples||frame->materialSamples||frame->woodlandTrees||frame->entranceCutPatches||frame->settlements!=source->settlements?frame:nullptr;
}
inline bool far_recenter_carry_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_RECENTER_CARRY");return !v||v[0]!='0';
    }();return enabled&&far_sample_reuse_enabled();
}
// The complete replacement overview is built first. Retain compatible fine
// patches from the outgoing overview as an immutable transitional image.
// No new height queries, no authoritative cells, no chain of older frames.
// The next normal refinement uses the new coarse source and the same
// per-sample hydrology proof it uses for ordinary recentering.
inline std::shared_ptr<const Far_Horizon_Frame> carry_far_refinement(
        const std::shared_ptr<const Far_Horizon_Frame>& base,
        const std::shared_ptr<const Far_Horizon_Frame>& previous,std::stop_token stop={}){
    if(!far_recenter_carry_enabled()||!base||!previous||!previous->refined||
       !previous->coarseSource||base->refined||!base->coarseOwner||!base->coarseGeneration||
       base->coarseOwner!=previous->coarseOwner||base->coarseGeneration!=previous->coarseGeneration||
       base->sea!=previous->sea||base->waterId!=previous->waterId||
       base->fine!=previous->fine||base->middleDetail!=previous->middleDetail||
       base->outerDetail!=previous->outerDetail||
       base->coarseRepresentative!=previous->coarseRepresentative||
       base->coarseHydrology!=previous->coarseHydrology||
       base->coarseHydrology!=previous->refinementHydrology||
       previous->cells.size()!=previous->coarseSource->cells.size()||
       std::abs(int64_t(base->centerX)-previous->centerX)>=128||
       std::abs(int64_t(base->centerZ)-previous->centerZ)>=128||stop.stop_requested())return base;
    const auto key=[](int x,int z){return (uint64_t(uint32_t(x))<<32)|uint32_t(z);};
    std::unordered_map<uint64_t,size_t> oldCells;oldCells.reserve(previous->cells.size());
    for(size_t k=0;k<previous->cells.size();++k){
        const auto& c=previous->cells[k];const auto& coarse=previous->coarseSource->cells[k];
        if(c.detailN<=coarse.detailN||c.reliefDetail||c.shoreDetail||c.materialDetail||
           c.x!=coarse.x||c.z!=coarse.z||c.w!=coarse.w||c.d!=coarse.d)continue;
        oldCells.emplace(key(c.x,c.z),k);
    }
    struct Match{size_t next,old;int distance;};
    std::vector<Match> matches;matches.reserve(oldCells.size());
    for(size_t k=0;k<base->cells.size();++k){
        if(stop.stop_requested())return base;
        const auto& c=base->cells[k];const int distance=far_horizon_distance(base->centerX,base->centerZ,c.x,c.z,c.w,c.d);
        if(distance>=64||!c.detailN)continue;
        const auto it=oldCells.find(key(c.x,c.z));if(it==oldCells.end())continue;
        const auto& old=previous->cells[it->second];const auto n=old.detailN;const size_t count=size_t(n)*n;
        if(c.w!=old.w||c.d!=old.d||c.detailN>=n||n>32||
           (n>8&&(old.fineOffset==UINT32_MAX||size_t(old.fineOffset)+count>previous->fineSamples.size())))continue;
        matches.push_back({k,it->second,distance});
    }
    if(matches.empty())return base;
    std::stable_sort(matches.begin(),matches.end(),[](const auto& a,const auto& b){return a.distance<b.distance;});
    auto out=std::make_shared<Far_Horizon_Frame>(*base);
    out->refined=true;out->coarseSource=base;
    out->detailCenterX=previous->detailCenterX;out->detailCenterZ=previous->detailCenterZ;out->detailViewOctant=previous->detailViewOctant;out->detailViewSensitive=previous->detailViewSensitive;
    out->refinementHydrology=previous->refinementHydrology;
    // requestedSamples remains zero: this is not a completed refinement.
    out->fineSamples.reserve(std::min<size_t>(previous->fineSamples.size(),160000));
    for(const auto& match:matches){
        if(stop.stop_requested())return base;
        auto& c=out->cells[match.next];const auto& old=previous->cells[match.old];
        const auto n=old.detailN;const uint32_t count=uint32_t(n)*n;
        if(count>160000-out->carriedSamples)continue;
        c.detailN=n;
        if(n>8){
            c.fineOffset=uint32_t(out->fineSamples.size());
            out->fineSamples.insert(out->fineSamples.end(),previous->fineSamples.begin()+old.fineOffset,
                previous->fineSamples.begin()+old.fineOffset+count);
        }else{c.detailHeight=old.detailHeight;c.detailMaterial=old.detailMaterial;}
        ++out->carriedCells;out->carriedSamples+=count;
    }
    out->refinedSamples=out->carriedSamples;
    return out->carriedSamples?out:base;
}
class Far_Horizon_Lane {
    std::shared_ptr<const Far_Horizon_Frame> current_,pending_;
    std::mutex mutex_;
    std::atomic<bool> complete_{false};
    bool failed_=false,workerRefinement_=false;
    std::weak_ptr<const Far_Horizon_Frame> refinementAttempt_;
    Far_Fine_Demand_Controller demandController_;
    int refinementX_=0,refinementZ_=0,refinementView_=-1;uint32_t refinementBudget_=0;
    std::chrono::steady_clock::time_point lastViewRetarget_{};
    int requestX_=0,requestZ_=0;
    // Declared last: stop/join before the other data it accesses is destroyed.
    std::jthread worker_;
public:
    Far_Horizon_Lane()=default;
    ~Far_Horizon_Lane(){if(worker_.joinable())worker_.request_stop();}
    Far_Horizon_Lane(const Far_Horizon_Lane&)=delete;
    Far_Horizon_Lane& operator=(const Far_Horizon_Lane&)=delete;
    // Owner-only receipt: a complete immutable result can be accepted
    // independently of expensive simulation collection/scheduling.
    bool collect_finished(){
        if(!worker_.joinable()||!complete_.load(std::memory_order_acquire))return false;
        worker_.join();
        std::lock_guard lock(mutex_);
        if(pending_){current_=std::move(pending_);failed_=false;return true;}
        if(!workerRefinement_)failed_=true;
        return false;
    }
    template<class Build> void update(int x,int z,Build build,bool allowCarry=true,int leadX=0,int leadZ=0){
        collect_finished();
        if(worker_.joinable())return;
        const auto snap=[](int64_t n){const int64_t v=n+8;return int(std::clamp((v>=0?v/16:(v-15)/16)*16,
            int64_t(INT32_MIN),int64_t(INT32_MAX)));};
        // Never predict the first overview; use the current player for the
        // recenter threshold, and only bias the new snapped center.
        const bool lead=bool(current_)&&far_coarse_lead_enabled();
        const int sx=snap(int64_t(x)+(lead?std::clamp(leadX,-9,9):0)),
                  sz=snap(int64_t(z)+(lead?std::clamp(leadZ,-9,9):0));
        if((current_&&std::max(std::abs(int64_t(x)-current_->centerX),std::abs(int64_t(z)-current_->centerZ))<32)||
           (failed_&&sx==requestX_&&sz==requestZ_))return;
        requestX_=sx;requestZ_=sz;failed_=false;workerRefinement_=false;complete_.store(false,std::memory_order_relaxed);
        try{worker_=std::jthread([this,x=sx,z=sz,previous=allowCarry?current_:nullptr,build=std::move(build)](std::stop_token stop){
            std::shared_ptr<const Far_Horizon_Frame> result;
            try{result=build(x,z,stop);}catch(...){}
            if(result&&!stop.stop_requested())try{result=carry_far_refinement(result,previous,stop);}catch(...){}
            if(stop.stop_requested())result.reset();
            {std::lock_guard lock(mutex_);pending_=std::move(result);}
            complete_.store(true,std::memory_order_release);
        });}catch(...){failed_=true;}
    }
    Far_Fine_Demand adaptive_demand(double x,double z,std::chrono::steady_clock::time_point now,unsigned memoryPressure) noexcept{
        return demandController_.observe(x,z,now,memoryPressure);
    }
    std::pair<int,int> coarse_lead()const noexcept{return demandController_.coarse_lead();}
    template<class Refine> void refine_once(int x,int z,Refine refine,Far_Fine_Demand demand={},int viewOctant=-1){
        if(worker_.joinable()||!current_||!demand.samples||!far_progressive_detail_enabled())return;
        const int view=far_refinement_view_octant(demand.samples,viewOctant);
        const auto now=std::chrono::steady_clock::now();
        const bool turn=view>=0&&current_->refined&&current_->detailViewSensitive&&current_->requestedSamples==demand.samples&&
            current_->detailViewOctant!=view&&(lastViewRetarget_==std::chrono::steady_clock::time_point{}||
                now-lastViewRetarget_>=std::chrono::milliseconds(300));
        if(current_->refined&&std::max(std::abs(int64_t(x)-current_->detailCenterX),
                                      std::abs(int64_t(z)-current_->detailCenterZ))<demand.recenter&&current_->requestedSamples>=demand.samples&&!turn)return;
        const auto snap=[](int v){const int64_t n=int64_t(v)+2;return int((n>=0?n/4:(n-3)/4)*4);};
        const int fx=snap(x),fz=snap(z);
        // Reuse the original complete footprint, not a chain of fine frames.
        const auto base=current_->coarseSource?current_->coarseSource:current_;
        if(refinementAttempt_.lock()==base&&refinementX_==fx&&refinementZ_==fz&&refinementBudget_==demand.samples&&refinementView_==view)return;
        refinementAttempt_=base;refinementX_=fx;refinementZ_=fz;refinementBudget_=demand.samples;refinementView_=view;
        if(turn)lastViewRetarget_=now;
        workerRefinement_=true;complete_.store(false,std::memory_order_relaxed);
        try{worker_=std::jthread([this,base,previous=current_,fx,fz,budget=demand.samples,refine=std::move(refine)](std::stop_token stop){
            std::shared_ptr<const Far_Horizon_Frame> result;
            try{result=refine(base,previous,fx,fz,budget,stop);}catch(...){}
            {std::lock_guard lock(mutex_);pending_=std::move(result);}
            complete_.store(true,std::memory_order_release);
        });}catch(...){/* the coherent initial frame is still available */}
    }
    bool ready()const noexcept{return bool(current_)||failed_;}
    std::shared_ptr<const Far_Horizon_Frame> snapshot()const noexcept{return current_;}
};
}
