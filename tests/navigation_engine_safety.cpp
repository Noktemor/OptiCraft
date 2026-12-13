// Compile against the real Navigation_System.cpp and an instrumented world stub.
#include "mobs/navigation/Navigation_System.h"
#include "world/chunks/Chunk_Manager.h"
#include <chrono>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>
using namespace Mob_Nav;
using namespace std::chrono_literals;
static int passed=0,total=0;
static void check(bool ok,const char* msg){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';}
static bool ready(const std::shared_ptr<Reply>& r){std::lock_guard lock(r->mutex);return r->ready;}
static bool await(const std::shared_ptr<Reply>& r){for(int i=0;i<500&&!ready(r);++i)std::this_thread::sleep_for(1ms);return ready(r);}
// Register manually only when exercising the old implementation: the corrected
// implementation must register on submit itself (separate assertion below).
static void legacy_register(const std::shared_ptr<Reply>& r,uint64_t id){std::lock_guard lock(r->mutex);r->ticket=id;}
int main(){
    const Search_Settings flying{.35f,1.75f,Travel::Flying,12000};
    const Search_Settings ground{.35f,1.75f,Travel::Ground,8500};
    {
        System nav; Chunk_Manager world; auto r=std::make_shared<Reply>();
        auto id=nav.submit(r,{0,0,0},{0,1024,0},flying,0);
        check(id&&r->ticket==id,"ticket registered before producer unlock");legacy_register(r,id);
        nav.tick(world,{0,0,0});
        auto count=world.reads.load();std::cout<<"vertical_snapshot_reads="<<count<<'\n';
        check(count>0&&count<=17u*17u*32u,"vertical snapshot bounded to local corridor");
        check(await(r),"flying route completes");
        {std::lock_guard lock(r->mutex);check(!r->result.points.empty()&&r->result.points.back().y<=22,"flying route ends locally");}
    }
    {
        System nav; Chunk_Manager world;auto r=std::make_shared<Reply>();
        auto id=nav.submit(r,{0,0,0},{12,0,0},ground,0);legacy_register(r,id);nav.tick(world,{0,0,0});
        check(await(r),"ordinary ground route completes");
        {std::lock_guard lock(r->mutex);check(r->result.reached,"ordinary ground route reaches goal");}
        check(!nav.submit(r,{std::numeric_limits<float>::quiet_NaN(),0,0},{1,0,0},ground,0),"NaN rejected");
        check(!nav.submit(r,{0,0,0},{1e30f,0,0},ground,0),"out-of-range coordinate rejected");
        auto invalid=ground;invalid.height=std::numeric_limits<float>::infinity();
        check(!nav.submit(r,{0,0,0},{1,0,0},invalid,0),"invalid body height rejected");
    }
    {
        System nav;Chunk_Manager world;auto r=std::make_shared<Reply>();
        auto id=nav.submit(r,{0,0,0},{8,0,0},ground,0);legacy_register(r,id);
        world.fail=true;bool escaped=false;try{nav.tick(world,{0,0,0});}catch(const std::bad_alloc&){escaped=true;}
        check(!escaped,"snapshot allocation failure isolated");
        check(!escaped&&await(r),"failed snapshot resolves request");
        id=nav.submit(r,{0,0,0},{8,0,0},ground,0);legacy_register(r,id);nav.tick(world,{0,0,0});
        check(await(r),"navigation reusable after failure");
    }
    {
        System nav;Chunk_Manager world;auto r=std::make_shared<Reply>();
        auto id=nav.submit(r,{0,0,0},{8,0,0},ground,0);legacy_register(r,id);
        world.on_first_read=[&]{nav.clear();};nav.tick(world,{0,0,0});
        std::this_thread::sleep_for(20ms);check(!ready(r),"clear during snapshot prevents old publication");
        world.on_first_read={};id=nav.submit(r,{0,0,0},{8,0,0},ground,0);legacy_register(r,id);nav.tick(world,{0,0,0});
        check(await(r),"navigation reusable across world epoch");
    }
    // Repeated start/stop and actual concurrent producers (tick is single owner).
    for(int i=0;i<100;++i){System nav;}
    check(true,"100 immediate constructor/destructor cycles");
    {System nav;Chunk_Manager world;std::vector<std::shared_ptr<Reply>> rs(64);for(auto& r:rs)r=std::make_shared<Reply>();
     std::vector<std::thread> workers;for(int t=0;t<4;++t)workers.emplace_back([&,t]{for(int i=t;i<64;i+=4){auto id=nav.submit(rs[i],{0,0,0},{4,0,0},ground,0);legacy_register(rs[i],id);}});
     for(auto& t:workers)t.join();
     for(int i=0;i<250;++i){nav.tick(world,{0,0,0});if(std::all_of(rs.begin(),rs.end(),ready))break;std::this_thread::sleep_for(1ms);}
     check(std::all_of(rs.begin(),rs.end(),ready),"64 requests from four producers complete");}
    {
        System nav;Chunk_Manager world;world.missing_positive_x=true;world.uniform=true;
        auto r=std::make_shared<Reply>();
        check(nav.submit(r,{28,1,0},{48,1,0},flying,0)!=0,"flight at an unloaded boundary submitted");
        nav.tick(world,{28,1,0});
        check(await(r),"partial region navigation resolves without procedural queries");
        bool stays_resident=true;
        {
            std::lock_guard lock(r->mutex);
            for(const auto& p:r->result.points)stays_resident &= p.x<32;
        }
        check(stays_resident,"flight route cannot step into an unloaded section");
        check(!nav.passable(world,{31.9f,1,0},1.6f,3.5f,Travel::Flying),
              "live boss body cannot cross the unloaded boundary");
        check(!nav.passable(world,{32.5f,1,0},1.f,2.f,Travel::Ground),
              "unloaded data is neither free space nor ground support");
        check(world.fallback_reads==0,"snapshot and collision never synchronously sample the generator");
        check(world.lookups<30,"uniform/absent sections captured per chunk rather than per cell");
    }
    std::cout<<passed<<'/'<<total<<'\n';return passed!=total;
}
