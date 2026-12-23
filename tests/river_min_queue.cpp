#include "world/generation/River_Min_Queue.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <set>
#include <random>
int main(){
    uint64_t checks=0;
    for(int n:{1,63,64,65,4095,4096,4097,37249,65536,590000}){
        River_Detail::Index_Bitset_Min_Queue<true> a(n);
        River_Detail::Index_Bitset_Min_Queue<false> b(n);
        std::set<int> reference;
        std::mt19937 rng(42+n);
        auto push=[&](int x){a.push(x);b.push(x);reference.insert(x);};
        auto pop=[&]{assert(!reference.empty());int k=*reference.begin();assert(a.pop_min()==k&&b.pop_min()==k);reference.erase(reference.begin());++checks;};
        for(int i=0;i<100000;++i){
            if(reference.empty()||rng()%3!=0){int k=rng()%n;push(k);if(i%11==0)push(k);}
            else pop();
            assert(a.empty()==reference.empty()&&b.empty()==reference.empty());
        }
        while(!reference.empty())pop();
        for(int k=n-1;k>=0;--k)push(k);
        while(!reference.empty())pop();
        assert(a.empty()&&b.empty());
    }
    std::cout<<"QUEUE "<<checks<<" exact pops including sparse, duplicates, word seams and decreasing insertion PASS\n";
}
