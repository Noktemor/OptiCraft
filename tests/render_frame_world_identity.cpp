#include "core/game/Game_Render_Frame_Exchange.h"
#include <atomic>
#include <cstdint>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

struct Game { uint64_t world_identity, simulation_tick; };
struct World { uint64_t world_identity, simulation_tick; };
struct Entity { uint64_t world_identity, simulation_tick; };
struct Prepared { uint64_t world_identity, simulationTick; };
using Exchange = Game_Render_Frame_Exchange<std::shared_ptr<const Game>,
    std::shared_ptr<const World>,std::shared_ptr<const Entity>,std::shared_ptr<const Prepared>>;

int main() {
    int total=0,passed=0;
    const auto check=[&](bool ok,const char* what) {
        ++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<what<<'\n';
    };
    Exchange exchange;
    const auto game=[](uint64_t w,uint64_t t){return std::make_shared<const Game>(Game{w,t});};
    const auto world=[](uint64_t w,uint64_t t){return std::make_shared<const World>(World{w,t});};
    const auto entity=[](uint64_t w,uint64_t t){return std::make_shared<const Entity>(Entity{w,t});};
    const auto prepared=[](uint64_t w,uint64_t t){return std::make_shared<const Prepared>(Prepared{w,t});};

    exchange.publish(game(9,100),world(9,100),entity(9,99),prepared(9,97));
    auto old=exchange.acquire();
    check(bool(old),"same-world frame, intentionally lagged entity/prepared accepted");
    exchange.publish(game(10,1),world(9,100),entity(9,99),prepared(9,97));
    check(!exchange.acquire(),"stale world/overlay after world switch cannot be rendered");
    check(old && old->game->world_identity==9,"old reader retains immutable world");
    exchange.publish(game(10,1),world(10,1),entity(9,1),prepared(10,1));
    check(!exchange.acquire(),"stale entity visuals are rejected");
    exchange.publish(game(10,1),world(10,1),entity(10,1),prepared(9,1));
    check(!exchange.acquire(),"stale prepared voxel payload rejected");
    exchange.publish(game(10,1),world(10,2),entity(10,1),prepared(10,1));
    check(!exchange.acquire(),"future world tick cannot be paired with old player");
    exchange.publish(game(10,1),world(10,1),entity(10,2),prepared(10,1));
    check(!exchange.acquire(),"future entity tick cannot be paired with old player");
    exchange.publish(game(10,1),world(10,1),entity(10,1),prepared(10,2));
    check(!exchange.acquire(),"future Vulkan prepared tick cannot be paired with old player");
    exchange.publish(game(10,1),world(10,1),entity(10,1),{});
    check(exchange.acquire() && !exchange.acquire()->prepared,"GL-only frame accepted");
    exchange.publish(game(10,1),{}, {}, {});
    check(exchange.acquire() && !exchange.acquire()->world,"loading frame accepted with missing channels");
    exchange.publish({},world(10,1),entity(10,1),prepared(10,1));
    check(!exchange.acquire(),"missing player invalidates entire bundle");

    std::atomic<bool> done{false};
    std::atomic<int> bad{0};
    std::atomic<uint64_t> reads{0};
    std::vector<std::thread> readers;
    for(int k=0;k<4;++k)readers.emplace_back([&] {
        while(!done.load(std::memory_order_acquire)) {
            auto h=exchange.acquire();
            if(h && (!h->game || !h->world || !h->entities || !h->prepared ||
                h->world->world_identity!=h->game->world_identity ||
                h->entities->world_identity!=h->game->world_identity ||
                h->prepared->world_identity!=h->game->world_identity ||
                h->world->simulation_tick>h->game->simulation_tick ||
                h->entities->simulation_tick>h->game->simulation_tick ||
                h->prepared->simulationTick>h->game->simulation_tick)) ++bad;
            ++reads;
        }
    });
    for(uint64_t w=11;w<61;++w) {
        for(uint64_t t=1;t<=300;++t) {
            exchange.publish(game(w,t),world(w,t),entity(w,t),prepared(w,t));
            if(t%31==0) exchange.publish(game(w,t),world(w-1,t),entity(w,t),prepared(w,t));
        }
    }
    done.store(true,std::memory_order_release);
    for(auto& th:readers)th.join();
    check(reads>0 && bad==0,"15000 frames / 4 readers; no mixed world identity or future tick");
    std::cout<<"READS "<<reads<<" ERRORS "<<bad<<'\n';
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
    return passed!=total;
}
