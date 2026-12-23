#include "world/chunks/Orgasm_Host_Memory_Sampler.h"
#include <cassert>
#include <chrono>
#include <atomic>
#include <iostream>
#include <thread>
using namespace std::chrono_literals;
int main(){
    using Clock=std::chrono::steady_clock;
    std::atomic<bool> entered=false,allow=false;
    std::atomic<unsigned> reads=0;
    uint64_t seen=0;
    const auto start=Clock::now();
    {
        Host_Memory_Sampler lane([&]{
            entered=true;
            while(!allow)std::this_thread::sleep_for(1ms);
            const auto n=++reads;
            return Host_Memory_Sampler::Sample{2ull*n,n};
        },1ms);
        auto limit=Clock::now()+2s;
        while(!entered&&Clock::now()<limit)std::this_thread::yield();
        assert(entered);
        // The reader remains blocked throughout owner polling. A contended
        // lock or future.get here would deadlock this test.
        for(unsigned i=0;i<100000;++i)assert(!lane.poll(seen));
        allow=true;
        unsigned count=0;
        limit=Clock::now()+2s;
        while(count<50&&Clock::now()<limit){
            if(auto s=lane.poll(seen)){
                assert(s->valid()&&s->total==2*s->available);
                ++count;
                const auto prior=seen;
                if(auto newer=lane.poll(seen)){assert(seen>prior&&newer->total==2*newer->available);}
            }
            std::this_thread::sleep_for(200us);
        }
        assert(count==50);
    }
    const auto delayed=Clock::now();
    {
        Host_Memory_Sampler lane([]{return Host_Memory_Sampler::Sample{1024,512};},10s);
        uint64_t seq=0;auto limit=Clock::now()+1s;
        while(!lane.poll(seq)&&Clock::now()<limit)std::this_thread::sleep_for(1ms);
        assert(seq!=0);
    }
    // Destruction interrupts the ten-second wait; it only waits for an active
    // reader to return at lifecycle shutdown, never in a streaming frame.
    assert(Clock::now()-delayed<1s);
    std::cout<<"100000 nonblocking polls during held reader, 50 coherent samples, interruptible 10s sleep, elapsed_ms="
        <<std::chrono::duration<double,std::milli>(Clock::now()-start).count()<<'\n';
}
