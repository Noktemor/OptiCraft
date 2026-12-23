#pragma once
#include "rendering/vulkan/entities/FarItemVertex.h"
#include "rendering/vulkan/entities/Far_Paged_Records.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <bit>
#include <vector>

namespace OptiCraft::Vulkan {
// Per-face instance record. All four X/Z corners follow the normal's
// winding; retain their independent Y coordinates for sloping LOD skirts.
struct FarItemQuad {
    float x0,x1,z0,z1;
    std::array<float,4> y;
    float u0,v0,u1,v1;
    uint32_t face;
    FarItemVertex vertex(uint32_t corner)const noexcept {
        const unsigned dir=face&7u;
        const bool bc=corner==1||corner==2,ab=corner<2;
        float x=bc?x1:x0,z=ab?z1:z0;
        switch(dir){
        case 0:x=x1;z=bc?z0:z1;break;
        case 1:x=x0;z=bc?z1:z0;break;
        case 2:break;
        case 3:z=ab?z0:z1;break;
        case 4:z=z1;break;
        case 5:z=z0;x=bc?x0:x1;break;
        }
        return {x,y[corner],z,bc?u1:u0,corner>=2?v1:v0,face};
    }
    // Canonical terrain rectangles have a proven axis and winding. The
    // generic pack remains checked for arbitrary geometry. Integer face
    // attributes are constrained by the caller's terrain rules.
    static uint32_t canonical_face(uint32_t dir,uint32_t scale8,uint32_t light)noexcept{
        assert(dir<6&&scale8>=8&&scale8<=256&&light<=511);
        return dir|(scale8<<3)|(light<<12);
    }
    static FarItemQuad canonical_rect(float x,float X,float z,float Z,float bottom,float top,
            float u0,float v0,float u1,float v1,uint32_t face)noexcept{
        const auto dir=face&7u;
        assert(x<=X&&z<=Z&&bottom<=top&&dir<6);
        if(dir==0)x=X;else if(dir==1)X=x;
        else if(dir==4)z=Z;else if(dir==5)Z=z;
        const float lo=dir==2?top:bottom,hi=dir==3?bottom:top;
        return {x,X,z,Z,{lo,lo,hi,hi},u0,v0,u1,v1,face};
    }
    static FarItemQuad pack(const std::array<std::array<float,3>,4>& points,
                             float u0,float v0,float u1,float v1,uint32_t face){
        const auto& a=points[0];const auto& c=points[2];
        FarItemQuad q{std::min(a[0],c[0]),std::max(a[0],c[0]),
            std::min(a[2],c[2]),std::max(a[2],c[2]),
            {a[1],points[1][1],c[1],points[3][1]},u0,v0,u1,v1,face};
        for(uint32_t n=0;n<4;++n){
            const auto v=q.vertex(n);
            if(v.x!=points[n][0]||v.z!=points[n][2])
                throw std::invalid_argument("far quad XZ winding");
        }
        return q;
    }
};
static_assert(sizeof(FarItemQuad)==52);
// Lossless canonical quad encoding. Signed zero and NaN payloads are
// checked by their bits, rather than floating-point equality.
struct FarItemQuadCompact {
    float x0,x1,z0,z1;
    std::array<float,2> y;
    float u0,v0,u1,v1;
    uint32_t face;
    static bool accepts(const FarItemQuad& v)noexcept{
        return std::bit_cast<uint32_t>(v.y[0])==std::bit_cast<uint32_t>(v.y[1])&&
               std::bit_cast<uint32_t>(v.y[2])==std::bit_cast<uint32_t>(v.y[3]);
    }
    static FarItemQuadCompact pack(const FarItemQuad& v)noexcept{
        assert(accepts(v));return {v.x0,v.x1,v.z0,v.z1,{v.y[0],v.y[2]},v.u0,v.v0,v.u1,v.v1,v.face};
    }
    FarItemQuad expand()const noexcept{
        return {x0,x1,z0,z1,{y[0],y[0],y[1],y[1]},u0,v0,u1,v1,face};
    }
};
static_assert(sizeof(FarItemQuadCompact)==44);
class FarQuadStorage {
public:
    bool compact()const noexcept{return compact_;}
    void enableCompact(bool enabled,bool paged=false)noexcept{assert(empty());compact_=enabled;paged_=enabled&&paged;}
    bool paged()const noexcept{return paged_;}
    size_t size()const noexcept{return compact_?(paged_?pages_.size():small_.size()):wide_.size();}
    bool empty()const noexcept{return size()==0;}
    size_t capacityBytes()const noexcept{return pages_.capacityBytes()+small_.capacity()*sizeof(FarItemQuadCompact)+wide_.capacity()*sizeof(FarItemQuad);}
    void reserve(size_t n){if(paged_)pages_.reserve(n);else if(compact_)small_.reserve(n);else wide_.reserve(n);}
    void push_back(const FarItemQuad& v){
        if(compact_&&FarItemQuadCompact::accepts(v)){auto c=FarItemQuadCompact::pack(v);if(paged_)pages_.push_back(c);else small_.push_back(c);return;}
        if(compact_){
            // A noncanonical face selects the original exact encoding for
            // the whole immutable version, including the preceding faces.
            const size_t count=size(),capacity=paged_?pages_.capacity():small_.capacity();
            wide_.reserve(std::max(capacity,count+1));
            for(size_t i=0;i<count;++i)wide_.push_back((*this)[i]);
            pages_.release();std::vector<FarItemQuadCompact>{}.swap(small_);compact_=paged_=false;
        }
        wide_.push_back(v);
    }
    FarItemQuad operator[](size_t n)const noexcept{return compact_?(paged_?pages_[n].expand():small_[n].expand()):wide_[n];}
    const auto& wide()const noexcept{return wide_;}
    const auto& small()const noexcept{return small_;}
    size_t pageCount()const noexcept{return paged_?pages_.pageCount():0;}
    std::span<const FarItemQuadCompact> page(size_t p)const noexcept{return pages_.page(p);}
    void clear()noexcept{wide_.clear();small_.clear();pages_.clear();}
    // Keep the format for rebinds of a GPU-owned revision.
    void release()noexcept{std::vector<FarItemQuad>{}.swap(wide_);std::vector<FarItemQuadCompact>{}.swap(small_);pages_.release();}
private:
    bool compact_=false,paged_=false;
    FarPagedRecords<FarItemQuadCompact> pages_;
    std::vector<FarItemQuadCompact> small_;
    std::vector<FarItemQuad> wide_;
};
}
