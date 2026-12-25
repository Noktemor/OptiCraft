#include "entities/hostile/Zombie_Fire_Contact.h"
#include "entities/effects/Player_Burn.h"
#include <cassert>
#include <iostream>
namespace Z=Zombie_Fire_Contact;
int main(){
    unsigned checks=0;
    for(int d=-1;d<=2;++d)for(unsigned mask=0;mask<16;++mask){
        unsigned n=0;for(unsigned i=0;i<100;++i){
            n+=Z::eligible(mask&1,mask&2,mask&4,mask&8,d,i);++checks;}
        assert(n==(mask==15?unsigned((d+1)*10):0));
    }
    assert(Z::landed(true,true,20,19,0,0,false));
    assert(Z::landed(true,true,20,20,2,1,false));
    assert(!Z::landed(true,true,20,20,0,0,false)&&!Z::landed(true,false,1,0,0,0,false)&&
           !Z::landed(true,true,20,19,0,0,true)&&!Z::landed(false,true,20,19,0,0,false));
    Player_Burn::State burn;assert(burn.ignite_strike(0)&&burn.remaining()==40);
    unsigned pulses=0;for(int i=1;i<=80;++i){
        if(i%5==0&&i<=40)burn.ignite_strike(0);
        burn=Player_Burn::State::unpack(burn.pack());
        pulses+=burn.advance(0,0).pulse;
    }
    assert(pulses==3&&!burn.remaining()); // repeated strikes never shift the original 20-tick pulse
    for(int r=0;r<=4;++r){burn.clear();burn.ignite_strike(r);assert(burn.remaining()==40u-6u*unsigned(r));}
    burn.advance(4,0);for(int i=0;i<8;++i)burn.advance(0,0);
    assert(!burn.ignite_strike(0)&&burn.remaining()==72&&burn.until_pulse()==12);
    std::cout<<"PASS "<<checks<<" deterministic cases, admitted HP/absorption, saved cadence, multiple strikes, heat ward.\n";
}
