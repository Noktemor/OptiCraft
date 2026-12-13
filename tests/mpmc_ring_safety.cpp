#include "utils/concurrency/Mpmc_Queue.h"
#include <array>
#include <atomic>
#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>
int main(){
    int pass=0,total=0;
    auto check=[&](bool b,const char* label){++total;pass+=b;std::cout<<(b?"PASS ":"FAIL ")<<label<<'\n';};
    for(size_t n:{0u,1u,3u,6u,127u}){
        bool rejected=false;try{Mpmc_Queue<std::unique_ptr<int>> q(n);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected,"reject invalid ring capacity");
    }
    constexpr unsigned producers=4,consumers=4,per=25000,N=producers*per;
    for(size_t capacity:{2u,64u,4096u}){
        Mpmc_Queue<std::unique_ptr<unsigned>> q(capacity);
        std::vector<std::atomic<unsigned>> seen(N);
        std::atomic<unsigned> received=0,done=0;std::atomic<bool> valid=true,timeout=false;
        std::vector<std::thread> threads;
        for(unsigned p=0;p<producers;++p)threads.emplace_back([&,p]{for(unsigned i=0;i<per;++i)q.push(std::make_unique<unsigned>(p*per+i));++done;});
        for(unsigned k=0;k<consumers;++k)threads.emplace_back([&]{
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
            while(received.load()<N){std::unique_ptr<unsigned> v;if(q.try_pop(v)){if(!v||*v>=N)valid=false;else ++seen[*v];++received;}
                else{if(std::chrono::steady_clock::now()>deadline){timeout=true;return;}std::this_thread::yield();}}
        });
        for(auto& t:threads)t.join();
        bool exact=valid&&!timeout&&received==N&&done==producers;for(auto& n:seen)exact&=n==1;
        check(exact,"4 producers/4 consumers: 100000 values exactly once");
        std::unique_ptr<unsigned> out;check(!q.try_pop(out),"ring drained");
        q.push(std::make_unique<unsigned>(42));q.clear();q.push(std::make_unique<unsigned>(43));
        check(q.try_pop(out)&&out&&*out==43&&!q.try_pop(out),"quiescent clear/reuse");
    }
    std::cout<<pass<<'/'<<total<<" checks\n";return pass!=total;
}
