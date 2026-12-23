#include "entities/effects/Player_Burn.h"
#include "world/enchanting/Armor_Wards.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>
using namespace Player_Burn;

int main(){
    constexpr std::array<unsigned,5> fire{40,34,28,22,16},lava{80,68,56,44,32};
    for(int h:{1,4})for(int rank=0;rank<=4;++rank){
        State s;
        const auto expected=(h==1?fire:lava)[rank];
        assert(s.advance(h,rank).ignited);
        assert(s.remaining()==expected);
        for(int i=0;i<120;++i){
            const auto event=s.advance(h,rank);
            assert(!event.pulse&&!event.ignited&&!event.expired);
            assert(s.remaining()==expected);
        }
        for(unsigned i=1;i<=expected;++i){
            assert(s.remaining()==expected-i+1);
            s=State::unpack(s.pack()); // close/reopen at every phase
            const auto event=s.advance(0,rank);
            assert(event.pulse==(i%20==0));
            assert(event.expired==(i==expected));
        }
        assert(!s.pack()&&!s.advance(0,0).pulse);
    }
    State s;
    assert(!s.advance(2,-99).ignited);
    assert(duration(1,-99)==40&&duration(4,99)==32);
    assert(s.advance(1,0).ignited); // dominant source transitions
    assert(s.advance(4,0).ignited&&s.remaining()==80);
    for(int i=0;i<19;++i)assert(!s.advance(0,0).pulse);
    assert(s.remaining()==61&&s.until_pulse()==1);
    const auto fire_contact=s.advance(1,0);
    assert(!fire_contact.pulse&&!fire_contact.ignited&&s.remaining()==61&&s.until_pulse()==20);
    s.clear();
    assert(!s.remaining()&&!s.pack()&&!s.advance(0,0).pulse);
    for(uint32_t v=0;v<65536u;++v){
        const auto n=v>>5,p=v&31u;
        assert(State::unpack(v).pack()==(n&&n<=80&&p&&p<=20?v:0u));
    }
    assert(!State::unpack(UINT32_MAX).pack());
    // Original integer fire credit still used by both contact and lingering.
    Armor_Wards::Heat_Credit credit;
    assert(credit.apply(4,8)==3&&credit.credit()==7);
    assert(credit.apply(1,8)==1&&credit.credit()==15);
    assert(credit.apply(1,8)==1&&credit.credit()==23);
    assert(credit.apply(1,8)==0&&credit.credit()==6);
    std::cout<<"PASS afterburn fire/lava all 5 ranks, bounded tick and pulse count, source handoff, exact reopen each tick, cap/malformed and unchanged HP credit\n";
}
