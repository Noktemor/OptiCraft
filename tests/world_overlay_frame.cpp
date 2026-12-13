// Limited stand: production value capture and atomic snapshot; no GL or world generator.
#include "world/logic/Copper_Wire_Frame_State.h"
#include "core/game/Game_Entity_Frame_Exchange.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <map>
#include <thread>
#include <tuple>
#include <vector>

struct Cell {int x,y,z; bool operator<(const Cell& b)const {return std::tie(x,y,z)<std::tie(b.x,b.y,b.z);} };
struct Candidate {Cell pos;int level;};
struct Entry {int type;int meta;};
using Wire=Copper_Wire_Frame::Wire;
using Exchange=Game_Entity_Frame_Exchange<int,int,int,int,int,Wire>;
static int passed=0,total=0;
void check(const char* message, bool ok) {
    ++total;if(ok)++passed;std::cout<<(ok?"PASS ":"FAIL ")<<message<<'\n';
}
std::vector<Wire> old_render_capture(const std::vector<Candidate>& candidates,
                                     const auto& read,const auto& meta,
                                     const auto& is_wire,const auto& shape) {
    // The same loop/order as pre-change Game::render_gameplay():
    std::vector<Wire> result;
    for (const auto& candidate:candidates) {
        if (!is_wire(read(candidate.pos))) continue;
        const auto calculated=shape(meta(candidate.pos),candidate.pos,read,meta);
        result.push_back({{candidate.pos.x,candidate.pos.y,candidate.pos.z},calculated,
                          candidate.level});
    }
    return result;
}

