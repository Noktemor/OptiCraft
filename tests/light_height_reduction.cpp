#include "world/chunks/Chunk_Height_Map.h"
#include "world/lighting/Light_DOD_Kernels.h"
#include "utils/configs/Config_World.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <random>
#include <vector>
using Tops=std::array<int16_t,Chunk_Height_Map::count>;
using Local=std::array<int8_t,Chunk_Height_Map::count>;
struct Loaded{int16_t base;Chunk_Height_Map map;};
static Tops old_reduce(Tops top,const std::vector<Loaded>& layers){
    for(size_t i=0;i<top.size();++i)for(auto& l:layers){const int h=l.map[i];if(h>=0)top[i]=std::max(top[i],int16_t(l.base+h));}return top;
}
static Tops new_reduce(Tops top,const std::vector<Loaded>& layers){
    alignas(64) Local local;
    for(auto& l:layers){l.map.unpack(local);Light_DOD::merge_opaque_tops(top.data(),local.data(),l.base,top.size());}return top;
}
int main(){
    std::mt19937 rng(412345);int passed=0;
    for(int run=0;run<240;++run){
        Tops init;for(auto& v:init)v=int16_t(int(rng()%1280)-256);
        std::vector<Loaded> layers;
        for(int cy=Config::world_min_chunk_y;cy<=Config::world_max_chunk_y;++cy){
            if(rng()%3)continue;
            Loaded l{int16_t(cy*Config::chunk_height),{}};
            Local ref,got;
            if(run%3==0)ref.fill(int8_t(int(rng()%33)-1));else for(auto& v:ref)v=int8_t(int(rng()%33)-1);
            l.map.assign(ref);l.map.unpack(got);if(got!=ref)return 1;
            layers.push_back(std::move(l));
        }
        if(old_reduce(init,layers)!=new_reduce(init,layers))return 2;
        ++passed;
    }
    // Validate every packed symbol, including uniform/empty maps.
    for(int i=-1;i<32;++i){Chunk_Height_Map m;m.fill(i);Local b;m.unpack(b);if(!std::all_of(b.begin(),b.end(),[&](auto v){return v==i;}))return 3;++passed;}
    std::cout<<"RESULT "<<passed<<'/'<<passed<<" passed\n";
    // Same compressed input and identical result. Synthetic reduction only.
    for(int mode=0;mode<2;++mode){
        std::vector<Loaded> layers;
        for(int cy=-8;cy<16;++cy){Loaded l{int16_t(cy*32),{}};Local a;if(mode==0)a.fill(int8_t(int(rng()%33)-1));else for(auto& v:a)v=int8_t(int(rng()%33)-1);l.map.assign(a);layers.push_back(std::move(l));}
        Tops init;init.fill(-257);std::vector<double> a,b;uint64_t sum=0;
        for(int round=0;round<40;++round){
            auto t=std::chrono::steady_clock::now();auto old=old_reduce(init,layers);auto u=std::chrono::steady_clock::now();auto next=new_reduce(init,layers);auto v=std::chrono::steady_clock::now();
            if(old!=next)return 4;sum+=uint16_t(next[round]);a.push_back(std::chrono::duration<double,std::micro>(u-t).count());b.push_back(std::chrono::duration<double,std::micro>(v-u).count());
        }
        std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());std::cout<<"BENCH "<<(mode?"packed":"uniform")<<" old_us="<<a[20]<<" new_us="<<b[20]<<" checksum="<<sum<<'\n';
    }
}
