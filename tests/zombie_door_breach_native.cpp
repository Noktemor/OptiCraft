#include "entities/hostile/Zombie_Door_Breach.h"
#include <cassert>
#include <iostream>
using namespace Zombie_Door_Breach;
int main(){
    for(unsigned i=0;i<16;++i){assert(wooden(Block_Types(267+8*i)));assert(!wooden(Block_Types(268+8*i)));}
    assert(!wooden(Block_Types(430))&&!wooden(Block_Types(434))&&!wooden(Block_Types(438)));
    State s;Target a{{6,7,8},Block_Types(299),1},b{{7,7,8},Block_Types(299),1};
    for(int i=0;i<119;++i)assert(!s.advance(a,.05f));
    assert(s.advance(a,.05f));s.clear();
    for(int i=0;i<90;++i)assert(!s.advance(a,.05f));
    assert(!s.advance(std::nullopt,.05f));assert(!s.target&&s.elapsed==0);
    for(int i=0;i<90;++i)assert(!s.advance(a,.05f));
    assert(!s.advance(b,.05f));assert(s.elapsed<.1f);
    auto c=b;c.meta=3;
    for(int i=0;i<60;++i)assert(!s.advance(b,.05f));
    assert(!s.advance(c,.05f));assert(s.elapsed<.1f);
    std::cout<<"PASS 16 wood variants, metals/trapdoors excluded, exact six seconds, interrupted/changed target reset.\n";
}
