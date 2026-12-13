// Limited test stand: exercises actual immutable exchange header without GL/GLM.
#include "core/game/Game_Entity_Frame_Exchange.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

struct Marker { std::string name; int pos=0; };
struct Boss { std::string name; float health=0; };
struct Item { int pos=0, type=0; };
struct Items { std::vector<Item> items; int simulation=0; };
using Exchange=Game_Entity_Frame_Exchange<Marker,Boss,Items>;
static int pass=0,total=0;
void check(const char* name,bool ok){++total;if(ok)++pass;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
int main(){
    Exchange exchange;
    check("initial empty",!exchange.acquire());
    std::vector<Marker> markers{{"pig",1},{"cow",2}};
    std::vector<Boss> bars{{"Moon",90.f}};
    Items items{{{5,3}},7};
    exchange.publish(7,markers,bars,items);
    auto first=exchange.acquire();
    check("tick and all three entity channels consistent",first&&first->simulation_tick==7&&
        first->markers.size()==2&&first->boss_bars.size()==1&&first->dropped_items.items.size()==1);
    markers[0].name="modified";bars[0].health=0;items.items[0].type=99;
    check("value copies detached from writer",first&&first->markers[0].name=="pig"&&
        first->boss_bars[0].health==90.f&&first->dropped_items.items[0].type==3);
    exchange.publish(8,{{"new",8}},{{"Sun",70.f}},Items{{{8,8}},8});
    check("old immutable handle survives later publication",first&&first->simulation_tick==7&&
        first->markers[0].name=="pig");
    check("new handle has one coherent revision",exchange.acquire()->simulation_tick==8&&
        exchange.acquire()->markers[0].pos==8);
    const auto epoch=first->world_generation;
    exchange.invalidate();
    check("invalidate removes only current publication",!exchange.acquire());
    check("held old world handle remains intact",first&&first->simulation_tick==7&&first->world_generation==epoch);
    exchange.publish(1,{}, {}, {});
    check("new world receives next generation",exchange.acquire()->world_generation==epoch+1);
    check("empty entity lists are a valid frame",exchange.acquire()->markers.empty()&&
          exchange.acquire()->boss_bars.empty()&&exchange.acquire()->dropped_items.items.empty());

    std::atomic<bool> start=false,stop=false,fail=false;
    std::atomic<int> ready=0,reads=0;
    constexpr int writes=35'000;
    std::vector<std::thread> reader_threads;
    for(int r=0;r<4;++r)reader_threads.emplace_back([&]{
        ready.fetch_add(1,std::memory_order_release);
        while(!start.load(std::memory_order_acquire)) std::this_thread::yield();
        std::uint64_t prev=0;
        while(!stop.load(std::memory_order_acquire)){
            auto v=exchange.acquire();if(!v)continue;
            const auto tick=v->simulation_tick;
            if(v->markers.size()!=1 || v->boss_bars.size()!=1 || v->dropped_items.items.size()!=1 ||
               v->markers[0].pos!=int(tick) || v->markers[0].name!=std::to_string(tick) ||
               v->boss_bars[0].health!=float(tick%2048) ||
               v->dropped_items.items[0].pos!=int(tick) ||
               v->dropped_items.simulation!=int(tick) || tick<prev)fail.store(true);
            prev=tick;reads.fetch_add(1,std::memory_order_relaxed);
        }
    });
    while(ready.load(std::memory_order_acquire)!=4)std::this_thread::yield();
    exchange.publish(0,{{"0",0}},{{"boss",0.f}},Items{{{0,1}},0});
    start.store(true,std::memory_order_release);
    for(int i=1;i<=writes;++i)
        exchange.publish(i,{{std::to_string(i),i}},{{"boss",float(i%2048)}},Items{{{i,1}},i});
    stop.store(true,std::memory_order_release);
    for(auto& t:reader_threads)t.join();
    check("4 readers never see mixed entity revisions",!fail.load()&&reads.load()>0);
    check("final revision is visible",exchange.acquire()->simulation_tick==writes);

    // A large, bounded HUD group approximates the worst-case marker-copy cost.
    std::vector<Marker> sample;for(int i=0;i<384;++i)sample.push_back({"unit",i});
    std::vector<Boss> sample_bosses{{"Moon",299.f},{"Sun",70.f}};
    Items sample_items;for(int i=0;i<96;++i)sample_items.items.push_back({i,i%10});
    constexpr int n=5000;
    auto t=std::chrono::steady_clock::now();
    for(int i=0;i<n;++i)exchange.publish(i,sample,sample_bosses,sample_items);
    const double pub_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count()/n;
    t=std::chrono::steady_clock::now();std::uint64_t checksum=0;
    for(int i=0;i<n;++i){auto h=exchange.acquire();checksum+=h->markers[0].pos+h->simulation_tick;}
    const double read_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count()/n;
    check("large frame copies all markers",exchange.acquire()->markers.size()==384);
    check("large frame copies all item data",exchange.acquire()->dropped_items.items.size()==96);
    check("published frame remains readable",checksum==std::uint64_t(n-1)*n);
    std::cout<<"BENCH copied_markers=384 copied_items=96 publish_us="<<pub_us<<" acquire_us="<<read_us<<'\n';
    std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';
    return pass==total?0:1;
}