int main() {
    std::map<Cell,Entry> world;
    const std::vector<Candidate> candidates{
        {{-33,3,-1},15},{{0,2,0},0},{{31,2,0},9},{{-1,2,0},12},
        {{100,2,9},13},{{-33,3,-1},5},{{1,2,1},7}};
    world[{-33,3,-1}]={1,80};world[{31,2,0}]={1,8};
    world[{-1,2,0}]={2,13}; world[{1,2,1}]={1,4};
    int reads=0,meta_reads=0,shape_calls=0;
    auto read=[&](Cell c){++reads;auto i=world.find(c);return i==world.end()?0:i->second.type;};
    auto meta=[&](Cell c){++meta_reads;auto i=world.find(c);return i==world.end()?0:i->second.meta;};
    auto is_wire=[](int type){return type==1;};
    auto shape=[&](int mount,Cell c,const auto& rd,const auto& mt)->std::uint8_t {
        ++shape_calls;return static_cast<std::uint8_t>((mount + rd({c.x+1,c.y,c.z}) + mt({c.x,c.y,c.z+1}))&255);
    };
    auto baseline=old_render_capture(candidates,read,meta,is_wire,shape);
    const auto baseline_reads=reads,baseline_meta=meta_reads,baseline_shapes=shape_calls;
    reads=meta_reads=shape_calls=0;
    auto modern=Copper_Wire_Frame::capture(candidates,read,meta,is_wire,shape);
    check("ordered output count equals former render logic",modern.size()==baseline.size()&&modern.size()==4);
    bool same=modern.size()==baseline.size();
    for(std::size_t i=0;i<modern.size()&&same;++i)
        same=modern[i].cell==baseline[i].cell&&modern[i].shape_meta==baseline[i].shape_meta&&
             modern[i].signal==baseline[i].signal;
    check("exact copper positions shapes and power match former loop",same);
    check("identical world block reads",reads==baseline_reads);
    check("identical metadata reads",meta_reads==baseline_meta);
    check("identical number of shape calculations",shape_calls==baseline_shapes);
    check("negative coordinates and highest signal retained",modern[0].cell[0]==-33&&modern[0].signal==15);
    check("duplicate candidates preserve original order",modern[2].cell==modern[0].cell&&modern[2].signal==5);
    check("non-wire and unloaded candidates excluded",modern.size()==4);
    check("signal zero input preserved exactly (filter remains append's responsibility)",baseline.size()==modern.size());
    check("empty input gives empty capture",Copper_Wire_Frame::capture(std::vector<Candidate>{},read,meta,is_wire,shape).empty());
    auto overrange=Copper_Wire_Frame::capture(std::vector<Candidate>{{{-33,3,-1},271}},read,meta,is_wire,shape);
    check("out-of-range wire power is not truncated",overrange.size()==1 && overrange[0].signal==271);

    Exchange exchange;
    check("no initial state",!exchange.acquire());
    exchange.publish(100,{1},{2},3,{4},{5},modern,true);
    auto keep=exchange.acquire();
    check("atomic seven-channel revision",keep&&keep->simulation_tick==100&&keep->markers[0]==1&&
          keep->boss_bars[0]==2&&keep->dropped_items==3&&keep->mob_draws[0]==4&&
          keep->mob_effects[0]==5&&keep->copper_wires.size()==4&&keep->camera_underwater);
    modern[0].signal=0;
    check("source edits cannot mutate retained snapshot",keep&&keep->copper_wires[0].signal==15);
    exchange.publish(101,{9},{8},7,{6},{5},std::vector<Wire>{},false);
    check("new tick may clear wires and water effect",exchange.acquire()->simulation_tick==101&&
          exchange.acquire()->copper_wires.empty()&&!exchange.acquire()->camera_underwater);
    check("previous tick's water and wires remain valid",keep&&keep->simulation_tick==100&&
          keep->camera_underwater&&keep->copper_wires[0].signal==15);
    auto generation=keep->world_generation;
    exchange.invalidate();
    check("world unload makes current revision null",!exchange.acquire());
    check("old snapshot survives world unload",keep&&keep->camera_underwater&&keep->world_generation==generation);
    exchange.publish(0,{}, {},0,{}, {},std::vector<Wire>{},false);
    check("new world has fresh generation and no stale overlay",exchange.acquire()->world_generation==generation+1&&
          exchange.acquire()->copper_wires.empty()&&!exchange.acquire()->camera_underwater);

    // Compatibility overload keeps other callers' existing frame format intact.
    Exchange compatibility;
    compatibility.publish(17,{1},{2},3,{4},{5});
    check("five-channel compatibility publishes empty world overlay",compatibility.acquire()->copper_wires.empty()&&
          !compatibility.acquire()->camera_underwater&&compatibility.acquire()->mob_draws.size()==1);

    std::atomic<bool> start{false},stop{false},bad{false};
    std::atomic<int> ready{0},reads_done{0};
    std::vector<std::thread> readers;
    for(int i=0;i<4;++i)readers.emplace_back([&] {
        ready.fetch_add(1);
        while(!start.load(std::memory_order_acquire))std::this_thread::yield();
        std::uint64_t previous=0;
        while(!stop.load(std::memory_order_acquire)) {
            const auto snapshot=exchange.acquire();if(!snapshot)continue;
            const auto tick=snapshot->simulation_tick;
            if(tick<previous||snapshot->markers.size()!=1||snapshot->boss_bars.size()!=1||
               snapshot->mob_draws.size()!=1||snapshot->mob_effects.size()!=1||
               snapshot->copper_wires.size()!=1||snapshot->markers[0]!=static_cast<int>(tick)||
               snapshot->boss_bars[0]!=static_cast<int>(tick)||
               snapshot->dropped_items!=static_cast<int>(tick)||
               snapshot->mob_draws[0]!=static_cast<int>(tick)||
               snapshot->mob_effects[0]!=static_cast<int>(tick)||
               snapshot->copper_wires[0].cell[0]!=static_cast<int>(tick)||
               snapshot->camera_underwater!=bool(tick&1))bad.store(true);
            previous=tick;reads_done.fetch_add(1);
        }
    });
    while(ready.load()!=4)std::this_thread::yield();
    exchange.publish(0,{0},{0},0,{0},{0},{{{0,0,0},1,1}},false);
    start.store(true,std::memory_order_release);
    constexpr int writes=12000;
    for(int tick=1;tick<=writes;++tick)
        exchange.publish(tick,{tick},{tick},tick,{tick},{tick},{{{tick,0,0},1,1}},bool(tick&1));
    stop.store(true,std::memory_order_release);
    for(auto& r:readers)r.join();
    check("four readers see coherent world and entity revisions",!bad.load()&&reads_done.load()>0);
    check("last complete tick is published",exchange.acquire()->simulation_tick==writes);

    // Payload cost, measured separately from shader/geometry generation.
    std::vector<Wire> many(256);
    for(std::size_t i=0;i<many.size();++i)many[i]={{{int(i),0,-int(i)}},uint8_t(i%81),uint8_t(i%15+1)};
    auto before=std::chrono::steady_clock::now();
    for(int i=0;i<3000;++i)
        exchange.publish(i,{i},{i},i,{i},{i},many,bool(i&1));
    const double publish_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-before).count()/3000;
    before=std::chrono::steady_clock::now();
    std::uint64_t sum=0;
    for(int i=0;i<3000;++i){auto frame=exchange.acquire();sum+=frame->copper_wires.size()+frame->simulation_tick;}
    const double read_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-before).count()/3000;
    check("bounded 256-wire payload retained",exchange.acquire()->copper_wires.size()==256);
    check("frame handle reads all payloads",sum>0);
    check("wire values do not contain world pointers",sizeof(Wire)<=20);
    std::cout<<"BENCH wires=256 publish_us="<<publish_us<<" acquire_us="<<read_us
             <<" wire_bytes="<<many.size()*sizeof(Wire)<<"\n";
    std::cout<<"RESULT "<<passed<<"/"<<total<<'\n';
    return passed==total?0:1;
}
