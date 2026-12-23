#pragma once
#include <vector>
#include <cstdint>
#include <cstddef>
#include <cassert>
#include <algorithm>
#include <memory>
#include <stop_token>
namespace OptiCraft::Vulkan {
// Per-column visual ownership only. Normal adaptive views use 16-bit IDs;
// an oversized externally constructed frame keeps a wide exact fallback.
class Far_Cell_Owner_Map {
    static constexpr uint16_t none=UINT16_MAX;
    std::vector<uint16_t> compact_;
    std::vector<int32_t> wide_;
public:
    Far_Cell_Owner_Map()=default;
    Far_Cell_Owner_Map(size_t columns,size_t cells,bool compact=true){
        if(compact&&cells<=none)compact_.assign(columns,none);
        else wide_.assign(columns,-1);
    }
    bool compact()const noexcept{return !compact_.empty();}
    size_t size()const noexcept{return compact()?compact_.size():wide_.size();}
    size_t bytes()const noexcept{return compact_.capacity()*sizeof(uint16_t)+wide_.capacity()*sizeof(int32_t);}
    void clear()noexcept{std::vector<uint16_t>().swap(compact_);std::vector<int32_t>().swap(wide_);}
    int32_t operator[](size_t at)const noexcept{
        assert(at<size());
        if(compact()){auto v=compact_[at];return v==none?-1:int32_t(v);}
        return wide_[at];
    }
    void fill(size_t at,size_t count,int32_t owner)noexcept{
        assert(at<=size()&&count<=size()-at&&owner>=-1);
        if(compact()){assert(owner<int32_t(none));std::fill_n(compact_.data()+at,count,owner<0?none:uint16_t(owner));}
        else std::fill_n(wide_.data()+at,count,owner);
    }
};
// The index order matters as much as the geometry: map entries refer to
// the exact ordered cells of the destination immutable frame.
template<class Frame>
bool far_owner_layout_equal(const Frame& a,const Frame& b)noexcept{
    if(a.centerX!=b.centerX||a.centerZ!=b.centerZ||a.cells.size()!=b.cells.size())return false;
    for(size_t i=0;i<a.cells.size();++i){
        const auto& x=a.cells[i];const auto& y=b.cells[i];
        if(x.x!=y.x||x.z!=y.z||x.w!=y.w||x.d!=y.d)return false;
    }
    return true;
}
template<class Frame>
std::shared_ptr<const Far_Cell_Owner_Map> prepare_far_cell_owner(const Frame& f,int side,bool compact,
    const Frame* previous=nullptr,std::shared_ptr<const Far_Cell_Owner_Map> previousMap={},std::stop_token stop={}){
    if(stop.stop_requested())return {};
    if(previous&&previousMap&&previousMap->size()==size_t(side)*side&&
       previousMap->compact()==(compact&&f.cells.size()<=UINT16_MAX)&&far_owner_layout_equal(*previous,f))
        return previousMap;
    auto map=std::make_shared<Far_Cell_Owner_Map>(size_t(side)*side,f.cells.size(),compact);
    const int ox=f.centerX-side/2,oz=f.centerZ-side/2;
    for(size_t i=0;i<f.cells.size();++i){
        if(stop.stop_requested())return {};
        const auto& c=f.cells[i];
        for(int dz=0;dz<c.d;++dz)map->fill(size_t(c.z+dz-oz)*side+c.x-ox,c.w,int32_t(i));
    }
    return map;
}
}
