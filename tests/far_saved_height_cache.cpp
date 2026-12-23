#include "world/chunks/Orgasm_Far_Saved_Heights.h"
#include <cassert>
#include <iostream>
using namespace Chunk_Residency;
int main(){
    Far_Saved_Height_Cache cache;Far_Saved_Height_Stats stats;
    size_t actual=0;
    auto oracle=[](int x,int z){return 3*x-7*z+(x*z)%19;};
    auto query=[&](int x,int z){++actual;return oracle(x,z);};
    for(int n=0;n<24;++n){
        const int cx=n-15,cz=11-n*3;auto* c=cache.find_or_add(cx,cz);
        assert(c);
        // Partial first pass and reverse completion; no dependence on order.
        for(int z=0;z<32;z+=2)for(int x=0;x<32;x+=2)
            assert(c->get(x,z,query,stats)==oracle(cx*32+x,cz*32+z));
        for(int z=31;z>=0;--z)for(int x=31;x>=0;--x)
            assert(c->get(x,z,query,stats)==oracle(cx*32+x,cz*32+z));
        assert(cache.find_or_add(cx,cz)==c);
    }
    for(int n=23;n>=0;--n){
        int cx=n-15,cz=11-n*3;auto* c=cache.find_or_add(cx,cz);
        for(int z=0;z<32;++z)for(int x=0;x<32;++x)
            assert(c->get(x,z,query,stats)==oracle(cx*32+x,cz*32+z));
    }
    assert(!cache.find_or_add(123,456));
    assert(stats.queries==24*1024&&actual==stats.queries&&stats.reused==24*(1024+256));
    std::cout<<"FAR SAVED HEIGHT CACHE "<<actual<<" exact unique, "<<stats.reused<<" exact reused, capacity "<<sizeof(cache)<<" bytes PASS\n";
}
