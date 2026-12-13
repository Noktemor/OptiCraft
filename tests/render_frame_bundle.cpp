#include "core/game/Game_Render_Frame_Exchange.h"
#include "core/game/Game_World_Frame_Exchange.h"
#include "core/game/Game_Entity_Frame_Exchange.h"
#include <atomic>
#include <iostream>
#include <thread>
#include <vector>
#include <memory>
#include <stdexcept>

using World=Game_World_Frame_Exchange<int,int>;
using Entities=Game_Entity_Frame_Exchange<int,int,int>;
using Value=std::shared_ptr<const unsigned>;
using Bundle=Game_Render_Frame_Exchange<Value,World::Handle,Entities::Handle,Value>;
struct Producer {
    std::atomic<Value> game{}, prepared{};
    World world;
    Entities entities;
    Bundle bundle;
    void stage(unsigned n) {
        game.store(std::make_shared<const unsigned>(n));
        world.publish(n,n,std::make_shared<const World::Residents>(World::Residents{int(n)}),{int(n)},n,n);
        entities.publish(n,{int(n)},{int(n)},int(n));
        prepared.store(std::make_shared<const unsigned>(n));
    }
    void commit() {bundle.publish(game.load(),world.acquire(),entities.acquire(),prepared.load());}
    void clear() {bundle.invalidate();game.store({});world.invalidate();entities.invalidate();prepared.store({});}
};
static bool coherent(const Bundle::Handle& h) {
    return h && h->game && h->world && h->entities && h->prepared &&
      *h->game==h->world->simulation_tick && *h->game==h->entities->simulation_tick &&
      *h->game==*h->prepared && h->world->residents &&
      int(*h->game)==h->world->residents->front() && int(*h->game)==h->entities->dropped_items;
}
int main(){
    unsigned total=0,passed=0;
    auto check=[&](bool ok,const char* name){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
    Producer p;
    check(!p.bundle.acquire(),"initially empty");
    p.stage(1);p.commit();
    auto retained=p.bundle.acquire();
    check(coherent(retained),"first complete frame");
    check(retained->world==p.world.acquire() && retained->entities==p.entities.acquire() && retained->game==p.game.load() && retained->prepared==p.prepared.load(),"identical handles, no payload copying");
    // Reproduce the exact old render access sequence: acquire player first,
    // let the simulation publish the next step, then acquire world/entities.
    auto old_game=p.game.load();p.stage(2);
    auto old_world=p.world.acquire();auto old_entities=p.entities.acquire();
    check(*old_game!=old_world->simulation_tick && *old_game!=old_entities->simulation_tick,"old separate acquisitions reproduce mixed frame");
    check(coherent(p.bundle.acquire()) && *p.bundle.acquire()->game==1,"staged data not visible before commit");
    p.commit();
    check(coherent(p.bundle.acquire()) && *p.bundle.acquire()->game==2,"all channels become visible together");
    check(coherent(retained) && *retained->game==1,"reader keeps old complete frame");
    auto weak=std::weak_ptr<const unsigned>(retained->game);old_game.reset();retained.reset();
    check(weak.expired(),"old frame released after last reader");
    auto before_clear=p.bundle.acquire();p.clear();
    check(!p.bundle.acquire(),"lifecycle clears render boundary");
    check(coherent(before_clear),"clear cannot invalidate retained reader");
    p.bundle.publish(std::make_shared<const unsigned>(3),{},{},{});
    auto loading=p.bundle.acquire();
    check(loading && *loading->game==3 && !loading->world && !loading->entities && !loading->prepared,"loading frame supports absent channels");
    p.stage(4);p.commit();
    auto stable=p.bundle.acquire();
    p.game.store(std::make_shared<const unsigned>(5));
    p.bundle.publish(p.game.load(),stable->world,stable->entities,{});
    auto slow=p.bundle.acquire();
    check(*slow->game==5 && slow->world==stable->world && slow->entities==stable->entities && !slow->prepared,"tick-old channels and GL-only publication are supported");
    p.bundle.publish({},stable->world,stable->entities,{});
    check(!p.bundle.acquire(),"missing player invalidates frame");
    p.stage(6);p.commit();
    std::atomic<bool> done=false;
    std::atomic<unsigned> errors=0, reads=0;
    std::vector<std::thread> readers;
    for(int i=0;i<4;++i)readers.emplace_back([&]{while(!done.load(std::memory_order_acquire)){auto h=p.bundle.acquire();if(!coherent(h))++errors;++reads;}});
    for(unsigned n=7;n<40007;++n){p.stage(n);if(n%8==0)std::this_thread::yield();p.commit();}
    done.store(true,std::memory_order_release);for(auto& t:readers)t.join();
    check(reads>0 && errors==0,"40000 staged publications with four concurrent readers");
    std::cout<<"READS "<<reads<<" ERRORS "<<errors<<'\n';
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
