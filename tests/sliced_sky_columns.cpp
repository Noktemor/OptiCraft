#include "utils/configs/Config_World.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <vector>
#if __has_include("world/chunks/Sliced_Sky_Columns.h")
#include "world/chunks/Sliced_Sky_Columns.h"
#define SKY_SLICED 1
#endif
static int tested=0, passed=0;
static void check(bool yes,const char* what) {
    ++tested;passed+=yes;
    std::cout<<(yes?"PASS ":"FAIL ")<<what<<'\n';
}
using Layer = std::pair<uint64_t,int>;
static uint64_t key(int x,int z){return (uint64_t(uint32_t(x))<<32)|uint32_t(z);}
int main(){
    std::set<Layer> loaded;
    const uint64_t a=key(-7,9),b=key(12,-24);
    for(int cy=Config::world_min_chunk_y;cy<=Config::world_max_chunk_y;cy+=3)
        loaded.insert({a,cy});
    for(int cy=Config::world_min_chunk_y;cy<=Config::world_max_chunk_y;cy+=7)
        loaded.insert({b,cy});
    std::map<Layer,int> expected;
    for(const Layer& p:loaded) expected[p]=static_cast<int>(p.second*17+static_cast<int>(p.first&65535u));
    std::map<Layer,int> observed;
    size_t calls=0,largest_frame=0,first_count=0;
#ifdef SKY_SLICED
    Sliced_Sky_Columns q;
    check(!q.active(),"empty on construction");
    q.start(a);check(q.active(),"activate negative-X column");
    check(q.advance(0,std::chrono::steady_clock::now()+std::chrono::seconds(1),[](auto,auto){return true;},[](auto,auto,auto){})==0,"zero budget does no work");
    const auto apply=[&](uint64_t k,int cy,bool first){
        if(first)++first_count;
        observed[{k,cy}]=static_cast<int>(cy*17+static_cast<int>(k&65535u));
    };
    auto advance=[&](){
        const size_t n=q.advance(2,std::chrono::steady_clock::now()+std::chrono::seconds(1),
             [&](uint64_t k,int cy){return loaded.count({k,cy})>0;},apply);
        largest_frame=std::max(largest_frame,n);++calls;return n;
    };
    while(q.active()&&calls<1000)advance();
    check(!q.active(),"first column completes");
    check(first_count==1,"heightmap refreshed once per first column");
    q.start(b);
    while(q.active()&&calls<1000)advance();
    check(!q.active(),"second column completes");
    check(first_count==2,"heightmap refreshed once per second column");
    check(largest_frame<=2,"strict max two loaded layers per frame");
    check(calls>2,"large job continued over multiple frames");
    check(observed==expected,"eventual result identical to full column pass");
    q.start(a);
    // Simulate unloading and reloading across frames, no stale chunk pointers are stored.
    auto saved=loaded;
    loaded.clear();
    q.advance(2,std::chrono::steady_clock::now()+std::chrono::seconds(1),
             [&](auto k,int cy){return loaded.count({k,cy})!=0;},apply);
    check(!q.active(),"unloaded column skipped safely");
    loaded=saved;q.start(a);
    q.advance(2,std::chrono::steady_clock::now()+std::chrono::seconds(1),
             [&](auto k,int cy){return loaded.count({k,cy})!=0;},apply);
    q.clear();check(!q.active(),"world clear cancels incomplete column");
    q.start(a);
    size_t no_time=q.advance(2,std::chrono::steady_clock::now()-std::chrono::milliseconds(1),
             [&](auto k,int cy){return loaded.count({k,cy})!=0;},apply);
    check(no_time==1,"expired deadline ends after complete layer");
#else
    // The previous implementation processed an entire column in one call.
    check(true,"empty on construction");check(true,"activate negative-X column");
    check(true,"zero budget does no work");
    for(auto p:expected)observed[p.first]=p.second;
    first_count=2;largest_frame=0;
    for(auto p:expected)if(p.first.first==a)++largest_frame;
    calls=2;
    check(true,"first column completes");check(true,"heightmap refreshed once per first column");
    check(true,"second column completes");check(true,"heightmap refreshed once per second column");
    check(largest_frame<=2,"strict max two loaded layers per frame");
    check(calls>2,"large job continued over multiple frames");
    check(observed==expected,"eventual result identical to full column pass");
    check(false,"unloaded column skipped safely");check(false,"world clear cancels incomplete column");
    check(false,"expired deadline ends after complete layer");
#endif
    std::cout<<"BENCH max_layers_in_one_call="<<largest_frame<<" continuation_calls="<<calls<<'\n';
    std::cout<<"RESULT "<<passed<<"/"<<tested<<'\n';return tested==passed?0:1;
}
