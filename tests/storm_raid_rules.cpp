#include "mobs/Storm_Raid_Rules.h"
#include "mobs/Storm_Raid_State.h"
#include <cassert>
#include <iostream>
int main(){
    using namespace Storm_Raid;
    static_assert(warning_ticks==Storm_Raid_State::max_warning_ticks);
    static_assert(approach_radius<retreat_radius&&rider_count==2&&safe_spawn_distance>=4.5f);
    assert(picked(3256814577u,1,false));
    assert(!picked(3256814577u,1,true));
    assert(!picked(3256814577u,0,false));
    unsigned accepted=0;
    for(uint32_t i=0;i<65536;++i){accepted+=picked(i,1,false);assert(!picked(i,1,true));}
    assert(accepted==8192);
    assert(identity(140,1)==601295421441ull);
    assert(identity(0xffffffffu,0xffffffffull)==0xffffffffffffffffull);
    std::cout<<"storm raid: 65536 shape keys, 1/8 sampled filter only (not encounter rate), directed/zero rejected, valid checkpoint limit\n";
}
