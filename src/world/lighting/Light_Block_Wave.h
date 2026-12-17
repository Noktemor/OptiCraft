#pragma once
#include "world/lighting/Light_DOD_Kernels.h"
#include <array>
#include <bit>
#include <limits>
#include <stdexcept>
#include <vector>

// Four seed bitplanes encode the maximum source level, with zero halos. Each wave level is finalized
// before spreading to the next: all incoming edges attenuate by exactly one.
// Sky mode first closes the zero-loss downward edges of level 15.
// Opaque emitters are legitimate seeds, but only transparent cells accept rays.
// The compute phases use contiguous words; coordinates are decoded only for
// set bits, after the vectorizable claim loop. No world lookups in propagation.
class Light_Block_Wave {
    size_t nx_,nz_,row_,plane_,words_,begin_,end_,xhalo_;
    std::vector<uint64_t> transparent_,claimed_;
    std::array<std::vector<uint64_t>,4> seeds_;
    std::vector<uint64_t> current_,next_;
    int level_=0;
    unsigned seed_levels_=0;
    uint64_t spread_any_=0;
    size_t cursor_=0, closure_cursor_=0;
    bool sky_down_=false;
    enum class Phase { Claim, Spread, Done };
    Phase phase_=Phase::Claim;
    static size_t add(size_t a,size_t b){if(a>std::numeric_limits<size_t>::max()-b)throw std::length_error("light extent");return a+b;}
    static size_t mul(size_t a,size_t b){if(b&&a>std::numeric_limits<size_t>::max()/b)throw std::length_error("light extent");return a*b;}
    size_t address(size_t x,size_t y,size_t z)const noexcept{return (y+1)*plane_+(z+1)*row_+xhalo_+x/64;}
public:
    Light_Block_Wave(size_t nx,size_t ny,size_t nz,bool sky_down=false):nx_(nx),nz_(nz),
        row_(nx<=64?1:add(add(nx,63)/64,2)),plane_(mul(row_,add(nz,2))),words_(mul(plane_,add(ny,2))),
        begin_(plane_+row_+(nx>64)),end_(words_-begin_),xhalo_(nx>64),
        transparent_(words_),claimed_(words_),current_(words_),next_(words_),sky_down_(sky_down) {
        for(auto& v:seeds_)v.resize(words_);
        cursor_=begin_;closure_cursor_=end_;
    }
    // Reuse an already allocated workspace between worker-owned chunks.
    void reset() noexcept {
        std::fill(transparent_.begin(),transparent_.end(),0);
        std::fill(claimed_.begin(),claimed_.end(),0);
        for(auto& s:seeds_)std::fill(s.begin(),s.end(),0);
        std::fill(current_.begin(),current_.end(),0);
        std::fill(next_.begin(),next_.end(),0);
        level_=0;seed_levels_=0;spread_any_=0;cursor_=begin_;closure_cursor_=end_;phase_=Phase::Claim;
    }
    void transparent(size_t x,size_t y,size_t z)noexcept{
        transparent_[address(x,y,z)]|=uint64_t{1}<<(x%64);
    }
    void set_transparent_word(size_t x,size_t y,size_t z,uint64_t bits)noexcept{
        transparent_[address(x,y,z)]=bits;
    }
    // All bits are maximum-strength seeds; no per-voxel decode.
    void seed_full_word(size_t x,size_t y,size_t z,uint64_t bits)noexcept{
        if(!bits)return;
        const size_t j=address(x,y,z);
        for(auto& plane:seeds_)plane[j]|=bits;
        level_=15;seed_levels_|=1u<<15;
    }
    void seed(size_t x,size_t y,size_t z,uint8_t level)noexcept{
        if(!level)return;
        level=std::min<uint8_t>(level,15);
        const size_t j=address(x,y,z);const uint64_t bit=uint64_t{1}<<(x%64);
        unsigned old=0;for(unsigned b=0;b<4;++b)old|=unsigned((seeds_[b][j]&bit)!=0)<<b;
        if(level<=old)return;
        for(unsigned b=0;b<4;++b)seeds_[b][j]=(seeds_[b][j]&~bit)|((0ull-uint64_t((level>>b)&1u))&bit);
        level_=std::max(level_,int(level));seed_levels_|=1u<<level;
    }
    void seed_index(size_t i,uint8_t level)noexcept{
        if(level)seed(i%nx_,i/(nx_*nz_),(i/nx_)%nz_,level);
    }
    bool done()const noexcept{return phase_==Phase::Done||level_==0;}
    // One work unit per word in a claim/spread phase. A word decodes at
    // most 64 cells. Batches are bounded even for a budget of one operation.
    size_t advance(size_t budget,uint8_t* values)noexcept{
        if(!budget||done())return 0;
        size_t used=0;
        while(used<budget&&!done()){
            if(sky_down_&&level_==15&&closure_cursor_>begin_){
                // Never let a SIMD batch cross a plane: the plane above
                // must have completed before the next one reads it.
                const size_t n=std::min({budget-used,closure_cursor_-begin_,
                    (closure_cursor_-1)%plane_+1,size_t(64)});
                const size_t j=closure_cursor_-n, above=j+plane_;
                // For each seed plane, source and destination ranges are
                // disjoint (n <= plane_), satisfying restrict.
                Light_DOD::close_sky_down(seeds_[0].data()+j,seeds_[1].data()+j,
                    seeds_[2].data()+j,seeds_[3].data()+j,transparent_.data()+j,
                    seeds_[0].data()+above,seeds_[1].data()+above,
                    seeds_[2].data()+above,seeds_[3].data()+above,n);
                closure_cursor_-=n;used+=n;continue;
            }
            const size_t n=std::min({budget-used,end_-cursor_,size_t(64)});
            auto* current=current_.data();
            if(phase_==Phase::Claim){
                Light_DOD::claim(current+cursor_,claimed_.data()+cursor_,seeds_[0].data()+cursor_,
                    seeds_[1].data()+cursor_,seeds_[2].data()+cursor_,seeds_[3].data()+cursor_,unsigned(level_),n);
                for(size_t j=cursor_;j<cursor_+n;++j){
                    uint64_t bits=current[j];
                    if(!bits)continue;
                    const size_t y=j/plane_-1,z=(j%plane_)/row_-1,x=(j%row_-xhalo_)*64;
                    const size_t base=(y*nz_+z)*nx_+x;
                    while(bits){const unsigned b=std::countr_zero(bits);values[base+b]=uint8_t(level_);bits&=bits-1;}
                }
            }else{
                if(xhalo_)spread_any_|=Light_DOD::spread<true>(current+cursor_,transparent_.data()+cursor_,claimed_.data()+cursor_,
                    next_.data()+cursor_,std::ptrdiff_t(row_),std::ptrdiff_t(plane_),n);
                else spread_any_|=Light_DOD::spread<false>(current+cursor_,transparent_.data()+cursor_,claimed_.data()+cursor_,
                    next_.data()+cursor_,std::ptrdiff_t(row_),std::ptrdiff_t(plane_),n);
            }
            cursor_+=n;used+=n;
            if(cursor_==end_){
                cursor_=begin_;
                if(phase_==Phase::Claim){
                    if(level_==1)phase_=Phase::Done;
                    else {phase_=Phase::Spread;spread_any_=0;}
                }else{
                    current_.swap(next_);
                    if(spread_any_)--level_;
                    else {
                        // All outgoing bits are zero. Only not-yet-visited
                        // seed levels can restart a wave. Overwritten seeds
                        // may leave a conservative bit, never a false miss.
                        const unsigned lower=seed_levels_&((1u<<level_)-1u);
                        if(!lower){phase_=Phase::Done;continue;}
                        level_=int(std::bit_width(lower))-1;
                    }
                    phase_=Phase::Claim;
                }
            }
        }
        return used;
    }
};
