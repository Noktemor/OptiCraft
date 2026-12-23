#include "world/generation/Region_Cache.h"
#include <cassert>
#include <iostream>
#include <latch>
#include <vector>
int main(){
 Region_Cache<int> cache;using P=Region_Cache<int>::Probe;
 assert(cache.probe(-42)==P::Missing);
 std::latch started(1),resume(1);
 std::jthread worker([&]{auto r=cache.get(-42,4,[&]{started.count_down();resume.wait();return std::make_shared<int>(42);});assert(*r==42);});
 started.wait();{auto u=cache.try_usage();assert(u&&u->pending==1&&u->ready==0&&u->payload_bytes==0);}assert(cache.probe(-42)==P::Pending);assert(cache.probe(0)==P::Missing);
 for(int i=0;i<100000;++i)assert(cache.probe(-42)==P::Pending);
 resume.count_down();worker.join();{auto u=cache.try_usage();assert(u&&u->ready==1&&u->pending==0&&u->payload_bytes==sizeof(int));}assert(cache.probe(-42)==P::Ready);cache.clear();assert(cache.probe(-42)==P::Missing);
 auto r=cache.get(-42,1,[]{return std::make_shared<int>(7);});assert(*r==7&&cache.probe(-42)==P::Ready);
 // Retained readers survive eviction; evicted payload is not cache-owned.
 auto next=cache.get(1,1,[]{return std::make_shared<int>(8);});
 assert(*r==7&&*next==8&&cache.try_usage()->payload_bytes==sizeof(int));
 assert(cache.release_unused_ready()==0);next.reset();
 assert(cache.release_unused_ready()==1&&cache.try_usage()->payload_bytes==0);
 // Clear while a construction is pending; replacement cannot inherit its bytes.
 std::latch oldStarted(1),oldResume(1);
 std::jthread old([&]{assert(*cache.get(2,1,[&]{oldStarted.count_down();oldResume.wait();return std::make_shared<int>(9);})==9);});
 oldStarted.wait();cache.clear();
 auto replacement=cache.get(2,1,[]{return std::make_shared<int>(10);});
 oldResume.count_down();old.join();
 assert(*replacement==10&&cache.try_usage()->ready==1&&cache.try_usage()->payload_bytes==sizeof(int));
 try {cache.get(3,1,[]()->std::shared_ptr<int>{throw std::runtime_error("failure");});assert(false);}
 catch(const std::runtime_error&) {}
 assert(cache.try_usage()->ready==1&&cache.try_usage()->pending==0&&cache.try_usage()->payload_bytes==sizeof(int));
 struct Payload {
     std::vector<int> v;
     size_t cache_payload_bytes()const noexcept{return sizeof(*this)+v.capacity()*sizeof(int);}
 };
 using Nested=Region_Cache<Payload,true>;
 assert(Nested::global_usage().ready==0);
 {
     Nested a,b;
     auto make=[] {auto p=std::make_shared<Payload>();p->v.reserve(100);return p;};
     auto x=a.get(1,2,make);auto y=b.get(2,2,make);
     const auto bytes=x->cache_payload_bytes();
     assert(a.try_usage()->payload_bytes==bytes&&Nested::global_usage().payload_bytes==bytes+y->cache_payload_bytes());
     assert(Nested::global_usage().ready==2);
     a.clear();assert(Nested::global_usage().ready==1&&Nested::global_usage().payload_bytes==y->cache_payload_bytes());
 }
 assert(Nested::global_usage().ready==0&&Nested::global_usage().payload_bytes==0);
 std::cout<<"missing/pending/ready/rebuilt, 100000 nonblocking observations; payload/eviction/clear race/failure/nested totals PASS\n";
}
