#include "rendering/Chunk_Cache_Inbox.h"
#include "core/game/Game_World_Frame_Exchange.h"
#include <algorithm>
#include <atomic>
#include <iostream>
#include <new>
#include <thread>
#include <type_traits>
#include <vector>

static int passed=0,total=0;
void check(const char* label,bool ok){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';}
struct FailingKey {
    int key;
    FailingKey(int x):key(x){}
    FailingKey(const FailingKey&)=default;
    FailingKey(FailingKey&&){throw std::bad_alloc();}
};
using Box=Chunk_Cache_Inbox<int>;
using Exchange=Game_World_Frame_Exchange<int,int>;
int main(){
    Box box;
    auto b=box.take();
    check("initial empty revision",b.revision==0&&!b.reset&&b.unloaded.empty());
    box.post(10);box.post(20);
    check("revision advances for each eviction",box.revision()==2);
    check("older view cannot consume future events",!box.take_for(1));
    auto take=box.take_for(2);
    check("current view consumes complete batch",take&&take->revision==2&&!take->reset&&take->unloaded==std::vector<int>{10,20});
    check("events are consumed once",box.take().unloaded.empty());
    box.post(30);box.reset_world();box.post(40);
    check("world reset fences prior snapshots",!box.take_for(3));
    b=box.take();
    check("reset subsumes old and new evictions",b.reset&&b.unloaded.empty()&&b.revision==5);
    box.post(50);
    b=box.take();check("ordinary notifications resume after reset",!b.reset&&b.unloaded==std::vector<int>{50});
    for(std::size_t i=0;i<Box::max_pending;++i)box.post(int(i));
    b=box.take();check("exact queue capacity retained",!b.reset&&b.unloaded.size()==Box::max_pending);
    for(std::size_t i=0;i<=Box::max_pending;++i)box.post(int(i));
    b=box.take();check("overflow escalates to complete reset",b.reset&&b.unloaded.empty());
    Chunk_Cache_Inbox<FailingKey> fail;
    FailingKey key(1);fail.post(key);
    auto fb=fail.take();check("queue admission failure requests complete reset",fb.reset&&fb.revision==1&&fb.unloaded.empty());
    // Publication fence uses the real world exchange, including retained frames.
    Box channel;Exchange exchange;
    auto members=std::make_shared<const std::vector<int>>(std::vector<int>{1,2,3});
    exchange.publish(1,1,members,{},channel.revision());auto old=exchange.acquire();
    channel.post(2);
    check("retained frame keeps its old cache revision",old->gl_cache_revision==0&&channel.revision()==1);
    check("future evictions not taken for retained frame",!channel.take_for(old->gl_cache_revision));
    exchange.publish(2,2,std::make_shared<const std::vector<int>>(std::vector<int>{1,3}),{},channel.revision());auto current=exchange.acquire();
    auto next=channel.take_for(current->gl_cache_revision);
    check("matching new snapshot admits eviction",next&&next->unloaded==std::vector<int>{2});
    check("retained membership unchanged",*old->residents==std::vector<int>{1,2,3});
    channel.reset_world();exchange.invalidate();
    check("world reset rejects both retained revisions",!channel.take_for(old->gl_cache_revision)&&!channel.take_for(current->gl_cache_revision));
    exchange.publish(3,3,members,{},channel.revision());next=channel.take_for(exchange.acquire()->gl_cache_revision);
    check("same coordinates in new world require reset",next&&next->reset&&next->unloaded.empty());
    // Concurrent producers can notify while a consumer holds a batch.
    Box parallel; constexpr int rounds=2000;
    std::atomic<int> go{0};
    std::thread a([&]{while(!go.load()){}for(int i=0;i<rounds;++i)parallel.post(i);});
    std::thread c([&]{while(!go.load()){}for(int i=0;i<rounds;++i)parallel.post(rounds+i);});
    go.store(1);a.join();c.join();b=parallel.take();std::sort(b.unloaded.begin(),b.unloaded.end());
    bool correct=b.unloaded.size()==2*rounds;for(std::size_t i=0;i<b.unloaded.size();++i)correct=correct&&b.unloaded[i]==int(i);
    check("4000 concurrent notifications preserved",correct&&!b.reset&&b.revision==2*rounds);
    parallel.post(7);auto held=parallel.take();std::thread producer([&]{parallel.post(8);});producer.join();
    check("producer independent of outstanding consumer batch",held.unloaded==std::vector<int>{7}&&parallel.take().unloaded==std::vector<int>{8});
    Box stress;std::atomic<bool> done=false;std::atomic<int> consumed=0;std::atomic<bool> valid=true;
    // Bound each producer cycle so this test counts each event, not overflow resets.
    std::thread writer([&]{for(int i=0;i<20000;++i){stress.post(i);while(consumed.load()<=i)std::this_thread::yield();}done=true;});
    std::thread reader([&]{std::uint64_t expected=0;while(!done.load()){auto batch=stress.take();if(batch.reset)valid=false;for(int k:batch.unloaded){if(k!=int(expected))valid=false;++expected;consumed.store(int(expected));}std::this_thread::yield();}});
    writer.join();reader.join();check("20000 interleaved posts and drains preserve order",valid&&consumed==20000&&stress.revision()==20000);
    std::cout<<passed<<'/'<<total<<'\n';return passed!=total;
}
