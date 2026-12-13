#include "world/chunks/Gpu_Claim_Read_View.h"
#include <chrono>
#include <iostream>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <cstdint>

int main(){
    using View=OptiCraft::Gpu_Claim_Read_View;
    constexpr int N=16384,Q=200000;
    View view(71);
    std::unordered_map<View::Position,uint64_t,View::Position_Hash> owner;
    for(int i=0;i<N;++i){
        owner.emplace(View::Position{i,-i,i%41},uint64_t(i)+100);
        if(!view.grant(i,-i,i%41,uint64_t(i)+100,71))return 1;
    }
    volatile uint64_t sum=0;
    auto run=[&](auto fn){
        std::vector<double> out;
        for(int attempt=0;attempt<9;++attempt){
            auto a=std::chrono::steady_clock::now();
            uint64_t count=0;
            for(int j=0;j<Q;++j){
                const int i=int((uint32_t(j)*1664525u+1013904223u)%N);
                count+=fn(i);
            }
            auto b=std::chrono::steady_clock::now();
            sum=sum+count;
            out.push_back(double(std::chrono::duration_cast<std::chrono::nanoseconds>(b-a).count())/Q);
        }
        std::sort(out.begin(),out.end());return out[out.size()/2];
    };
    const double owner_ns=run([&](int i){auto it=owner.find({i,-i,i%41});return it!=owner.end() && it->second==uint64_t(i)+100;});
    const double view_ns=run([&](int i){return view.current(i,-i,i%41,uint64_t(i)+100,71);});
    std::cout<<"16K claims, 200K queries, 9 medians; owner_unlocked_ns="<<owner_ns
             <<" synchronized_view_ns="<<view_ns<<" checks="<<sum<<"\n";
}
