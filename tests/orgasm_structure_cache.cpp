#include "world/generation/Structure_Plan_Cache.h"
#include <cassert>
#include <atomic>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>
int main(){
    Structure_Plan_Cache<std::shared_ptr<const int>,4> cache;
    auto hot=std::make_shared<const int>(17);
    assert(cache.publish(0,hot)==hot);
    for(int i=1;i<=500;++i){
        assert(cache.find(0).value()==hot);
        cache.publish(i,std::make_shared<const int>(i));
        assert(cache.size()<=4);
    }
    assert(cache.find(0).value()==hot);
    assert(!cache.find(1));
    // Empty negative values are hits and must not request another producer.
    cache.publish(-1,{});
    assert(cache.find(-1).has_value()&&!cache.find(-1).value());
    assert(cache.publish(0,std::make_shared<const int>(99))==hot);
    // Erasing or clearing cannot invalidate a consumer's acquired reference.
    cache.clear();
    assert(!cache.find(0)&&*hot==17);
    // Reentrant deleter proves last shared ownership is released unlocked.
    std::atomic_int destroyed=0;
    auto deleter=[&](const int* p){assert(cache.size()<=4);delete p;++destroyed;};
    cache.publish(1,std::shared_ptr<const int>(new int(1),deleter));
    for(int i=2;i<=5;++i)cache.publish(i,std::make_shared<const int>(i));
    assert(destroyed==1);
    cache.publish(7,std::shared_ptr<const int>(new int(7),deleter));
    cache.clear();assert(destroyed==2);
    // Several publishers of the same immutable key retain the first value.
    std::vector<std::thread> workers;
    std::atomic<const int*> retained=nullptr;
    for(int i=0;i<8;++i)workers.emplace_back([&,i]{
        for(int j=0;j<1000;++j){
            const auto v=cache.publish(100,std::make_shared<const int>(i));
            const int* expected=nullptr;
            retained.compare_exchange_strong(expected,v.get());
            assert(retained==v.get());
        }
    });
    for(auto& t:workers)t.join();
    assert(cache.size()==1);
    Structure_Plan_Cache<std::optional<int>,2> sites;
    sites.publish(1,std::nullopt);
    assert(sites.find(1).has_value()&&!sites.find(1).value().has_value());
    std::cout<<"500 cold inserts keep hot plan, negative hit, eviction/clear unlocked, 8000 concurrent publishes retain one value\n";
}
