#include "world/generation/River_Network.h"
#include <atomic>
#include <thread>
#include <cassert>
#include <iostream>
#include <chrono>
using namespace std::chrono_literals;
int main(){
 std::atomic<bool> entered=false,go=false;
 River_Network r(31337,[&](int x,int z){
   if(!entered.exchange(true)){while(!go.load(std::memory_order_acquire))std::this_thread::yield();}
   return 100+(x^z)%13;
 },63);
 r.use_fp32_contract(true);r.use_lattice_hydrology(true);
 assert(!r.region_ready_for_forecast(-2,3));
 std::jthread w([&]{r.prewarm_region_at(-2*256,3*256);});
 for(int i=0;i<1000&&!entered;++i)std::this_thread::sleep_for(1ms);
 assert(entered);
 for(int i=0;i<10000;++i)assert(!r.region_ready_for_forecast(-2,3)); // pending never true
 go.store(true,std::memory_order_release);w.join();
 assert(r.region_ready_for_forecast(-2,3)&&!r.region_ready_for_forecast(-1,3));
 r.clear_cache();assert(!r.region_ready_for_forecast(-2,3));
 std::cout<<"nonblocking forecast readiness missing/pending/ready/cleared PASS\n";
}
