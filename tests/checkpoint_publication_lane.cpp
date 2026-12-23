#include "world/storage/Checkpoint_Publication_Lane.h"
#include <cassert>
#include <latch>
#include <memory>
#include <iostream>
int main(){
    Checkpoint_Publication_Lane lane;
    assert(!lane.available()&&lane.start()&&lane.available());
    std::thread::id worker;
    for(int i=0;i<100;++i){
        auto f=lane.submit([&,value=std::make_unique<int>(i)]{
            if(*value==0)worker=std::this_thread::get_id();
            assert(worker==std::this_thread::get_id()&&worker!=std::thread::id{});
            return true;
        });
        assert(f.get());
    }
    try{lane.submit([]()->bool{throw std::runtime_error("failure");}).get();assert(false);}
    catch(const std::runtime_error&){}
    assert(lane.submit([]{return true;}).get());
    std::latch began(1),resume(1);
    auto first=lane.submit([&]{began.count_down();resume.wait();return true;});began.wait();
    auto next=lane.submit([]{return true;});
    try{lane.submit([]{return false;});assert(false);}catch(const std::logic_error&){}
    resume.count_down();
    lane.stop();assert(first.get()&&next.get()&&!lane.available());
    assert(lane.start()&&lane.submit([]{return true;}).get());lane.stop();
    std::cout<<"persistent same thread 100 jobs, exception/retry, bounded queue, stop drains, restart PASS\n";
}
