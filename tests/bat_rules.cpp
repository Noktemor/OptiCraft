#include "mobs/Bat_Rules.h"
#include <cassert>
int main(){
    using namespace Bat_Rules;
    for(int roof=-255;roof<=63;++roof){
        assert(roof_at(hang_y(roof))==roof);
        assert(cave_spawn(roof,63,3,true,true));
        assert(may_hang(true,true,hang_y(roof),roof,25,0));
        assert(!may_hang(true,true,hang_y(roof),roof,16,0));
        assert(!may_hang(true,true,hang_y(roof),roof,25,.1f));
        assert(!may_hang(false,true,hang_y(roof),roof,25,0));
        assert(!may_hang(true,false,hang_y(roof),roof,25,0));
    }
    assert(!cave_spawn(64,63,0,true,true));
    assert(!cave_spawn(40,63,4,true,true));
    assert(!cave_spawn(40,63,0x10,true,true));
    assert(!cave_spawn(40,63,0,false,true));
    assert(!cave_spawn(40,63,0,true,false));
}
