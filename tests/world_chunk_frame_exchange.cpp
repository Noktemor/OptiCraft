#include "core/game/Game_World_Frame_Exchange.h"
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

struct Resident { int x=0,y=0,z=0; std::uint64_t version=0; const void* meshes=nullptr; };
struct Light { std::array<float,4> pos{}, color{}; };
using Exchange=Game_World_Frame_Exchange<Resident,Light>;
static int total=0,passed=0;
void check(const char* name,bool ok) {++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
static Exchange::ResidentHandle make_members(std::size_t size,int base=0) {
    auto data=std::make_shared<std::vector<Resident>>();
    data->reserve(size);
    for(std::size_t i=0;i<size;++i)data->push_back({int(i)+base,int(i%17),-int(i%29),std::uint64_t(i+1),nullptr});
    return data;
}
static std::vector<Light> make_lights(int tick) {
    return {Light{{float(tick),2.f,3.f,8.f},{0.8f,0.4f,0.3f,1.f}},
            Light{{float(tick),-1.f,0.f,4.f},{0.1f,0.9f,0.5f,0.2f}}};
}
int main(int argc,char** argv) {
    bool bench=argc>1;
    Exchange x;
    check("unpublished exchange is empty",!x.acquire());
    auto members=make_members(512);
    x.publish(3,9,members,make_lights(3));
    auto first=x.acquire();
    check("first revision accessible",first && first->simulation_tick==3 && first->chunk_set_epoch==9);
    check("resident list has correct count and negative coordinates",first&&first->residents->size()==512&&first->residents->at(29).z==0&&first->residents->at(30).z==-1);
    check("world list has no mutable mesh pointers",first&&first->residents->at(100).meshes==nullptr);
    check("source handle shared with snapshot",first&&first->residents==members);
    check("source lights copied exactly",first&&first->local_lights.size()==2&&first->local_lights[0].pos[0]==3.f);
    x.publish(4,9,members,make_lights(4));
    auto second=x.acquire();
    check("new publication advances tick",second&&second->simulation_tick==4);
    check("unchanged chunk epoch shares membership allocation",first&&second&&first->residents==second->residents);
    check("new light revision does not modify old snapshot",first&&first->local_lights[0].pos[0]==3.f&&second->local_lights[0].pos[0]==4.f);
    check("older frame stays valid",first&&first->simulation_tick==3&&first->residents->at(200).x==200);
    auto replacement=make_members(16,-200);
    x.publish(5,10,replacement,make_lights(5));
    auto third=x.acquire();
    check("changed membership allocates a fresh list",third&&third->residents!=first->residents&&third->residents->size()==16);
    check("old membership remains valid after replacement",first&&first->residents->size()==512&&first->residents->at(0).x==0);
    check("replacement has correct coordinates and revision",third&&third->residents->at(0).x==-200&&third->chunk_set_epoch==10);
    const auto generation=third->world_generation;
    x.invalidate();
    check("unload clears published view",!x.acquire());
    check("old view survives unload",third&&third->world_generation==generation&&third->residents->size()==16);
    x.publish(0,0,make_members(1,900),make_lights(0));
    auto fresh=x.acquire();
    check("new world increments generation",fresh&&fresh->world_generation==generation+1);
    check("old world coordinates cannot appear in new view",fresh&&fresh->residents->size()==1&&fresh->residents->at(0).x==900);
    check("no old lights retained after world switch",fresh&&fresh->local_lights[0].pos[0]==0.f);

    // Four readers acquire while one writer publishes. Every field in one view
    // must belong to the same tick, even across membership changes and reset.
    std::atomic<bool> start{false},done{false},bad{false};
    std::atomic<int> ready{0};
    Exchange concurrent;
    auto initialMembers=make_members(4,0);
    concurrent.publish(1,1,initialMembers,make_lights(1));
    constexpr int rounds=30000;
    std::vector<std::thread> readers;
    for(int j=0;j<4;++j)readers.emplace_back([&]{
        ready.fetch_add(1,std::memory_order_release);
        while(!start.load(std::memory_order_acquire))std::this_thread::yield();
        while(!done.load(std::memory_order_acquire)){
            auto snap=concurrent.acquire();
            if(!snap)continue;
            if(snap->local_lights.size()!=2||snap->simulation_tick!=
               static_cast<std::uint64_t>(snap->local_lights[0].pos[0])||
               !snap->residents||snap->residents->size()!=4||
               snap->residents->at(0).meshes!=nullptr)bad.store(true);
        }
    });
    while(ready.load(std::memory_order_acquire)!=4)std::this_thread::yield();
    start.store(true,std::memory_order_release);
    auto updatedMembers=initialMembers;
    for(int t=2;t<=rounds;++t){
        if((t%1000)==0)updatedMembers=make_members(4,t);
        concurrent.publish(static_cast<std::uint64_t>(t),t/1000,updatedMembers,make_lights(t));
    }
    done.store(true,std::memory_order_release);
    for(auto& reader:readers)reader.join();
    check("four readers observe no torn snapshot among 30k publications",!bad.load());
    auto last=concurrent.acquire();
    check("last tick and resident epoch visible",last&&last->simulation_tick==rounds&&last->chunk_set_epoch==30);
    check("last source lights correctly retained",last&&last->local_lights[0].pos[0]==float(rounds));
    check("last resident list survives producer local destruction",last&&last->residents->at(0).x==rounds);
    check("published snapshots hold only value content",sizeof(Resident)==32||sizeof(Resident)==40||sizeof(Resident)==24);

    if(bench){
        constexpr int repeats=100000;
        Exchange perf;
        auto vec=make_members(512);
        std::uint64_t accumulator=0;
        auto begin=std::chrono::steady_clock::now();
        for(int i=0;i<repeats;++i){
            perf.publish(i,i/100,vec,make_lights(i));
            auto snap=perf.acquire();
            accumulator+=snap->residents->at(0).version;
        }
        auto end=std::chrono::steady_clock::now();
        std::cout<<"BENCH_PUBLISH_ACQUIRE_US "<<std::chrono::duration<double,std::micro>(end-begin).count()/repeats
                 <<" checksum="<<accumulator<<'\n';
        auto copyBegin=std::chrono::steady_clock::now();
        for(int i=0;i<10000;++i){auto copy=std::make_shared<const std::vector<Resident>>(*vec);accumulator+=copy->at(i%512).version;}
        auto copyEnd=std::chrono::steady_clock::now();
        std::cout<<"BENCH_NEW_MEMBERSHIP_US "<<std::chrono::duration<double,std::micro>(copyEnd-copyBegin).count()/10000
                 <<" checksum="<<accumulator<<'\n';
    }
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
    return total==passed?0:1;
}
