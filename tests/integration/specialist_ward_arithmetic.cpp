// Independent arithmetic oracle, no game state or graphics.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Armor_Wards.h"
#include <cassert>
#include <climits>
#include <cstdint>
#include <iostream>
#include <random>

int main(){
    for(int epf=-20;epf<=80;++epf){
        const int bounded=epf<0?0:epf>20?20:epf;
        assert(Armor_Wards::cap_epf(epf)==bounded);
        for(const int raw:{-1,0,1,2,3,4,8,15,25,99,500,INT_MAX}){
            const int expected=raw<=0?0:int((std::int64_t(raw)*(25-bounded)+24)/25);
            assert(Armor_Wards::mitigate_round_up(raw,epf)==expected);
        }
        // Use constant equipment in each stream; erase the partial numerator
        // at explicit owner reset points. Skipped/zero damage never grants HP.
        Armor_Wards::Heat_Credit credit;
        std::mt19937 rng(173);
        std::int64_t raw_total=0,actual=0;
        for(int t=1;t<=2500;++t){
            const int raw=int(rng()%19);
            const int damage=credit.apply(raw,epf);
            assert(damage>=0&&damage<=raw);
            raw_total+=raw;actual+=damage;
            assert(actual==raw_total-(raw_total*bounded)/25);
        }
        credit.reset();
        assert(credit.apply(1,epf)==1);
        credit.reset();
        const int giant=credit.apply(INT_MAX,epf);
        assert(giant==INT_MAX-(std::int64_t(INT_MAX)*bounded)/25);
    }
    Armor_Wards::Heat_Credit credit;
    int result=0,lava=0;
    for(int i=0;i<25;++i)result+=credit.apply(1,8);
    credit.reset();
    for(int i=0;i<25;++i)lava+=credit.apply(4,8);
    assert(result==17&&lava==68);
    std::cout<<"PASS capped round-up arithmetic and 252500 fractional heat samples; IV: 25 raw fire -> 17; 100 raw lava -> 68.\n";
}
