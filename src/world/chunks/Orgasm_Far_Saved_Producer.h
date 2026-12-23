#pragma once
#include "world/chunks/Orgasm_Far_Saved.h"
#include "world/chunks/Orgasm_Far_Saved_Heights.h"
#include "world/chunks/Orgasm_Far_Cut.h"
#include "world/storage/Region_File.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <stop_token>
namespace Chunk_Residency {
inline bool far_saved_detail_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SAVED_DETAIL");return !v||v[0]!='0';
    }();return enabled;
}
inline bool far_saved_empty_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SAVED_EMPTY");return !v||v[0]!='0';}();
    return enabled;
}
inline bool far_saved_cut_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SAVED_CUT");return !v||v[0]!='0';}();
    return enabled;
}
// Actual occupied full solid cubes above the sampled natural terrain. Greedy
// boxes merge only the same real ID and never fill a hollow or invent volume.
template<class Height,class Solid>
bool extract_saved_boxes(const Chunk_Block_Grid& grid,const Visual_Record& record,Height height,Solid solid,
        std::vector<Far_Saved_Box>& out,size_t limit,std::stop_token stop={},bool* potentialCut=nullptr,
        bool contiguousFilter=[] { const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SAVED_CONTIGUOUS_FILTER");return !v||v[0]!='0'; }()){
    constexpr int N=32;std::array<Block_ID,N*N*N> ids{};
    grid.unpack(ids.data());
    const auto at=[](int x,int y,int z){return (y*N+z)*N+x;};
    std::array<uint8_t,N*N> candidate{};
    std::array<int,N*N> margins;
    int minMargin=INT32_MAX,maxMargin=INT32_MIN;
    bool any=false;
    for(int z=0;z<N;++z)for(int x=0;x<N;++x){
        if(stop.stop_requested())return false;
        const int natural=height(record.x*N+x,record.z*N+z),margin=natural+2;
        if(potentialCut){
            int top=N-1;while(top>=0&&!ids[at(x,top,z)])--top;
            const int local=natural-record.y*N;
            if(top>=2&&local<=30&&local-top>=3&&solid(ids[at(x,top,z)],record.y*N+top))
                candidate[z*N+x]=1;
        }
        if(contiguousFilter){
            margins[z*N+x]=margin;minMargin=std::min(minMargin,margin);maxMargin=std::max(maxMargin,margin);
        }else for(int y=0;y<N;++y){
            auto& id=ids[at(x,y,z)];
            if(record.y*N+y<=margin||!solid(id,record.y*N+y))id=0;
        }
    }
    if(contiguousFilter){
        // IDs are Y-major. Reject entire buried layers, then scan the
        // surviving layers contiguously rather than walking strided columns.
        for(int y=0;y<N;++y){
            const int wy=record.y*N+y;auto* layer=ids.data()+size_t(y)*N*N;
            if(wy<=minMargin){std::fill_n(layer,N*N,Block_ID{0});continue;}
            if(wy>maxMargin){
                for(int i=0;i<N*N;++i){auto& id=layer[i];if(id&&!solid(id,wy))id=0;any|=id!=0;}
            }else{
                for(int i=0;i<N*N;++i){auto& id=layer[i];if(wy<=margins[i]||(id&&!solid(id,wy)))id=0;any|=id!=0;}
            }
        }
    }
    if(potentialCut){
        *potentialCut=false;
        for(int z=2;z<N-2&&!*potentialCut;z+=2)for(int x=2;x<N-2;++x)
            if(candidate[z*N+x]&&candidate[z*N+x+1]&&candidate[(z+1)*N+x]&&candidate[(z+1)*N+x+1]){
                *potentialCut=true;break;
            }
    }
    if(contiguousFilter&&!any){std::vector<Far_Saved_Box>{}.swap(out);return true;}
    std::vector<Far_Saved_Box> local;
    for(int y=0;y<N;++y)for(int z=0;z<N;++z)for(int x=0;x<N;++x){
        const auto id=ids[at(x,y,z)];if(!id)continue;
        if(stop.stop_requested()||local.size()>=limit)return false;
        int X=x+1,Y=y+1,Z=z+1;
        while(X<N&&ids[at(X,y,z)]==id)++X;
        const auto row=[&](int yy,int zz){for(int xx=x;xx<X;++xx)if(ids[at(xx,yy,zz)]!=id)return false;return true;};
        while(Z<N&&row(y,Z))++Z;
        while(Y<N){
            bool all=true;for(int zz=z;zz<Z&&all;++zz)all=row(Y,zz);
            if(!all)break;++Y;
        }
        for(int yy=y;yy<Y;++yy)for(int zz=z;zz<Z;++zz)for(int xx=x;xx<X;++xx)ids[at(xx,yy,zz)]=0;
        local.push_back({uint8_t(x),uint8_t(y),uint8_t(z),uint8_t(X),uint8_t(Y),uint8_t(Z),uint16_t(id)});
    }
    out=std::move(local);return true;
}
inline std::shared_ptr<const Far_Saved_Frame> load_far_saved(
    const std::shared_ptr<Region_File>& region,const World_Generator& gen,int cx,int cy,int cz,int near,
    std::stop_token stop={},int belowExclusive=INT32_MIN,Far_Saved_Height_Stats* statsOut=nullptr,
    bool reuseHeights=[] { const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SAVED_HEIGHT_CACHE");return !v||v[0]!='0'; }(),
    bool contiguousFilter=[] { const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SAVED_CONTIGUOUS_FILTER");return !v||v[0]!='0'; }()){
    Far_Saved_Height_Stats stats;
    const auto query=[&](int x,int z){return gen.get_height(x,z);};
    Far_Saved_Height_Cache heightCache;
    const auto finish=[&]{if(statsOut)*statsOut=stats;};
    if(!region||stop.stop_requested()||!far_saved_detail_enabled())return {};
    constexpr size_t readLimit=24,perSection=256,boxLimit=2048;
    std::vector<Region_File::Key> keys;uint64_t revision=0;
    if(!region->collect_visual_candidates({cx,cy,cz},128,128,keys,revision,std::min(127,near+1),belowExclusive))return {};
    // Skip likely wholly underground sections before reading their payload.
    // This is a conservative omission only, never evidence of no edit.
    std::vector<Region_File::Key> possible;possible.reserve(readLimit);
    for(const auto& k:keys){
        if(stop.stop_requested())return {};
        ++stats.queries;
        if((k.y+1)*32<=query(k.x*32+16,k.z*32+16)-8)continue;
        possible.push_back(k);if(possible.size()>=readLimit)break;
    }
    keys=std::move(possible);
    if(keys.empty()){finish();return std::make_shared<Far_Saved_Frame>();}
    std::vector<Chunk_Block_Grid> grids(keys.size());
    std::vector<Chunk_Block_Grid*> outs;for(auto& g:grids)outs.push_back(&g);
    std::vector<Visual_Record> records;std::vector<uint8_t> ok;
    if(!region->read_visual_batch(keys,outs,revision,records,ok)||stop.stop_requested())return {};
    auto result=std::make_shared<Far_Saved_Frame>();result->readSections=keys.size();
    size_t exactBaselineBudget=4;
    constexpr size_t cutFaceLimit=8192,sectionFaceLimit=4096;
    for(size_t i=0;i<keys.size();++i){
        if(stop.stop_requested())return {};
        if(!ok[i])continue;
        const auto& key=keys[i];
        auto* heights=reuseHeights?heightCache.find_or_add(key.x,key.z):nullptr;
        const auto height=[&](int x,int z){
            if(heights)return heights->get(x-key.x*32,z-key.z*32,query,stats);
            ++stats.queries;return query(x,z);
        };
        // Confirmed authored empty upper section: remove ghost sky/treetop
        // surfaces, never infer ordinary ground excavation or a lower floor.
        if(far_saved_empty_enabled()&&keys[i].y>=6&&grids[i].is_uniform()&&
           grids[i].uniform_block()==Block_Types::Air){
            bool above=true;
            for(int z=0;z<32&&above;++z)for(int x=0;x<32;++x){
                if(height(keys[i].x*32+x,keys[i].z*32+z)+2>=keys[i].y*32){above=false;break;}
            }
            if(above){result->empty.push_back({keys[i].x,keys[i].y,keys[i].z});result->records.push_back(records[i]);continue;}
        }
        std::vector<Far_Saved_Box> boxes;
        const auto solid=[](Block_ID id,int y){
            if(!id)return false;
            const auto b=static_cast<Block_Types>(id);
            if(b==Block_Types::Oak_Log||b==Block_Types::Birch_Log||b==Block_Types::Spruce_Log||
               b==Block_Types::Jungle_Log||b==Block_Types::Acacia_Log||b==Block_Types::Slimewood_Log||
               b==Block_Types::Cloud_Stone||(y>=200&&b==Block_Types::Grass))return false;
            const auto& p=get_block_props(id);
            return p.is_solid&&p.is_opaque&&!p.is_item&&p.mesh_type==Block_Mesh_Type::Solid&&p.shape==Block_Shape::None;
        };
        bool potentialCut=false;
        if(!extract_saved_boxes(grids[i],records[i],height,
                                solid,boxes,std::min(perSection,boxLimit-result->boxes),stop,
                                far_saved_cut_enabled()&&exactBaselineBudget?&potentialCut:nullptr,contiguousFilter)){
            ++result->omitted;continue;
        }
        std::vector<Far_Saved_Face> faces;
        Far_Saved_Cut cut;
        if(potentialCut&&exactBaselineBudget&&result->faces<cutFaceLimit){
            const int h=height(key.x*32+16,key.z*32+16);
            // Avoid generating the baseline for clearly above-ground
            // sections; exact section and prepared height proof follows.
            if(h>=key.y*32-8&&h<(key.y+1)*32+8){
                --exactBaselineBudget;
                const auto prep=gen.prepare_chunk_column(key.x,key.z,{key.y});
                const int* heights=gen.prepared_terrain_heights(prep);
                if(heights&&!stop.stop_requested()){
                    Chunk_Block_Grid baseline;
                    gen.generate_prepared_chunk(prep,0,baseline);
                    if(!extract_far_cut(grids[i],baseline,records[i],std::span<const int>(heights,1024),
                        solid,cut,faces,std::min(sectionFaceLimit,cutFaceLimit-result->faces),stop))faces.clear();
                }
            }
        }
        if(stop.stop_requested())return {};
        if(boxes.empty()&&faces.empty())continue;
        result->boxes+=boxes.size();result->faces+=faces.size();result->records.push_back(records[i]);
        if(!faces.empty())result->cuts.push_back(std::move(cut));
        result->sections.push_back({key.x,key.y,key.z,std::move(boxes),std::move(faces)});
        if(result->boxes==boxLimit)break;
    }
    finish();return result;
}
}
