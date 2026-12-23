#pragma once
#include <array>
#include <algorithm>
#include <cassert>

// Integer bilinear interpolation on the four-block hydrology lattice.
// Reuse the vertical interpolation of the two edges across four pixels.
// The sum before rounding is identical to the original horizontal-first
// expression. Inputs are proven integral ground heights in the valid range.
template<int Side,class Ground>
void river_lattice_height_rows(std::array<int,Side*Side>& out,int ox,int oz,const Ground& ground)noexcept{
    constexpr int step=4;
    assert(ox>=0&&oz>=0);
    for(int z=0;z<Side;++z){
        const int zz=oz+z,iz=zz/step,dz=zz%step;
        auto* dst=out.data()+z*Side;
        int x=0,ix=ox/step,dx=ox%step;
        int left=ground(ix,iz)*(step-dz)+ground(ix,iz+1)*dz;
        while(x<Side){
            int right=ground(ix+1,iz)*(step-dz)+ground(ix+1,iz+1)*dz;
            int numerator=left*(step-dx)+right*dx+step*step/2;
            const int delta=right-left;
            const int count=std::min(step-dx,Side-x);
            for(int n=0;n<count;++n){dst[x++]=numerator>>4;numerator+=delta;}
            left=right;++ix;dx=0;
        }
    }
}
