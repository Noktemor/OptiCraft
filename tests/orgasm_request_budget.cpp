#include "world/chunks/Orgasm_Request_Budget.h"
#include "world/chunks/Orgasm_Request_Set.h"
#include <cassert>
#include <iostream>
#include <random>
#include <thread>
#include <unordered_map>
#include <vector>
int main(){
    using namespace Chunk_Residency;
    Request_Budget budget;
    Request_Set active;
    auto first=budget.reserve(Request_Budget::generation_bytes);
    assert(first&&active.insert(-8,3,9,first.ticket()));
    const auto old=first.ticket();
    const auto copy=first; // worker owns a reference during retirement
    assert(active.erase(-8,3,9,old));
    auto next=budget.reserve(Request_Budget::disk_bytes);
    assert(next&&next.ticket()!=old&&active.insert(-8,3,9,next.ticket()));
    assert(!active.erase(-8,3,9,old)&&!active.erase(-8,3,9,0));
    first={};assert(budget.reserved()==Request_Budget::generation_bytes+Request_Budget::disk_bytes);
    assert(active.matches(-8,3,9,next.ticket()));
    assert(active.erase(-8,3,9,next.ticket()));next={};
    assert(budget.reserved()==Request_Budget::generation_bytes); // still retired, copied lease alive
    // Limit drop cannot revoke the existing reservation. Only free bytes are
    // available for new admissions, until every consumer of that lease ends.
    budget.observe_available(16*Request_Budget::MiB,8*Request_Budget::MiB);
    assert(budget.limit()==Request_Budget::MiB/2&&!budget.reserve(1));
    budget.observe_available(16ull*1024*Request_Budget::MiB,16ull*1024*Request_Budget::MiB);
    {
        Request_Budget slots;
        std::vector<Request_Budget::Lease> leases;
        for(size_t i=0;i<Request_Budget::slots;++i){auto t=slots.reserve(1);assert(t);leases.push_back(std::move(t));}
        assert(!slots.reserve(1)&&slots.reserved()==Request_Budget::slots);
        leases.clear();assert(slots.reserved()==0);
    }
    // Concurrent last-consumer release and slot reuse, including limit
    // pressure. Refcounts and reservation sums cannot underflow.
    {
        Request_Budget shared;
        std::vector<Request_Budget::Lease> batch;
        for(int round=0;round<64;++round){
            for(int j=0;j<128;++j){auto t=shared.reserve(128);assert(t);batch.push_back(std::move(t));}
            std::thread worker([jobs=std::move(batch)]() mutable {jobs.clear();});
            batch.clear();
            for(int j=0;j<128;++j){auto t=shared.reserve(256);assert(t);batch.push_back(std::move(t));}
            worker.join();
            assert(shared.reserved()==128*256);
            batch.clear();assert(shared.reserved()==0);
        }
    }
    // Active coordinate map uses bounded open addressing, not linear scans.
    std::mt19937 rng(231);
    std::unordered_map<int,uint64_t> ref;
    uint64_t ticket=1;
    for(int n=0;n<100000;++n){
        int x=int(rng()%400)-200;
        if(n%3==0){
            bool want=ref.size()<384&&!ref.contains(x);
            bool inserted=active.insert(x,-3,-x,ticket);
            assert(want==inserted);if(inserted)ref[x]=ticket;
            ++ticket;
        }else if(n%3==1){
            auto it=ref.find(x);
            assert(active.matches(x,-3,-x,it==ref.end()?0:it->second)==(it!=ref.end()));
            if(it!=ref.end()){assert(active.erase(x,-3,-x,it->second));ref.erase(it);}
        }else assert(active.contains(x,-3,-x)==ref.contains(x));
        assert(active.size()==ref.size());
    }
    std::cout<<"tickets, retired credits, bounds, 8192 concurrent retire/reuse and 100000 active-map operations PASS\n";
}
