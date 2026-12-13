#include "world/chunks/Gpu_Persistence_Region_Inbox.h"
#include <cassert>
#include <atomic>
#include <iostream>
#include <stdexcept>
#include <thread>
struct Region { int id; };
using Inbox=OptiCraft::Gpu_Persistence_Region_Inbox<Region>;
int main(){
    Inbox inbox; unsigned passed=0;
    auto check=[&](bool ok){assert(ok);++passed;};
    auto terra=std::make_shared<Region>(Region{1});
    auto hell=std::make_shared<Region>(Region{2});
    auto resolve=[&](const Inbox::Request& r)->std::shared_ptr<Region>{
        if(r.x!=42 || r.y!=-7 || r.z!=3 || r.claim!=11)return {};
        return r.dimension==0 ? terra : (r.dimension==1 ? hell : nullptr);
    };
    check(!inbox.submit({}));
    auto a=inbox.submit({42,-7,3,0,11});
    check(a && a.status()==Inbox::Status::Pending && !a.region());
    check(!inbox.submit({42,-7,3,1,11}));
    auto b=inbox.submit({42,-7,3,1,12});
    check(bool(b));check(!inbox.submit({42,-7,3,0,13}));
    check(inbox.drain(resolve)==2);
    check(a.status()==Inbox::Status::Ready && a.region()==terra);
    check(b.status()==Inbox::Status::Rejected && !b.region());
    auto c=inbox.submit({42,-7,3,1,11});
    inbox.drain(resolve);check(c.region()==hell && a.region()==terra);
    auto d=inbox.submit({42,-7,3,0,11});inbox.reset();
    check(d.status()==Inbox::Status::Rejected && !d.region());
    auto e=inbox.submit({42,-7,3,0,11});
    inbox.drain([](auto)->std::shared_ptr<Region>{throw std::runtime_error("resolve");});
    check(e.status()==Inbox::Status::Rejected && !e.region());
    auto f=inbox.submit({42,-7,3,7,11});inbox.drain(resolve);check(!f.region());
    auto g=inbox.submit({41,-7,3,0,11});inbox.drain(resolve);check(!g.region());
    // Concurrent producer and sole owner: publish immutable handles, recycle slots.
    std::atomic<bool> done=false;std::atomic<unsigned> accepted=0;
    std::thread producer([&]{for(unsigned i=0;i<20000;++i){
        Inbox::Handle h;while(!(h=inbox.submit({42,-7,3,0,11})))std::this_thread::yield();
        while(h.status()==Inbox::Status::Pending)std::this_thread::yield();
        assert(h.region()==terra);++accepted;
    }done.store(true,std::memory_order_release);});
    while(!done.load(std::memory_order_acquire)){inbox.drain(resolve);std::this_thread::yield();}
    producer.join();check(accepted==20000);check(inbox.drain(resolve)==0);
    std::cout<<passed<<"/"<<passed<<" checks; "<<accepted<<" concurrent requests\n";
}
