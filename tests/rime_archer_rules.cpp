#include "entities/hostile/Rime_Archer.h"
#include <cassert>
#include <climits>
#include <iostream>

int main(){
    using namespace Rime_Archer;
    unsigned checked=0;
    for(unsigned flags=0;flags<16;++flags)for(int dy=-8;dy<=8;++dy){
        assert(habitat(flags&1,flags&2,flags&4,flags&8,97+dy,97)==(flags==15&&dy>=-1&&dy<=1));
        ++checked;
    }
    assert(!habitat(true,true,true,true,INT_MAX,INT_MIN));
    assert(!habitat(true,true,true,true,INT_MIN,INT_MAX));
    for(unsigned living=0;living<=8;++living)for(bool ready:{false,true}){
        assert(can_replace(living,ready)==(living<2&&ready));++checked;
    }
    for(unsigned flags=0;flags<16;++flags)for(int count:{0,1,2,64}){
        const bool hostile=flags&1,auto_src=flags&2,guard=flags&4,arrow=flags&8;
        assert(valid_source(Arrow_Mark::None,hostile,auto_src,guard,arrow,count));
        assert(valid_source(Arrow_Mark::Rime,hostile,auto_src,guard,arrow,count)==(flags==9&&count==1));
        assert(!valid_source(Arrow_Mark(199),hostile,auto_src,guard,arrow,count));
        checked+=3;
    }
    for(unsigned flags=0;flags<32;++flags){
        const bool player=flags&1,entity=flags&2,auto_src=flags&4,guard=flags&8,arrow=flags&16;
        assert(!direct_player_arrow(Arrow_Mark::None,player,entity,auto_src,guard,arrow));
        assert(direct_player_arrow(Arrow_Mark::Rime,player,entity,auto_src,guard,arrow)==(flags==19));
        checked+=2;
    }
    assert(slow_seconds==6.f);
    std::cout<<"Rime Archer spawn and transient arrow origin gates: "<<checked<<" checks PASS\n";
}
