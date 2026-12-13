#include "utils/concurrency/Priority_Bucket_Queue.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <optional>
#include <vector>
#include <atomic>
static thread_local long fail_after = -1;
void* operator new(std::size_t n) {
    if (fail_after == 0) throw std::bad_alloc();
    if (fail_after > 0) --fail_after;
    if (auto p=std::malloc(n?n:1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
using P=std::unique_ptr<int>;
using Q=Priority_Bucket_Queue<P,1,8,2>;
// Reproduce the pre-fix drain/reinsert sequence against the same real buckets.
template<class Queue,class Score> bool reprio(Queue& q,Score score,std::atomic<size_t>& count){
    if constexpr(requires{q.reprioritize(score,&count);}) return q.reprioritize(score,&count);
    else {
        try {
            std::vector<P> jobs; P item;
            while(q.try_pop(item)){count.fetch_sub(1); jobs.push_back(std::move(item));}
            for(auto& job:jobs){auto p=score(job);if(p){q.push(std::move(job),*p);count.fetch_add(1);}}
            return true;
        } catch(const std::bad_alloc&){return false;}
    }
}
template<class Queue> bool pending(Queue& q){if constexpr(requires{q.reprioritize_pending();})return q.reprioritize_pending();else return false;}
int main(){
    int pass=0,total=0;
    auto check=[&](bool x,const char* name){++total;pass+=x;if(!x)std::cout<<"FAIL "<<name<<'\n';};
    for(long fault=0;fault<32;++fault){
        Q q;std::atomic<size_t> count{0};constexpr int n=1000;
        for(int i=0;i<n;++i){q.push(std::make_unique<int>(i),i%8);++count;}
        auto score=[](P& p)->std::optional<int>{return *p%7==0?std::nullopt:std::optional<int>{0};};
        fail_after=fault;bool ok=reprio(q,score,count);fail_after=-1;
        if(!ok && pending(q)) ok=reprio(q,score,count);
        std::vector<int> seen(n);P item;int delivered=0;bool valid=true;
        while(q.try_pop(item)){--count;++delivered;if(!item||*item<0||*item>=n)valid=false;else ++seen[*item];}
        for(int i=0;i<n;++i)valid&=seen[i]==(i%7!=0);
        check(ok && valid && delivered==857 && count==0,"fault recovery/cancel/count/exactly once");
    }
    {
        Q q;std::atomic<size_t> count{0};for(int i=0;i<1000;++i){q.push(std::make_unique<int>(i),i%8);++count;}
        auto score=[](P&)->std::optional<int>{return 0;};
        fail_after=1;bool ok=reprio(q,score,count);fail_after=-1;
        check(!ok && pending(q),"retained suffix after allocation failure");
        q.clear();count=0;P out;
        check(!pending(q)&&!q.try_pop(out),"clear discards retired epoch");
        q.push(std::make_unique<int>(42),1);++count;
        check(reprio(q,score,count)&&q.try_pop(out)&&*out==42,"reuse after clear");
    }
    {
        Q q;std::atomic<size_t> count{0};for(int i=0;i<5000;++i){q.push(std::make_unique<int>(i),i%8);++count;}
        int scores=0;auto score=[&](P&)->std::optional<int>{++scores;return 7;};
        check(reprio(q,score,count)&&scores<=4096,"bounded pass");
        std::vector<int> seen(5000);P p;while(q.try_pop(p)){++seen[*p];--count;}
        bool valid=count==0;for(auto x:seen)valid&=x==1;check(valid,"bounded pass no loss");
    }
    std::cout<<pass<<'/'<<total<<" checks\n";return pass!=total;
}
