#include "utils/concurrency/Render_Worker_Pool.h"
#include <atomic>
#include <barrier>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>
int main(int argc,char** argv){
    if(argc!=2)return 2;
    const std::string_view mode=argv[1];
    Render_Worker_Pool a(2),b(2);
    std::atomic<int> count=0;
    if(mode=="cycle") {
        a.parallel_for(1,1,[&](size_t){b.parallel_for(1,1,[&](size_t){a.parallel_for(16,1,[&](size_t){++count;});});});
        if(count!=16)return 1;
    } else if(mode=="opposed") {
        std::barrier sync(2);
        std::thread x([&]{a.parallel_for(1,1,[&](size_t){sync.arrive_and_wait();b.parallel_for(100,1,[&](size_t){++count;});});});
        std::thread y([&]{b.parallel_for(1,1,[&](size_t){sync.arrive_and_wait();a.parallel_for(100,1,[&](size_t){++count;});});});
        x.join();y.join();if(count!=200)return 1;
    } else if(mode=="exception") {
        bool caught=false;
        try{a.parallel_for(1,1,[&](size_t){b.parallel_for(1,1,[&](size_t){a.parallel_for(1,1,[](size_t){throw std::runtime_error("nested");});});});}
        catch(const std::runtime_error&){caught=true;}
        a.parallel_for(100,1,[&](size_t){++count;});b.parallel_for(100,1,[&](size_t){++count;});
        if(!caught||count!=200)return 1;
    } else return 2;
    std::cout<<"PASS "<<mode<<'\n';
}
