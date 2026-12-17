#include "world/lighting/Local_Block_Light_Cache.h"
#include <chrono>
#include <iostream>
#include <random>
using namespace Local_Block_Light_Cache;
int main(){
    std::array<uint16_t,count> ids{};Levels levels{},out{};
    const std::array<bool,3> t{true,false,true};const std::array<uint8_t,3> e{0,0,15};
    const std::array<uint16_t,3> palette{0,1,2};std::mt19937 rng(47);uint64_t checksum=0;
    using Clock=std::chrono::steady_clock;
    for(int mode=0;mode<4;++mode){
        ids.fill(0);
        if(mode==0)ids[count/2+16*32+16]=2;
        if(mode==1){for(auto& id:ids)if(rng()%9==0)id=1;for(int i=0;i<16;++i)ids[rng()%count]=2;}
        if(mode==2)for(size_t i=0;i<32*32*8;++i)ids[i]=2;
        if(mode==3)ids.fill(2);
        solve(ids,t,e,levels);auto snapshot=encode_local({},palette,t,e,levels);Parts p;
        if(!snapshot||!split(*snapshot,p))return 1;
        std::array<double,51> cold{},warm{};
        for(size_t j=0;j<cold.size();++j){
            const auto start=Clock::now();solve(ids,t,e,levels);const auto end=Clock::now();
            cold[j]=std::chrono::duration<double,std::micro>(end-start).count();
            checksum+=levels[(j*997)%count];
            const auto start2=Clock::now();if(!restore_local(p,palette,t,e,out))return 1;const auto end2=Clock::now();
            warm[j]=std::chrono::duration<double,std::micro>(end2-start2).count();
            checksum+=out[(j*997)%count];if(out!=levels)return 1;
        }
        std::sort(cold.begin(),cold.end());std::sort(warm.begin(),warm.end());
        std::cout<<"mode="<<mode<<" bytes="<<snapshot->size()<<" cold_us="<<cold[25]<<" warm_us="<<warm[25]<<"\n";
    }
    std::cout<<"checksum="<<checksum<<'\n';
}
