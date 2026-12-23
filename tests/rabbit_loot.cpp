#include "mobs/Rabbit_Loot.h"
#include "mobs/Sheep_Meat.h"
#include <array>
#include <cassert>
#include <cstddef>
#include <random>
#include <iostream>
using B=Block_Types;
int main(){
    std::mt19937 mt(1800);
    const auto rng=[&](int l,int h){return std::uniform_int_distribution<int>(l,h)(mt);};
    int calls=0;
    const auto baby=Rabbit_Loot::roll([&](int,int){++calls;return 1;},true,true,true,3);
    assert(!calls&&!baby.xp&&!baby.foot&&!baby.meat&&!baby.hide);
    int sheep_n=0;
    Sheep_Meat::publish(rng,true,true,3,B::White_Wool,[&](auto){++sheep_n;});assert(sheep_n==0);
    std::array<Item_Stack,2> sheep{};
    Sheep_Meat::publish([](int,int high){return high;},false,true,3,B::White_Wool,
        [&](auto item){sheep[sheep_n++]=item;});
    assert(sheep_n==2&&sheep[0].type==B::Cooked_Mutton&&sheep[0].count==5&&sheep[1].type==B::White_Wool&&sheep[1].count==1);
    sheep_n=0;
    Sheep_Meat::publish([](int low,int){return low;},false,false,3,B::Air,
        [&](auto item){sheep[sheep_n++]=item;});
    assert(sheep_n==1&&sheep[0].type==B::Raw_Mutton&&sheep[0].count==1);
    constexpr int N=100'000;
    for(int level=0;level<=3;++level){
        std::array<int,5> hides{},meat{};
        int feet=0, cooked=0;
        for(int i=0;i<N;++i){
            const auto r=Rabbit_Loot::roll(rng,false,(i%2)==0,true,level);
            assert(r.hide>=0&&r.hide<=1+level&&r.meat>=0&&r.meat<=1+level);
            assert(r.xp>=1&&r.xp<=3);
            ++hides[r.hide];++meat[r.meat];
            feet+=r.foot;cooked+=(r.flesh==B::Cooked_Rabbit);
        }
        assert(cooked==N/2&&std::abs(100.f*feet/N-(10+3*level))<.6f);
        if(level==0)for(auto pool:{hides,meat})assert(std::abs(pool[1]-N/2)<650);
        if(level==2)for(auto pool:{hides,meat}){
            assert(std::abs(pool[0]-N/8)<550&&std::abs(pool[3]-N/8)<550);
            assert(std::abs(pool[1]-3*N/8)<650&&std::abs(pool[2]-3*N/8)<650);
        }
    }
    for(int i=0;i<250;++i){
        const auto r=Rabbit_Loot::roll(rng,false,true,false,0);
        assert(!r.xp&&!r.foot&&r.flesh==B::Cooked_Rabbit);
    }
    int delivered=0;
    Rabbit_Loot::publish({2,1,1,3,B::Cooked_Rabbit},[&](B b,int n){
        const auto expect=std::array{B::Rabbit_Hide,B::Cooked_Rabbit,B::Rabbit_Foot};
        assert(b==expect[delivered]&&n==(delivered==0?2:1));++delivered;
    });
    assert(delivered==3);
    std::cout<<"PASS 400000 deterministic rolls, independent pools, cooked drop, baby and XP/foot attribution.\n";
}
