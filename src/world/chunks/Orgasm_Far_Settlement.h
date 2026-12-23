#pragma once
#include "world/generation/Structure_Pack.h"
#include "utils/configs/Config_World.h"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <iterator>
#include <memory>
#include <stop_token>
#include <utility>
#include <vector>

namespace Chunk_Residency {
// Observed occupied footprints at the global two-block grid. Preserve the
// template's actual roof heights, rather than a single AABB for a house.
struct Far_Building_Patch {
    int x=0,z=0,X=0,Z=0;
    int16_t low=0,high=0;
    uint16_t wall=0,roof=0;
    int16_t wall_sample=INT16_MAX;
};
struct Far_Settlement_Frame {
    std::vector<Far_Building_Patch> patches;
    std::vector<std::pair<int,int>> columns; // sorted, unique
    size_t sites=0,buildings=0,inspected=0,landmarks=0;
    bool covers(int x,int z)const noexcept{
        return std::binary_search(columns.begin(),columns.end(),std::pair{x,z});
    }
};
inline bool far_settlements_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SETTLEMENTS");
        return !v||v[0]!='0';
    }();
    return enabled;
}
inline int far_settlement_floor(int n,int d)noexcept{return n>=0?n/d:(n+1)/d-1;}
inline bool far_landmarks_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_LANDMARKS");return !v||v[0]!='0';
    }();return enabled;
}
inline std::pair<int,int> far_building_key(const Far_Building_Patch& p)noexcept{
    return {far_settlement_floor(p.x,2),far_settlement_floor(p.z,2)};
}

