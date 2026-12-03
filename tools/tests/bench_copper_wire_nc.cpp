#include "world/logic/Logic_Manager.h"
#include <chrono>
#include <cstdio>
#include <map>
#include <tuple>
#include <string_view>
using Key=std::tuple<int,int,int>;
int main(int argc,char** argv){
    const bool receivers=argc>1 && std::string_view(argv[1])=="receivers";
    std::map<Key,std::pair<Block_Types,uint8_t>> cells;
    Logic_Manager logic;
    for(int z=0;z<8;++z){
        cells[{-1,0,z}]={Block_Types::Lever_On,0}; logic.track({-1,0,z});
        for(int x=0;x<512;++x){cells[{x,0,z}]={Block_Types::Copper_Wire,0};logic.track({x,0,z});}
    }
    // Один отслеживаемый диод включает путь доставки NC для всей сети.
    if(receivers){cells[{511,0,8}]={Block_Types::Repeater,0};logic.track({511,0,8});}
    Logic_Manager::World_Access world{
        [&](int x,int y,int z){auto it=cells.find({x,y,z});return it==cells.end()?Block_Types::Air:it->second.first;},
        [&](int x,int y,int z){auto it=cells.find({x,y,z});return it==cells.end()?uint8_t(0):it->second.second;},
        [&](int x,int y,int z,Block_Types t,uint8_t m){cells[{x,y,z}]={t,m};},
        [](int,int,int){return true;}
    };
    for(int i=0;i<5;++i)logic.step(world);
    auto a=std::chrono::steady_clock::now();
    for(int i=0;i<100;++i){
        if(i%10==0)for(int z=0;z<8;++z)cells[{-1,0,z}].first=((i/10)%2)?Block_Types::Lever:Block_Types::Lever_On;
        logic.step(world);
    }
    auto b=std::chrono::steady_clock::now();
    std::printf("4096 wires / 100 steps, observers=%d: %.3f ms, %.3f ms/tick, powered at (0,0,0)=%d\n",
        receivers?1:0,
        std::chrono::duration<double,std::milli>(b-a).count(),
        std::chrono::duration<double,std::milli>(b-a).count()/100.0,
        logic.wire_signal({0,0,0}).value_or(-1));
}
