#include "world/generation/Region_Cache.h"
#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <string_view>
#include <vector>
using namespace std::chrono_literals;
// Fallback permits the identical regression to be compiled against the previous
// header, where emergency reclamation did not exist.
template<class Cache> size_t reclaim(Cache& cache) {
    if constexpr (requires { cache.release_unused_ready(); }) return cache.release_unused_ready();
    else return 0;
}
int main(int argc,char** argv) {
    int pass=0,total=0;
    auto check=[&](bool ok,const char* name){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<std::endl;};
    if(argc>1 && std::string_view(argv[1])=="recursive"){
        Region_Cache<int> c;bool rejected=false;
        try {c.get(1,2,[&]{c.get(1,2,[]{return std::make_unique<int>(2);});return std::make_unique<int>(1);});}
        catch(const std::logic_error&){rejected=true;}
        check(rejected,"recursive same-key construction rejected");
        check(!c.is_ready(1)&&*c.get(1,2,[]{return std::make_unique<int>(3);})==3,"recursive failure is retryable");
    } else {
        for(size_t cap:{size_t(0),size_t(1)}){
            Region_Cache<int> c;std::promise<void> entered,release,secondEntered;auto go=release.get_future().share();
            std::atomic<int> builds{0};
            auto a=std::async(std::launch::async,[&]{return c.get(1,cap,[&]{++builds;entered.set_value();go.wait();return std::make_unique<int>(42);});});
            entered.get_future().wait();
            auto other=c.get(2,cap,[]{return std::make_unique<int>(7);});
            auto b=std::async(std::launch::async,[&]{secondEntered.set_value();return c.get(1,cap,[&]{++builds;return std::make_unique<int>(99);});});
            secondEntered.get_future().wait();
            auto status=b.wait_for(100ms);
            release.set_value();auto first=a.get(),second=b.get();
            check(status==std::future_status::timeout,"same-key waiter remains attached under cache pressure");
            check(builds==1&&first==second&&*second==42,"single build, identical shared result");
            check(other&&*other==7,"independent region completed while first blocked");
            if(cap==0)check(!c.is_ready(1)&&!c.is_ready(2),"zero ready capacity retains no completed entries");
            else check(c.is_ready(1)&&!c.is_ready(2),"ready LRU bound restored after completion");
        }
        {Region_Cache<int> c;bool rejected=false;
         try{c.get(1,2,[]{return std::unique_ptr<int>{};});}catch(const std::runtime_error&){rejected=true;}
         check(rejected,"null builder result rejected");check(!c.is_ready(1)&&*c.get(1,2,[]{return std::make_unique<int>(5);})==5,"null result does not poison cache");}
        {Region_Cache<int> c;std::promise<void> entered,release;auto go=release.get_future().share();
         auto a=std::async(std::launch::async,[&]{return c.get(1,0,[&]{entered.set_value();go.wait();return std::make_unique<int>(1);});});
         entered.get_future().wait();c.clear();auto current=c.get(1,1,[]{return std::make_unique<int>(2);});
         release.set_value();auto old=a.get();check(*old==1&&c.try_get(1)==current,"stale successful build cannot evict current generation");}
    }
    if(argc==1) {
        using Buffer = std::vector<unsigned char>;
        constexpr size_t bytes = 1024 * 1024;
        Region_Cache<Buffer> c;
        std::vector<std::weak_ptr<const Buffer>> observers;
        for(int i=0;i<32;++i) observers.emplace_back(c.get(i,32,[=]{return std::make_unique<Buffer>(bytes,42);}));
        auto lease=c.try_get(0);
        std::promise<void> entered, release;
        auto go=release.get_future().share();
        auto build=std::async(std::launch::async,[&]{return c.get(99,32,[&]{entered.set_value();go.wait();return std::make_unique<Buffer>(bytes,7);});});
        entered.get_future().wait();
        const auto begin=std::chrono::steady_clock::now();
        const auto dropped=reclaim(c);
        const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
        size_t released=0;
        for(const auto& w:observers) if(w.expired()) ++released;
        check(dropped==31&&released==31,"emergency frees unleased completed payloads");
        check(lease&&(*lease)[0]==42&&c.try_get(0)==lease,"emergency preserves active reader");
        check(!c.is_ready(99),"unfinished region is not marked ready");
        std::atomic<int> duplicate{0};
        auto waiter=std::async(std::launch::async,[&]{return c.get(99,32,[&]{++duplicate;return std::make_unique<Buffer>(bytes,1);});});
        check(waiter.wait_for(50ms)==std::future_status::timeout,"inflight builder remains registered during emergency");
        release.set_value();auto first=build.get(),second=waiter.get();
        check(first==second&&duplicate==0&&(*first)[0]==7,"existing work completes without duplicate build");
        first.reset();second.reset();lease.reset();
        check(reclaim(c)==2&&observers[0].expired(),"second pass frees retired reader and builder");
        check(reclaim(c)==0,"repeated emergency reclamation is idempotent");
        auto restored=c.get(0,32,[=]{return std::make_unique<Buffer>(bytes,42);});
        check(restored&&(*restored)[0]==42,"evicted deterministic region can be reconstructed");
        std::cout<<"reclaimed payload MiB="<<released<<" duration_ms="<<elapsed<<'\n';
    }
    std::cout<<pass<<'/'<<total<<" checks\n";return pass!=total;
}
