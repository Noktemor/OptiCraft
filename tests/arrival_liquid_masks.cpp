#include "world/chunks/Arrival_Liquid_Masks.h"
#include <array>
#include <cassert>
#include <random>
#include <vector>
#include <iostream>
#include <chrono>
int main(){
    using namespace Arrival_Liquid_Masks;
    std::array<unsigned short,volume> blocks{};
    using Result=std::vector<std::array<int,4>>;
    auto liquid=[](unsigned id){return id==2||id==3;};
    auto receive=[](unsigned id){return id==0||id==4||id>=8;};
    auto edge=[](int x,int y,int z){return ((x*7+y*11+z*13)&3)==0;};
    auto reference=[&]{
        constexpr int d[6][3]={{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0},{0,-1,0}};
        Result out;
        for(int y=0;y<height;++y)for(int z=0;z<side;++z)for(int x=0;x<side;++x){
            const auto id=blocks[(y*side+z)*side+x];if(!liquid(id))continue;
            for(auto& a:d){
                const int nx=x+a[0],ny=y+a[1],nz=z+a[2];
                const bool avail=nx<0||nx>=side||nz<0||nz>=side||ny<0||ny>=height?
                    edge(nx,ny,nz):receive(blocks[(ny*side+nz)*side+nx]);
                if(avail){out.push_back({x,y,z,id});break;}
            }
        }
        return out;
    };
    auto masked=[&]{Result out;visit(std::span<const unsigned short>(blocks),liquid,receive,edge,
        [&](int x,int y,int z,int id){out.push_back({x,y,z,id});});return out;};
    // Isolated downward-only opening, internal and external bottom face.
    blocks.fill(1);blocks[(5*side+5)*side+4]=2;blocks[(4*side+5)*side+4]=0;
    assert(masked()==reference()&&masked().size()==1);
    blocks.fill(1);blocks[0]=2;
    auto bottom=[](int x,int y,int z){return x==0&&y==-1&&z==0;};
    size_t count=0;visit(std::span<const unsigned short>(blocks),liquid,receive,bottom,[&](int x,int y,int z,int){assert(x==0&&y==0&&z==0);++count;});assert(count==1);
    std::mt19937 random(31337);
    for(int i=0;i<500;++i){
        for(auto& v:blocks)v=i<10?i:(random()%10);
        assert(masked()==reference());
    }
    for(auto& v:blocks)v=2;
    for(auto& v:blocks){if(random()%800==0)v=0;}
    assert(masked()==reference());
    auto bench=[&](auto fn){const auto start=std::chrono::steady_clock::now();size_t total=0;
        for(int i=0;i<300;++i)total+=fn().size();
        assert(total>0);return std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/300;};
    const auto a=bench(reference),b=bench(masked);
    std::cout<<"500 exact ordered cases; enclosed liquid synthetic: scalar "<<a<<" us masks "<<b<<" us\n";
}
