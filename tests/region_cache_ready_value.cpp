#include "world/generation/Region_Cache.h"
#include <latch>
#include <thread>
#include <atomic>
#include <iostream>
#include <cassert>
using Cache=Region_Cache<int,true>;
int main(){
 Cache c;std::latch entering(1),release(1),waiter(1);std::atomic<int> builds=0;
 std::shared_ptr<const int> a,b;
 std::thread t([&]{a=c.get(1,3,[&]{++builds;entering.count_down();release.wait();return std::make_unique<int>(7);});});
 entering.wait();assert(c.probe(1)==Cache::Probe::Pending&&!c.try_get(1)&&!c.is_ready(1));
 std::thread u([&]{waiter.count_down();b=c.get(1,3,[&]{++builds;return std::make_unique<int>(9);});});
 waiter.wait();release.count_down();t.join();u.join();assert(builds==1&&a==b&&*a==7&&c.is_ready(1));
 auto usage=c.try_usage();assert(usage&&usage->ready==1&&usage->pending==0&&usage->payload_bytes==sizeof(int));
 assert(Cache::global_usage().ready==1);
 assert(c.release_unused_ready()==0);
 a.reset();b.reset();assert(c.release_unused_ready()==1&&Cache::global_usage().ready==0);
 // Clear while an old generation is still building. Its copied promise
 // must finish for the old caller, never replace or account the new value.
 std::latch oldEnter(1),oldRelease(1);std::shared_ptr<const int> old;
 std::thread v([&]{old=c.get(5,2,[&]{oldEnter.count_down();oldRelease.wait();return std::make_unique<int>(11);});});
 oldEnter.wait();c.clear();auto replacement=c.get(5,2,[]{return std::make_unique<int>(22);});oldRelease.count_down();v.join();
 assert(*old==11&&*replacement==22&&c.try_get(5)==replacement&&Cache::global_usage().ready==1);
 assert(c.release_unused_ready()==0);replacement.reset();assert(c.release_unused_ready()==1);
 bool recursive=false;try{(void)c.get(8,2,[&](){(void)c.get(8,2,[]{return std::make_unique<int>(2);});return std::make_unique<int>(1);});}catch(const std::logic_error&){recursive=true;}
 assert(recursive&&c.probe(8)==Cache::Probe::Missing);
 bool failed=false;try{(void)c.get(9,2,[]()->std::unique_ptr<int>{throw std::runtime_error("fail");});}catch(const std::runtime_error&){failed=true;}
 assert(failed&&c.probe(9)==Cache::Probe::Missing);
 (void)c.get(9,2,[]{return std::make_unique<int>(9);});
 (void)c.get(10,2,[]{return std::make_unique<int>(10);});
 (void)c.try_get(9);
 (void)c.get(11,2,[]{return std::make_unique<int>(11);});
 assert(c.probe(10)==Cache::Probe::Missing&&c.probe(9)==Cache::Probe::Ready&&c.probe(11)==Cache::Probe::Ready);
 c.clear();assert(Cache::global_usage().ready==0&&Cache::global_usage().payload_bytes==0);
 auto zero=c.get(12,0,[]{return std::make_unique<int>(12);});assert(*zero==12&&c.probe(12)==Cache::Probe::Missing);
 std::cout<<"pending shared result, ready lease, stale clear, recursion, failures, LRU, zero capacity, accounting PASS\n";
}
