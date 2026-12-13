#include "world/chunks/Chunk_Manager.h"
#include "world/generation/Gpu_Owned_Worldgen_Input.h"
#include "world/generation/OwnedGpuRegionMode.h"
#include "rendering/vulkan/streaming/GpuRecoveryRestore.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <chrono>
#include <condition_variable>
#include <limits>
#include <memory>
#include <mutex>
#include <system_error>
#include <stdexcept>
#include <utility>
#include <thread>
#include <vector>
// Test-only access to hold the real preparation queue mutex.
#define private public
#include "world/generation/OwnedWorldgenPreparationQueue.h"
#undef private
#ifndef BASELINE
#include "world/generation/World_Generator_Binding.h"
#endif
#include <iostream>
#include <future>
using namespace OptiCraft::Vulkan;
using namespace std::chrono_literals;
using Q=OwnedWorldgenPreparationQueue;
int main(){
    Chunk_Manager manager;
    auto generator=std::make_shared<World_Generator>();
#ifdef BASELINE
    Q q(manager,*generator,true,true);
    std::this_thread::sleep_for(80ms); // both workers idle in cv.wait
    q.shutdown(); // baseline notify_one leaves second worker sleeping
    return 0;
#else
    int n=0;auto check=[&](bool v,const char* label){if(!v){std::cerr<<"FAIL "<<label<<'\n';std::exit(1);}++n;std::cout<<"PASS "<<label<<'\n';};
    {
        OptiCraft::World_Generator_Binding<World_Generator> binding;
        check(!binding.get()&&!binding.lease(),"unbound reads");
        bool rejected=false;try{binding.bind({});}catch(const std::logic_error&){rejected=true;}
        check(rejected,"null binding rejected");
        std::atomic<int> ready{0},bad{0};
        std::vector<std::thread> readers;
        for(int i=0;i<4;++i)readers.emplace_back([&]{++ready;while(!binding.get())std::this_thread::yield();for(int j=0;j<100000;++j){auto ptr=binding.lease();if(ptr.get()!=generator.get()||ptr->get_generation_algorithm()!=4)++bad;}});
        while(ready.load()!=4)std::this_thread::yield();binding.bind(generator);
        for(auto& t:readers)t.join();check(bad==0,"400000 concurrent lease reads");
        rejected=false;try{binding.bind(std::make_shared<World_Generator>());}catch(const std::logic_error&){rejected=true;}
        check(rejected&&binding.get()==generator.get(),"rebind rejected");
    }
    auto enqueueEventually=[](Q& q,const Q::Request& r){auto end=std::chrono::steady_clock::now()+1s;do{if(q.try_enqueue(r))return true;std::this_thread::yield();}while(std::chrono::steady_clock::now()<end);return false;};
    std::weak_ptr<const World_Generator> weak=generator;
    {
        Q q(manager,generator,true);generator.reset();
        check(!weak.expired(),"queue owns generator after external reset");
        manager.view->begin_generation(1);
        Q::Prepared out;
        Chunk_Manager::Gpu_Generation_Request low{{1,5,1},Dimension_Id::Overworld,1,1};
        Chunk_Manager::Gpu_Generation_Request high{{1,6,1},Dimension_Id::Overworld,2,1};
        manager.view->grant(1,5,1,1,1);
        check(enqueueEventually(q,low),"hybrid ground accepted");
        check(!q.try_enqueue(high),"unsupported sky level refused");
        check(!q.try_enqueue({{1,5,1},Dimension_Id::Nether,3,1}),"wrong dimension refused");
        Q::Poll p;auto deadline=std::chrono::steady_clock::now()+2s;
        do{p=q.poll(out);if(p==Q::Poll::Pending)std::this_thread::yield();}while(p==Q::Poll::Pending&&std::chrono::steady_clock::now()<deadline);
        check(p==Q::Poll::Ready&&out.input&&out.input->cpuPreparedRegion(),"only hybrid result published");
        std::this_thread::sleep_for(30ms);q.shutdown();
        check(!q.try_enqueue(low),"stopped queue rejects requests");
    }
    check(weak.expired(),"generator destroyed after queue join");
    for(int i=0;i<30;++i){Q q(manager,std::make_shared<World_Generator>(),true);std::this_thread::sleep_for(2ms);q.shutdown();}
    check(true,"30 dual-worker idle shutdowns");
    auto wrong=std::make_shared<World_Generator>();wrong->emitHybrid=false;
    {Q q(manager,wrong,true);manager.view->grant(1,4,1,4,1);check(enqueueEventually(q,{{1,4,1},Dimension_Id::Overworld,4,1}),"accept supported request");Q::Prepared out;auto end=std::chrono::steady_clock::now()+2s;Q::Poll p;do{p=q.poll(out);std::this_thread::yield();}while(p==Q::Poll::Pending&&std::chrono::steady_clock::now()<end);check(p==Q::Poll::Rejected&&!out.input&&manager.canceled.back()==4,"autonomous result rejected and claim cancelled");}
    {Q q(manager,wrong,true);auto region=std::make_shared<Region_File>();
      Chunk_Manager::Gpu_Generation_Request r{{2,4,2},Dimension_Id::Overworld,9,1,region};
      manager.view->grant(2,4,2,9,1);auto calls=wrong->calls.load();
      check(enqueueEventually(q,r),"disk request enters bounded queue");
      std::vector<Q::Prepared> out;auto end=std::chrono::steady_clock::now()+2s;Q::Poll p;
      do{p=q.poll_column(out);std::this_thread::yield();}while(p==Q::Poll::Pending&&std::chrono::steady_clock::now()<end);
      check(p==Q::Poll::Ready&&out.size()==1&&out[0].restored&&!out[0].input&&wrong->calls==calls,"disk worker bypasses worldgen");
      out.clear();region->valid=false;r.position.x=3;r.claim=10;manager.view->grant(3,4,2,10,1);
      check(enqueueEventually(q,r),"failed disk request enqueued");
      do{p=q.poll_column(out);std::this_thread::yield();}while(p==Q::Poll::Pending&&std::chrono::steady_clock::now()<end);
      check(p==Q::Poll::Rejected&&out.empty()&&manager.canceled.back()==10,"failed disk read cancels claim");}
    std::shared_ptr<const World_Generator> lease;
    {OptiCraft::World_Generator_Binding<World_Generator> b;b.bind(std::make_shared<World_Generator>());lease=b.lease();}
    check(lease&&lease->get_generation_algorithm()==4,"lease survives binding destruction");
    {Q q(manager,wrong,true);
      Q::Request req{{4,4,2},Dimension_Id::Overworld,11,1};
      manager.view->grant(4,4,2,11,1);
      std::unique_lock held(q.mutex_);
      std::promise<void> started;auto entered=started.get_future();
      auto offer=std::async(std::launch::async,[&]{started.set_value();const auto begin=std::chrono::steady_clock::now();const bool accepted=q.try_enqueue(req);return std::pair{accepted,std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count()};});
      entered.wait();const bool immediate=offer.wait_for(150ms)==std::future_status::ready;
      held.unlock();const auto [accepted,us]=offer.get();
      std::cout<<"contended_preparation_offer_us="<<us<<" immediate="<<immediate<<" accepted="<<accepted<<'\n';
      check(immediate&&!accepted,"preparation admission refuses contention without waiting");
      check(enqueueEventually(q,req),"same claim can retry after contention");
      q.shutdown();
    }
    std::cout<<n<<'/'<<n<<'\n';
#endif
}
