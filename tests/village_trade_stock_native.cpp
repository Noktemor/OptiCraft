#include "mobs/village/Village_Trade_Stock.h"
#include <cassert>
#include <sstream>
#include <iomanip>
#include <iostream>
int main(){
    using namespace Village;
    Trade_Stock s;s.key=10;
    const auto p=Profession::Cleric;
    const auto o=offer_at(p,1,s.key);
    const unsigned cap=s.capacity(p,1);
    assert(o.cost_count==32&&cap==16);
    for(unsigned i=0;i<cap;++i)assert(s.consume(p,1));
    assert(!s.consume(p,1));
    assert(!s.tick(p,1,0,false)&&s.remaining(p,1)==0);
    assert(s.tick(p,15,0,true)&&s.restocks_today==1&&s.demand[1]==16&&s.price(1,o,64)==57);
    for(unsigned i=0;i<cap;++i)assert(s.consume(p,1));
    assert(!s.tick(p,135,0,true)&&s.remaining(p,1)==0);
    assert(s.tick(p,150,0,true)&&s.restocks_today==2&&s.demand[1]==32&&s.price(1,o,64)==64);
    assert(s.consume(p,1));
    assert(!s.tick(p,285,0,true)&&s.remaining(p,1)==cap-1);
    assert(!s.tick(p,300,1,false)&&s.remaining(p,1)==cap-1);
    assert(s.tick(p,300,1,true)&&s.restocks_today==1&&s.demand[1]==18&&s.price(1,o,64)==60);
    const auto xp=s.xp;
    assert(s.consume(p,1));s.xp=xp;
    assert(s.tick(p,915,1,true)&&s.restocks_today==0&&s.demand[1]==2&&s.remaining(p,1)==cap);
    assert(s.price(1,o,64)==35&&s.price(1,o,64,-100)==1);
    std::ostringstream enc;s.write(enc,7);std::istringstream in(enc.str().substr(2));uint64_t id;Trade_Stock again;
    assert(Trade_Stock::read(in,id,again)&&id==7&&again.valid(p)&&again.last_probe==915&&again.last_restock==915&&again.last_day==1&&again.demand==s.demand&&again.xp==xp);
    // Independent scalar reference across the typical ranges.
    unsigned comparisons=0;
    for(int base=1;base<=64;++base)for(int d=-128;d<=128;++d)for(int special:{-10,0,10})for(float m:{.05f,.2f}){
        Offer test{535,base,1122,1,12,1,m};
        int expected=std::clamp(base+std::max(0,int(std::floor(float(base*d)*m)))+special,1,64);
        assert(Trade_Stock::adjusted_price(test,d,special,64)==expected);++comparisons;
    }
    std::cout<<"PASS quota, strict 120s gap, day and inactivity catch-up, demand, durable state, "<<comparisons<<" price comparisons.\n";
}
