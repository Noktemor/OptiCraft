#include "core/game/Chest_Lid_State.h"
#include <cassert>
#include <iostream>
using namespace Chest_Lid_State;
int main(){
    int one=0,two=0;
    Key a{{0,5,0},1,&one,Block_Types::Chest,Chest_Visual::pair(0,0,true,false)};
    Key b{{1,5,0},1,&two,Block_Types::Chest,Chest_Visual::pair(0,0,true,true)};
    const std::array<Key,2> pair{a,b},none{};
    auto present=[](const Key&){return true;};
    Track t;
    t.advance(1,0,5,pair,2,present);
    assert(t.count==2&&t.entries[0].now==0);
    for(uint64_t k=6;k<=10;++k){
        t.advance(1,0,k,pair,2,present);
        assert(t.count==2&&t.entries[0].now==t.entries[1].now);
        assert(eased(t.entries[0].before)<eased(t.entries[0].now));
    }
    assert(t.entries[0].now==travel_ticks);
    t.advance(1,0,11,none,0,present);
    assert(t.entries[0].before==travel_ticks&&t.entries[0].now<travel_ticks);
    t.advance(1,0,11,none,0,present);
    assert(t.entries[0].before==travel_ticks);
    t.advance(1,0,12,pair,2,present);
    assert(t.entries[0].now==travel_ticks);
    t.advance(1,0,17,none,0,present);
    assert(t.count==2&&t.entries[0].before>0&&t.entries[0].now==0);
    t.advance(1,0,18,none,0,present);
    assert(t.count==0);
    t.advance(1,0,19,pair,2,present);
    t.advance(1,0,20,none,0,[&](const Key& k){return k==a;});
    assert(t.count==0); // empty closing state culled, missing peer discarded
    t.advance(1,0,21,pair,2,present);
    t.advance(1,1,22,none,0,present);
    assert(t.count==0); // equal cell/identity never crosses dimensions
    t.advance(2,1,0,pair,2,present);
    t.advance(2,1,2,pair,2,present);
    t.advance(3,1,2,none,0,present);
    assert(t.count==0);
    for(int x=0;x<30;++x){
        auto q=pair;q[0].cell.x=x*2;q[1].cell.x=x*2+1;
        t.advance(3,1,3+x,q,2,present);assert(t.count<=4);
        for(const auto& k:q)assert(std::any_of(t.entries.begin(),t.entries.begin()+t.count,[&](const Entry& e){return e.key==k;}));
        for(size_t i=0;i<t.count;++i) {
            const auto& e=t.entries[i];
            assert(std::any_of(t.entries.begin(),t.entries.begin()+t.count,[&](const Entry& other) {
                return paired(e.key,other.key)&&e.before==other.before&&e.now==other.now;
            }));
        }
    }
    std::cout<<"PASS: chest animation phase, pair, fast reopen, dimension/unload and bounded tracking\n";
}
