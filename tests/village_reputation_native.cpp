#include "mobs/village/Village_Reputation.h"
#include <sstream>
#include <cassert>
#include <iostream>
int main(){
 using V=Village::Reputation;
 V a,b;
 for(int i=0;i<100;++i)a.trade();
 assert(a.score()==25&&a.special_price(32,.05f)==-1);
 a.cured();a.cured();assert(a.score()==150&&a.special_price(32,.05f)==-7);
 a.hurt();assert(a.score()==125&&a.special_price(32,.05f)==-6);
 for(int i=0;i<4;++i)b.witnessed_death();
 assert(b.score()==-500&&b.special_price(12,.2f)==100);
 assert(a.special_price(20,.05f,0)==-12);
 b.last_share=-60;
 V neighbor;bool changed=neighbor.transfer_from(b,0,[](unsigned){return 0;});
 assert(changed&&neighbor.values[V::Major_Negative]==90&&neighbor.score()==-450);
 V cured;cured.cured();V other;
 // Always choose the first weighted band (minor positive), no major positive travels.
 assert(other.transfer_from(cured,0,[](unsigned){return 0;})&&other.values[V::Minor_Positive]==20&&other.values[V::Major_Positive]==0);
 a.step(1);a.step(1200);assert(a.score()==125);a.step(1201);assert(a.score()==142);
 std::ostringstream o;a.write(o,1);std::istringstream in(o.str().substr(2));uint64_t id=0;V decoded;
 assert(V::read(in,id,decoded)&&id==1&&decoded.values==a.values&&decoded.last_decay==1201);
 std::cout<<"PASS reputation caps, first-cure gratitude, decays, share and discounts\n";
}
