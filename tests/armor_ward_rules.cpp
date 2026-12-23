#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Armor_Wards.h"
#include <cassert>
#include <climits>
#include <iostream>
using namespace Armor_Wards;
static_assert(cap_epf(-1)==0&&cap_epf(64)==20&&epf_per_rank*max_rank==8);
static_assert(mitigate_round_up(INT_MAX,0)==INT_MAX&&mitigate_round_up(INT_MAX,20)==429496730);
static_assert(mitigate_round_up(0,20)==0&&mitigate_round_up(7,8)==5&&mitigate_round_up(12,20)==3);
static_assert(mitigate_projectile_round_up(5,0,20)==1);
static_assert(mitigate_projectile_round_up(25,20,20)==1);
static_assert(mitigate_projectile_round_up(25,15,10)==6);
static_assert(mitigate_projectile_round_up(INT_MAX,0,0)==INT_MAX);
int main(){
    int cases=0;
    for(int epf=-2;epf<=25;++epf){
        Heat_Credit h;int damage=0,raw=0;
        for(int tick=0;tick<125;++tick){
            const int n=tick%9==0?4:1;
            raw+=n;damage+=h.apply(n,epf);
            assert(damage==raw-raw*cap_epf(epf)/denominator);
            assert(h.credit()==unsigned(raw*cap_epf(epf)%denominator));
            assert(h.apply(0,epf)==0);
            ++cases;
        }
    }
    Heat_Credit a;
    assert(a.apply(1,8)==1&&a.apply(1,8)==1&&a.apply(1,8)==1&&a.apply(1,8)==0);
    assert(a.apply(1,0)==1); // a nonward hit cannot cash out leftover prevented damage
    a.reset();assert(a.credit()==0&&a.apply(1,8)==1);
    std::cout<<"PASS "<<cases<<" heat/cap/rounding cases; no unchanged-source reduction\n";
}
