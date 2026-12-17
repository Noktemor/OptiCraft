#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <queue>
#include <random>
#include <unordered_map>
#include <vector>
#include <utility>
#include "world/blocks/Block_Types.h"
#include "math/Hash_Utils.h"
#include "world/fluids/Fluid_Simulator.h"
#include "world/chunks/Chunk_Manager.h"
int good=0,total=0;
void check(bool ok,const char* name){++total;good+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
using Clock=std::chrono::steady_clock;
int main(){
    Fluid_Simulator f;Chunk_Manager chunks;
    f.schedule({0,1,0},10);f.schedule({0,1,0},20);f.schedule({0,1,0},5);
    check(f.pending_count()==1,"unique logical cell, earliest deadline");
    check(f.queued_storage_count()==1,"one physical entry per logical cell");
    f.clear();
    f.schedule({32,1,0},8);f.schedule({64,1,0},3);f.schedule({32,1,0},3);f.schedule({96,1,0},2);
    for(int i=0;i<3;i++) f.update(chunks,Config::fluid_tick_seconds);
    check(chunks.reads==std::vector<glm::ivec3>({{3,0,0},{2,0,0},{1,0,0}}),"earliest deadline, FIFO ties after decrease");
    check(f.pending_count()==0,"processed cells removed");
    f.clear();chunks.reads.clear();
    // Every cell occupies its own chunk so the real read cache cannot mask ordering.
    struct Ref{int due,seq,key;};std::unordered_map<int,Ref> ref;std::mt19937 rng(19275);int seq=0;
    for(int i=0;i<30000;i++){int key=int(rng()%2500)+1;int due=int(rng()%100)+1;f.schedule({key*32,1,0},due);auto it=ref.find(key);if(it==ref.end()||it->second.due>due)ref[key]={due,seq++,key};}
    check(f.pending_count()==ref.size(),"random schedule cardinality");
    check(f.queued_storage_count()==ref.size(),"random schedule physical cardinality");
    std::vector<Ref> order;for(auto [k,v]:ref)order.push_back(v);
    std::sort(order.begin(),order.end(),[](auto a,auto b){return a.due!=b.due?a.due<b.due:a.seq<b.seq;});
    for(int i=0;i<120;i++)f.update(chunks,Config::fluid_tick_seconds);
    bool equal=chunks.reads.size()==order.size();for(size_t i=0;equal&&i<order.size();i++)equal=chunks.reads[i].x==order[i].key;
    check(equal,"30000 random operations match reference deadline order");
    check(f.pending_count()==0,"random queue drains");
    f.clear();chunks.reads.clear();
    for(int i=1;i<=3000;i++)f.schedule({i*32,1,0},1);
    f.update(chunks,Config::fluid_tick_seconds);
    check(!chunks.reads.empty() && chunks.reads.size()<=1500 && f.pending_count()+chunks.reads.size()==3000,"per-update cell budget retained");
    bool bounded=true;
    for(int i=0;i<3000 && f.pending_count();++i){
        const auto before=chunks.reads.size();
        f.update(chunks,Config::fluid_tick_seconds);
        const auto processed=chunks.reads.size()-before;
        bounded &= processed>0 && processed<=1500;
    }
    check(bounded && chunks.reads.size()==3000 && f.pending_count()==0,"deferred cells are processed");
    f.clear();chunks.reads.clear();chunks.loaded=true;chunks.sim=&f;
    chunks.set_block_world(16,3,16,Block_Types::Water);f.schedule({16,3,16},1);
    for(int i=0;i<80;i++)f.update(chunks,Config::fluid_tick_seconds);
    check(chunks.chunk.get_block(16,2,16)==Block_Types::Water && chunks.chunk.get_block(16,1,16)==Block_Types::Water,"real falling water rules");
    check(chunks.chunk.get_block(17,1,16)==Block_Types::Water,"real horizontal spread on floor");
    chunks.set_block_world(16,3,16,Block_Types::Air);
    for(int i=0;i<200;i++)f.update(chunks,Config::fluid_tick_seconds);
    check(chunks.chunk.get_block(16,2,16)==Block_Types::Air && chunks.chunk.get_block(17,1,16)==Block_Types::Air,"real water recedes after source removal");
    f.clear();check(f.pending_count()==0 && f.queued_storage_count()==0,"clear resets physical and logical queue");
    // При отказе записи губка не должна осушить воду частично.
    chunks.chunk.cells.clear();
    chunks.chunk.cells[{10,4,10}]={Block_Types::Sponge,0};
    chunks.chunk.cells[{11,4,10}]={Block_Types::Water,0};
    chunks.reject_structure_writes=true;
    f.schedule({10,4,10},1);
    f.update(chunks,Config::fluid_tick_seconds);
    check(chunks.chunk.get_block(10,4,10)==Block_Types::Sponge &&
          chunks.chunk.get_block(11,4,10)==Block_Types::Water && f.pending_count()==1,
          "rejected sponge transaction leaves water and schedules retry");
    chunks.reject_structure_writes=false;
    f.update(chunks,Config::fluid_tick_seconds);
    check(chunks.chunk.get_block(10,4,10)==Block_Types::Wet_Sponge &&
          chunks.chunk.get_block(11,4,10)==Block_Types::Air,
          "sponge retry commits both writes");
    f.clear();
    chunks.loaded=false;chunks.sim=nullptr;
    std::vector<double> sched,drain;size_t physical=0;
    constexpr int cells=5000, rewrites=32;
    for(int rep=0;rep<7;rep++){
        Fluid_Simulator bench;chunks.reads.clear();auto t=Clock::now();
        for(int due=rewrites;due>=1;--due)for(int i=1;i<=cells;++i)bench.schedule({i*32,1,0},due);
        auto middle=Clock::now();physical=bench.queued_storage_count();
        // Keep a future entry so the old implementation also processes its stale records.
        bench.schedule({(cells+1)*32,1,0},rewrites+1);
        for(int i=0;i<rewrites+2;i++)bench.update(chunks,Config::fluid_tick_seconds);
        auto end=Clock::now();sched.push_back(std::chrono::duration<double,std::milli>(middle-t).count());drain.push_back(std::chrono::duration<double,std::milli>(end-middle).count());
    }
    std::sort(sched.begin(),sched.end());std::sort(drain.begin(),drain.end());
    std::cout<<"METRIC physical_entries "<<physical<<" schedule_p50_ms "<<sched[3]<<" drain_p50_ms "<<drain[3]<<'\n';
    check(physical==cells,"repeated decreases do not amplify storage");
    sched.clear(); drain.clear();
    for(int rep=0;rep<7;rep++){
        Fluid_Simulator bench;chunks.reads.clear();auto t=Clock::now();
        for(int i=1;i<=cells;++i)bench.schedule({i*32,1,0},1+i%32);
        auto middle=Clock::now();
        for(int i=0;i<34;i++)bench.update(chunks,Config::fluid_tick_seconds);
        auto end=Clock::now();sched.push_back(std::chrono::duration<double,std::milli>(middle-t).count());drain.push_back(std::chrono::duration<double,std::milli>(end-middle).count());
    }
    std::sort(sched.begin(),sched.end());std::sort(drain.begin(),drain.end());
    std::cout<<"METRIC normal_schedule_p50_ms "<<sched[3]<<" normal_drain_p50_ms "<<drain[3]<<'\n';
    std::cout<<"RESULT "<<good<<'/'<<total<<'\n';return good!=total;
}
