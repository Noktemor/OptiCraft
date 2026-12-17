#pragma once
#include "world/lighting/Light_DOD_Kernels.h"
#include <limits>
#include <stdexcept>
#include <vector>

// Horizontal direct-sky frontier extraction. X rows are independent bit
// streams with zero halos, and Z planes have zero rows at both ends.
// Sky level 15's non-attenuating downward edges remain in the flood solver.
class Light_Sky_Seed_Masks {
    size_t nx_,nz_,row_,plane_,words_,halo_,cursor_,end_;
    std::vector<uint64_t> direct_,dark_,seeds_;
    static size_t add(size_t a,size_t b){if(a>std::numeric_limits<size_t>::max()-b)throw std::length_error("sky extent");return a+b;}
    static size_t mul(size_t a,size_t b){if(b&&a>std::numeric_limits<size_t>::max()/b)throw std::length_error("sky extent");return a*b;}
    size_t address(size_t x,size_t y,size_t z)const noexcept{return y*plane_+(z+1)*row_+halo_+x/64;}
public:
    Light_Sky_Seed_Masks(size_t nx,size_t ny,size_t nz):nx_(nx),nz_(nz),
        row_(nx<=64?1:add(add(nx,63)/64,2)),plane_(mul(row_,add(nz,2))),words_(mul(ny,plane_)),
        halo_(nx>64),cursor_(row_),end_(words_-row_),direct_(words_),dark_(words_),seeds_(words_){}
    void set(size_t x,size_t y,size_t z,bool direct,bool transparent) noexcept {
        const auto j=address(x,y,z);const auto bit=uint64_t{1}<<(x%64);
        if(direct)direct_[j]|=bit;
        else if(transparent)dark_[j]|=bit;
    }
    bool done()const noexcept{return cursor_==end_;}
    size_t advance(size_t budget)noexcept{
        const size_t n=std::min({budget,end_-cursor_,size_t(64)});
        if(!n)return 0;
        if(halo_)Light_DOD::sky_frontier<true>(direct_.data()+cursor_,dark_.data()+cursor_,seeds_.data()+cursor_,std::ptrdiff_t(row_),n);
        else Light_DOD::sky_frontier<false>(direct_.data()+cursor_,dark_.data()+cursor_,seeds_.data()+cursor_,std::ptrdiff_t(row_),n);
        cursor_+=n;return n;
    }
    // x..x+count must stay in one word and one row. Include direct cells on
    // the physical rim, which still need a real outside-world probe.
    uint64_t candidates(size_t x,size_t y,size_t z,unsigned count)const noexcept{
        const size_t j=address(x,y,z);
        const unsigned shift=unsigned(x%64);
        const uint64_t limit=count==64?~uint64_t{0}:(uint64_t{1}<<count)-1;
        uint64_t rim=0;
        if(z==0||z+1==nz_)rim=limit;
        else {if(x==0)rim|=1;if(x+count==nx_)rim|=uint64_t{1}<<(count-1);}
        return ((seeds_[j]>>shift)|((direct_[j]>>shift)&rim))&limit;
    }
    bool interior_seed(size_t x,size_t y,size_t z)const noexcept{return (seeds_[address(x,y,z)]>>(x%64))&1u;}
};
