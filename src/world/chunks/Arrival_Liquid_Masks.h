#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <cstddef>
#include <span>

// Exact 32^3 arrival candidates. Convert the local block volume to row masks
// once, then only inspect external faces which could add a fluid wake-up.
// Iteration remains y,z,x, preserving scheduler insertion order.
namespace Arrival_Liquid_Masks {
constexpr int side=32, height=32;
constexpr size_t rows=side*height, volume=rows*side;
struct Prepared {
    std::array<uint32_t,rows> fluids{},open{};
};
template<class ID,class Liquid,class Receive>
Prepared prepare(std::span<const ID> flat,Liquid liquid,Receive receive){
    Prepared out;
    if(flat.size()!=volume)return out;
    std::array<uint32_t,rows> passable{};
    for(size_t r=0;r<rows;++r){
        uint32_t f=0,p=0;
        for(unsigned x=0;x<side;++x){
            const auto id=flat[r*side+x];
            f|=uint32_t(liquid(id))<<x;
            p|=uint32_t(receive(id))<<x;
        }
        out.fluids[r]=f;passable[r]=p;
    }
    for(int y=0;y<height;++y)for(int z=0;z<side;++z){
        const size_t r=size_t(y)*side+z;
        const uint32_t here=passable[r];
        uint32_t open=(here<<1)|(here>>1);
        if(z>0)open|=passable[r-1];
        if(z+1<side)open|=passable[r+1];
        if(y+1<height)open|=passable[r+side];
        if(y>0)open|=passable[r-side]; // gravity: source above an empty cell must wake on arrival
        out.open[r]=open;
    }
    return out;
}
template<class External,class Schedule>
void visit_prepared(const Prepared& prepared,External external,Schedule schedule){
    for(int y=0;y<height;++y)for(int z=0;z<side;++z){
        const size_t r=size_t(y)*side+z;
        const uint32_t f=prepared.fluids[r];
        if(!f)continue;
        const uint32_t open=prepared.open[r];
        const uint32_t edges=(z==0||z+1==side||y==0||y+1==height)?~uint32_t{0}:0x80000001u;
        uint32_t possible=f&(open|edges);
        while(possible){
            const unsigned x=std::countr_zero(possible);const uint32_t bit=uint32_t{1}<<x;
            possible&=possible-1;
            if((open&bit)||
               (x+1==side&&external(side,y,z))||
               (x==0&&external(-1,y,z))||
               (z+1==side&&external(x,y,side))||
               (z==0&&external(x,y,-1))||
               (y+1==height&&external(x,height,z))||
               (y==0&&external(x,-1,z)))
                schedule(int(x),y,z);
        }
    }
}
template<class ID,class Liquid,class Receive,class External,class Schedule>
void visit(std::span<const ID> flat,Liquid liquid,Receive receive,External external,Schedule schedule){
    auto prepared=prepare(flat,liquid,receive);
    visit_prepared(prepared,external,[&](int x,int y,int z){schedule(x,y,z,flat[(y*side+z)*side+x]);});
}
}
