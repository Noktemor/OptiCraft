#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Bristle_Ward.h"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <limits>

int main(){
    using namespace Bristle_Ward;
    unsigned picks=0;
    for(int a=-1;a<=4;++a)for(int b=-1;b<=4;++b)
      for(int c=-1;c<=4;++c)for(int d=-1;d<=4;++d){
        std::array raw{a,b,c,d};
        int rank=0;std::size_t slot=0;
        for(std::size_t i=0;i<raw.size();++i)
            if(raw[i]>rank&&raw[i]<=3){rank=raw[i];slot=i;}
        const auto r=strongest(raw);
        assert(bool(r)==bool(rank));
        if(r)assert(r->slot==slot&&r->rank==rank);
        ++picks;
      }
    unsigned arrivals=0;
    for(auto actor:{0u,1u,101u})for(bool alive:{false,true})
      for(int hp_after:{0,4,5,6})for(unsigned absorption_after:{0u,1u,2u}){
        assert(contact_accepted(actor,alive,5,hp_after,1,absorption_after)==
               (actor&&alive&&(hp_after<5||absorption_after<1u)));
        ++arrivals;
      }
    Gate gate;
    for(std::uint64_t tick=0;tick<2000;++tick){
        assert(gate.ready(tick)==(tick%20==0));
        if(gate.ready(tick)){
            assert(gate.ready(tick)); // eligibility/failed transaction doesn't charge
            gate.commit(tick);
            assert(!gate.ready(tick)); // same-tick extra arrival cannot double fire
        }
    }
    gate.reset();const auto hi=std::numeric_limits<std::uint64_t>::max();
    assert(gate.ready(hi-19));gate.commit(hi-19);assert(!gate.ready(hi)&&!gate.ready(0));
    gate.reset();gate.commit(hi-20);assert(gate.ready(hi));
    std::cout<<"PASS "<<picks<<" slot/rank choices, "<<arrivals<<" source/HP states, 2000 recovery ticks and no wrap replay\n";
}
