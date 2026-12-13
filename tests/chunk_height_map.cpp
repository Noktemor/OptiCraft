#include "world/chunks/Chunk_Height_Map.h"
#include <array>
#include <cassert>
#include <iostream>
#include <cstdlib>
#include <new>
#include <utility>
#include <random>

namespace {
bool reject_allocation=false;
}
void* operator new(std::size_t n) {
    if(reject_allocation)throw std::bad_alloc();
    if(auto* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p,std::size_t) noexcept { std::free(p); }

using Reference=std::array<int8_t,Chunk_Height_Map::count>;

int main(){
    Chunk_Height_Map map;
    Reference a;
    for(int h=-1;h<=31;++h){
        map.fill(h);
        if(map.heap_bytes()!=0)return 5;
        for(size_t i=0;i<a.size();++i)if(map[i]!=h)return 1;
    }
    map.fill(12);
    reject_allocation=true;
    map.set(0,12);
    bool threw=false;
    try { map.prepare_write(); }
    catch(const std::bad_alloc&){threw=true;}
    reject_allocation=false;
    if(!threw||map[0]!=12||map.heap_bytes()!=0)return 6;
    map.prepare_write();
    reject_allocation=true;
    map.set(0,18);
    map.set(1023,-1);
    reject_allocation=false;
    if(map[0]!=18||map[1]!=12||map[1023]!=-1||map.heap_bytes()!=768)return 7;
    Chunk_Height_Map moved=std::move(map);
    if(moved[0]!=18||moved.heap_bytes()!=768||map.heap_bytes()!=0)return 8;
    a.fill(31); moved.assign(a);
    if(moved[1023]!=31||moved.heap_bytes()!=0)return 9;
    std::mt19937 random(1052820792u);
    for(int run=0;run<64;++run){
        for(auto& v:a)v=int8_t(int(random()%33)-1);
        map.assign(a);
        for(size_t i=0;i<a.size();++i)if(map[i]!=a[i])return 2;
        for(int j=0;j<513;++j){
            const size_t i=random()%a.size();
            const int h=int(random()%33)-1;
            map.set(i,h);a[i]=int8_t(h);
            for(size_t d=0;d<3;++d){const size_t q=(i+a.size()+d-1)%a.size();if(map[q]!=a[q])return 3;}
        }
        Chunk_Height_Map snapshot=map;
        map.fill(-1);
        for(size_t i=0;i<a.size();++i)if(snapshot[i]!=a[i]||map[i]!=-1)return 4;
    }
    std::cout<<"Height map: all 33 symbols, 32,832 edits and 64 snapshot round trips passed; uniform, move and OOM verified.\n";
}
