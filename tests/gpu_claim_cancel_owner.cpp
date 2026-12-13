#include "world/chunks/Gpu_Claim_Cancel_Inbox.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <map>
#include <thread>
#include <vector>

using Inbox=OptiCraft::Gpu_Claim_Cancel_Inbox;

struct Claim {
    uint64_t serial=0;
    uint64_t generation=0;
    bool bound=false;
};

// Exact same owner-side rejection rule as Chunk_Manager::drain_deferred_gpu_claim_cancels.
struct World {
    std::thread::id owner=std::this_thread::get_id();
    uint64_t generation=1;
    std::map<int,Claim> claims;
    size_t canceled=0;
    void drain(Inbox& inbox) {
        assert(std::this_thread::get_id()==owner);
        auto batch=inbox.take_all();
        for(const auto& [id,r]:batch) {
            if(r.generation!=generation) continue;
            const auto it=claims.find(r.x);
            if(it==claims.end() || it->second.serial!=id || it->second.bound)continue;
            claims.erase(it);
            ++canceled;
        }
    }
};

int main(int argc,char**argv) {
    (void)argc;(void)argv;
    int checks=0;
    auto ok=[&](bool value,const char* name) {
        if(!value) {std::cerr<<"FAIL "<<name<<'\n';std::exit(1);}
        ++checks;
        std::cout<<"PASS "<<name<<'\n';
    };
    {
        Inbox queue;World w;
        w.claims.emplace(10,Claim{41,1,false});
        ok(queue.submit(10,5,9,41,1),"enqueue valid exact claim");
        ok(w.claims.size()==1,"producer does not mutate owner claim table");
        ok(queue.pending()==1,"pending work visible");
        w.drain(queue);
        ok(w.claims.empty() && w.canceled==1,"owner applies cancellation");
        ok(queue.pending()==0,"drain clears queue");
        w.drain(queue);ok(w.canceled==1,"no repeat after drain");
        ok(!queue.submit(0,0,0,0,1) && !queue.submit(0,0,0,1,0),"invalid ticket and epoch rejected");
    }
    {
        Inbox queue;World w;
        w.claims.emplace(10,Claim{45,2,false});
        ok(queue.submit(10,0,0,44,1),"stale generation accepted for safe disposal");
        w.generation=2;w.drain(queue);
        ok(w.claims.at(10).serial==45,"previous world request cannot touch new world");
        ok(queue.submit(10,0,0,44,2),"old claim same generation still accepted for safe disposal");
        w.drain(queue);ok(w.claims.at(10).serial==45,"old claim cannot revoke new serial at same position");
        w.claims.at(10).bound=true;
        queue.submit(10,0,0,45,2);w.drain(queue);
        ok(w.claims.at(10).bound,"bound GPU source cannot be revoked");
        w.claims.at(10).bound=false;
        queue.submit(10,0,0,45,2);w.drain(queue);
        ok(w.claims.empty(),"valid unbound source canceled");
    }
    {
        Inbox queue;World w;
        w.claims.emplace(7,Claim{999,1,false});
        for(int n=0;n<1000;++n)queue.submit(7,5,8,999,1);
        ok(true,"duplicate submissions accepted");
        ok(queue.pending()==1,"duplicates coalesce by serial");
        w.drain(queue);ok(w.canceled==1,"duplicates canceled only once");
        queue.submit(7,5,8,999,1);w.drain(queue);
        ok(w.canceled==1,"late duplicate is idempotent");
    }
    {
        constexpr int threads=6, perThread=1200;
        Inbox queue;World w;
        for(int k=0;k<threads*perThread;++k)w.claims.emplace(k,Claim{uint64_t(k+1000),1,false});
        std::atomic<int> ready{0};
        std::vector<std::thread> senders;
        for(int t=0;t<threads;++t)senders.emplace_back([&,t] {
            ready.fetch_add(1);
            while(ready.load()<threads)std::this_thread::yield();
            for(int k=t*perThread;k<(t+1)*perThread;++k){
                queue.submit(k,0,0,uint64_t(k+1000),1);
                queue.submit(k,0,0,uint64_t(k+1000),1);
            }
        });
        for(auto& x:senders)x.join();
        ok(queue.pending()==threads*perThread,"six concurrent senders preserve all tickets");
        ok(w.claims.size()==threads*perThread,"foreign threads leave claim map unchanged");
        w.drain(queue);
        ok(w.claims.empty() && w.canceled==threads*perThread,"all tickets consumed exactly once");
    }
    {
        // Concurrent producer + owner drain: request may land before or after
        // the current swap. A later owner tick must still consume it.
        Inbox queue;World w;constexpr int total=8000;
        for(int k=0;k<total;++k)w.claims.emplace(k,Claim{uint64_t(k+40000),1,false});
        std::atomic<bool> done{false};
        std::thread producer([&] {
            for(int k=0;k<total;++k)queue.submit(k,0,0,uint64_t(k+40000),1);
            done.store(true,std::memory_order_release);
        });
        while(!done.load(std::memory_order_acquire))w.drain(queue);
        producer.join();w.drain(queue);
        ok(w.claims.empty(),"concurrent swap and publication cannot lose tickets");
    }
    {
        Inbox queue;
        for(int k=0;k<410;++k)queue.submit(k,0,0,uint64_t(k+80000),1);
        const auto b1=queue.take_for_tick();
        ok(b1.count==128 && queue.pending()==282,"first tick bounded to 128 cancellations");
        const auto b2=queue.take_for_tick();
        ok(b2.count==128 && queue.pending()==154,"second tick retains outstanding work");
        const auto b3=queue.take_for_tick();
        const auto b4=queue.take_for_tick();
        ok(b3.count==128 && b4.count==26 && queue.pending()==0,"large wave drains across four ticks");
        auto b5=queue.take_for_tick();
        ok(b5.count==0,"empty tick does not perform extra work");
    }
    {
        Inbox q;World w;
        for(int k=0;k<24;++k)w.claims.emplace(k,Claim{uint64_t(k+90000),1,false});
        for(int k=0;k<24;++k)q.submit(k,0,0,uint64_t(k+90000),1);
        q.discard();
        ok(q.pending()==0,"shutdown clears mailbox");
        w.drain(q);ok(w.claims.size()==24,"discard itself never mutates world");
    }
    {
        Inbox inbox;
        const auto begin=std::chrono::steady_clock::now();
        constexpr int repeat=50000;
        for(int i=0;i<repeat;++i)inbox.submit(i,0,0,uint64_t(i+1),1);
        const auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now()-begin).count();
        ok(inbox.pending()==repeat,"large batch keeps distinct tickets");
        std::cout<<"BENCH owner-mailbox enqueue 50000 unique: "<<elapsed<<" us\n";
    }
    std::cout<<"PASS total="<<checks<<"\n";
}
