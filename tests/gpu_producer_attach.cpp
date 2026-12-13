// The runner includes the real Chunk_Manager owner-drain function; the
// surrounding manager state is an isolated harness, not a Vulkan device.
#include "world/chunks/Gpu_Producer_Inbox.h"
#include <atomic>
#include <functional>
#include <iostream>
#include <thread>
#include <vector>
#include <chrono>
#include <cassert>
using Inbox=OptiCraft::Gpu_Producer_Inbox<std::function<bool(int)>>;
struct Chunk_Manager {
    Inbox m_gpu_producer_inbox;
    Inbox::Handle m_gpu_generation_producer;
    std::atomic<bool> m_gpu_disabled{false};
    uint64_t m_column_backlog_generation=27,m_gpu_visual_generation=27;
    bool m_load_backlog=false,m_unload_backlog=false;
    int pending=4,bound=8,prunes=0,radius=9;
    std::chrono::steady_clock::time_point m_next_gpu_visual_retry=std::chrono::steady_clock::now();
    void prune_gpu_generation_claims(bool all){assert(all);++prunes;pending=0;}
    void drain_gpu_generation_stop(bool closing=false);
};
#include "gpu_producer_attach_body.inc"
int checks=0,failed=0;
#define CHECK(x) do{++checks;if(!(x)){++failed;std::cerr<<"FAIL "<<#x<<" at "<<__LINE__<<'\n';}}while(false)
int main(){
    Chunk_Manager m;int a=0,b=0;
    CHECK(!m.m_gpu_producer_inbox.submit({}));
    Inbox::Handle first;
    std::thread graphics([&]{first=m.m_gpu_producer_inbox.submit([&](int n){a+=n;return true;});});graphics.join();
    CHECK(first && !m.m_gpu_generation_producer);
    CHECK(m.prunes==0 && m.pending==4 && m.bound==8);
    CHECK(m.m_column_backlog_generation==27 && m.radius==9);
    CHECK(!m.m_gpu_producer_inbox.submit([](int){return true;}));
    m.drain_gpu_generation_stop();
    CHECK(m.m_gpu_generation_producer==first && m.prunes==1);
    CHECK(m.pending==0 && m.bound==8 && m.radius==9);
    CHECK(m.m_load_backlog && m.m_unload_backlog && m.m_column_backlog_generation==0 && m.m_gpu_visual_generation==0);
    CHECK(first->offer(7) && a==7);
    m.drain_gpu_generation_stop();CHECK(m.prunes==1);
    std::thread revoke([&]{first->stop();});revoke.join();
    CHECK(first->stopped() && !first->offer(1) && a==7);
    CHECK(m.m_gpu_generation_producer==first && !m.m_gpu_disabled);
    CHECK(!m.m_gpu_producer_inbox.submit([](int){return true;}));
    m.m_load_backlog=false;m.m_column_backlog_generation=27;
    m.drain_gpu_generation_stop();
    CHECK(!m.m_gpu_generation_producer && m.m_gpu_disabled && m.prunes==2);
    CHECK(m.m_load_backlog && m.m_column_backlog_generation==0 && m.bound==8);
    auto second=m.m_gpu_producer_inbox.submit([&](int n){b+=n;return true;});CHECK(second && second!=first);
    first->stop();m.drain_gpu_generation_stop();
    CHECK(m.m_gpu_generation_producer==second && !second->stopped() && second->offer(4) && b==4);
    CHECK(m.prunes==3 && m.bound==8);
    m.drain_gpu_generation_stop(true);
    CHECK(!m.m_gpu_generation_producer && second->stopped() && !second->offer(5) && b==4);
    CHECK(!m.m_gpu_producer_inbox.submit([](int){return true;}));
    m.drain_gpu_generation_stop();CHECK(m.prunes==4);
    // Stop before install: no policy is applied and no unbound claims pruned.
    Chunk_Manager pending;auto canceled=pending.m_gpu_producer_inbox.submit([](int){return true;});canceled->stop();pending.drain_gpu_generation_stop();
    CHECK(!pending.m_gpu_generation_producer && pending.m_gpu_disabled && pending.prunes==0);
    Chunk_Manager closing;auto beforeClose=closing.m_gpu_producer_inbox.submit([](int){return true;});closing.drain_gpu_generation_stop(true);
    CHECK(beforeClose->stopped() && !closing.m_gpu_generation_producer && closing.prunes==0);
    // 16 simultaneous submitters, exactly one accepted per world.
    bool unique=true;for(int i=0;i<32;++i){Inbox inbox;std::atomic<int> winners=0;std::vector<std::thread> threads;for(int t=0;t<16;++t)threads.emplace_back([&]{if(inbox.submit([](int){return true;}))++winners;});for(auto& t:threads)t.join();unique &= winners==1 && bool(inbox.poll().session);}
    CHECK(unique);
    // Close racing submit: either submit loses, or its exact token is revoked.
    bool closeSafe=true;for(int i=0;i<1000;++i){Inbox inbox;Inbox::Handle ticket;std::thread t([&]{ticket=inbox.submit([](int){return true;});});auto result=inbox.poll(true);t.join();closeSafe &= !result.session && (!ticket || ticket->stopped()) && !inbox.poll().session && !inbox.submit([](int){return true;});}
    CHECK(closeSafe);
    // Stop racing the owner poll: the next poll removes the same session; a
    // delayed repeated stop on that token cannot touch a newly offered one.
    bool stopSafe=true;for(int i=0;i<1000;++i){Inbox inbox;auto old=inbox.submit([](int){return true;});std::thread t([&]{old->stop();});inbox.poll();t.join();auto final=inbox.poll();auto replacement=inbox.submit([](int){return true;});old->stop();stopSafe &= !final.session && replacement && inbox.poll().session==replacement && !replacement->stopped();}
    CHECK(stopSafe);
    std::cout<<checks-failed<<'/'<<checks<<" checks; 512 competing attaches, 1000 close races, 1000 stop races\n";return failed!=0;
}