class Far_Settlement_Builder {
    std::map<std::pair<int,int>,Far_Building_Patch> patches_;
    static constexpr size_t max_patches=8192,max_voxels=524288;
    size_t buildings_=0,inspected_=0;
public:
    bool can_admit(size_t voxels,size_t patches)const noexcept{return voxels<=max_voxels-inspected_&&patches<=max_patches-patches_.size();}
    // A structure is either captured in its entirety or omitted from the
    // optional frame. Never leave a half house at a quota boundary.
    template<class Solid>
    bool add(const Structure_Template& t,const Structure_Instance& instance,
             int minX,int minZ,int maxX,int maxZ,Solid solid,std::stop_token stop={}){
        if(t.voxels.size()>max_voxels-inspected_)return false;
        inspected_+=t.voxels.size();
        std::map<std::pair<int,int>,Far_Building_Patch> local;
        for(const auto& v:t.voxels){
            if(stop.stop_requested())return false;
            if(v.y<0||v.type==Block_Types::Air||!solid(v.type))continue;
            int x,y,z;Structure_Pack::world_position(t,instance,v,x,y,z);
            if(x<minX||x>=maxX||z<minZ||z>=maxZ||y<Config::world_min_y||y>Config::world_max_y)continue;
            const auto key=std::pair{far_settlement_floor(x,2),far_settlement_floor(z,2)};
            auto [it,inserted]=local.try_emplace(key,Far_Building_Patch{x,z,x+1,z+1,int16_t(y),int16_t(y+1),uint16_t(v.type),uint16_t(v.type),v.y>0?int16_t(y):int16_t(INT16_MAX)});
            if(inserted)continue;
            auto& p=it->second;
            p.x=std::min(p.x,x);p.X=std::max(p.X,x+1);p.z=std::min(p.z,z);p.Z=std::max(p.Z,z+1);
            if(y<p.low){p.low=int16_t(y);if(p.wall_sample==INT16_MAX)p.wall=uint16_t(v.type);}
            if(v.y>0&&y<p.wall_sample){p.wall_sample=int16_t(y);p.wall=uint16_t(v.type);}
            if(y+1>p.high){p.high=int16_t(y+1);p.roof=uint16_t(v.type);}
        }
        if(local.empty())return true;
        if(local.size()>max_patches-patches_.size())return false;
        for(const auto& [key,p]:local){
            auto [it,inserted]=patches_.try_emplace(key,p);
            if(inserted)continue;
            auto& q=it->second;
            q.x=std::min(q.x,p.x);q.X=std::max(q.X,p.X);q.z=std::min(q.z,p.z);q.Z=std::max(q.Z,p.Z);
            if(p.low<q.low){q.low=p.low;if(q.wall_sample==INT16_MAX)q.wall=p.wall;}
            if(p.wall_sample<q.wall_sample){q.wall_sample=p.wall_sample;q.wall=p.wall;}
            if(p.high>q.high){q.high=p.high;q.roof=p.roof;}
        }
        ++buildings_;return true;
    }
    // The canonical Temple_Plan is already placed in world coordinates.
    // Do not replace a known village patch or partially admit a new landmark.
    template<class Plan,class Solid>
    bool add_landmark(const Plan& plan,const Far_Settlement_Frame* base,
            int minX,int minZ,int maxX,int maxZ,int minY,int maxY,Solid solid,std::stop_token stop={}){
        const auto& layout=plan.layout;
        if(layout.blocks.size()>max_voxels-inspected_)return false;
        inspected_+=layout.blocks.size();
        std::map<std::pair<int,int>,Far_Building_Patch> local;
        for(const auto& v:layout.blocks){
            if(stop.stop_requested())return false;
            if(v.y<5||v.type==Block_Types::Air||!solid(v.type))continue;
            const int x=plan.x+v.x,y=plan.y+v.y,z=plan.z+v.z;
            if(x<minX||x>=maxX||z<minZ||z>=maxZ||y<minY||y>maxY)continue;
            const auto key=std::pair{far_settlement_floor(x,2),far_settlement_floor(z,2)};
            auto [it,inserted]=local.try_emplace(key,Far_Building_Patch{x,z,x+1,z+1,int16_t(y),int16_t(y+1),uint16_t(v.type),uint16_t(v.type),int16_t(y)});
            if(inserted)continue;
            auto& q=it->second;
            q.x=std::min(q.x,x);q.X=std::max(q.X,x+1);q.z=std::min(q.z,z);q.Z=std::max(q.Z,z+1);
            if(y<q.low){q.low=int16_t(y);q.wall=q.wall_sample==INT16_MAX?uint16_t(v.type):q.wall;}
            if(y<q.wall_sample){q.wall_sample=int16_t(y);q.wall=uint16_t(v.type);}
            if(y+1>q.high){q.high=int16_t(y+1);q.roof=uint16_t(v.type);}
        }
        if(local.empty()||local.size()>max_patches-patches_.size())return false;
        for(const auto& [key,p]:local){
            (void)p;
            if(patches_.contains(key))return false;
            if(base){
                auto it=std::lower_bound(base->patches.begin(),base->patches.end(),key,[](const auto& p,const auto& k){return far_building_key(p)<k;});
                if(it!=base->patches.end()&&far_building_key(*it)==key)return false;
            }
        }
        // Entire non-overlapping landmark, or none. Node merge does not copy
        // the packed map values or allocate a second node per patch.
        patches_.merge(local);++buildings_;return true;
    }
    std::shared_ptr<const Far_Settlement_Frame> finish(size_t sites){
        auto result=std::make_shared<Far_Settlement_Frame>();
        result->sites=sites;result->buildings=buildings_;result->inspected=inspected_;
        result->patches.reserve(patches_.size());result->columns.reserve(patches_.size());
        for(const auto& [key,p]:patches_){(void)key;result->patches.push_back(p);
            result->columns.emplace_back(far_settlement_floor(p.x,Config::chunk_size),far_settlement_floor(p.z,Config::chunk_size));}
        std::sort(result->columns.begin(),result->columns.end());
        result->columns.erase(std::unique(result->columns.begin(),result->columns.end()),result->columns.end());
        return result;
    }
};
inline std::shared_ptr<const Far_Settlement_Frame> merge_far_landmarks(
        const std::shared_ptr<const Far_Settlement_Frame>& base,
        const std::shared_ptr<const Far_Settlement_Frame>& landmarks){
    if(!landmarks||landmarks->patches.empty())return base;
    auto out=std::make_shared<Far_Settlement_Frame>();
    if(base){
        out->sites=base->sites;out->buildings=base->buildings;out->inspected=base->inspected;
        out->patches.reserve(base->patches.size()+landmarks->patches.size());
        std::merge(base->patches.begin(),base->patches.end(),landmarks->patches.begin(),landmarks->patches.end(),
            std::back_inserter(out->patches),[](const auto& a,const auto& b){return far_building_key(a)<far_building_key(b);});
        out->columns.reserve(base->columns.size()+landmarks->columns.size());
        std::set_union(base->columns.begin(),base->columns.end(),landmarks->columns.begin(),landmarks->columns.end(),std::back_inserter(out->columns));
    }else{
        out->patches=landmarks->patches;out->columns=landmarks->columns;
    }
    out->landmarks=landmarks->buildings;out->inspected+=landmarks->inspected;
    return out;
}
}
