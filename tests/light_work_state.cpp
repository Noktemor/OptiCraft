#include "world/lighting/Light_Work_State.h"
#include "world/chunks/Resident_Sky_Edit_Queue.h"
#include <cassert>
#include <iostream>
int main(){
    Light_Work_State s;assert(s.stable()&&!s.sky_pending()&&!s.block_pending());
    for(unsigned i=0;i<11;++i){
        auto p=static_cast<Light_Work_State::Phase>(1u<<i);
        s.set(p,true);assert(!s.stable()&&s.mask==(1u<<i));
        assert(s.sky_pending()==(i<5)&&s.block_pending()==(i>=5));
        s.set(p,false);assert(s.stable());
    }
    s.set(Light_Work_State::SkySlice,true);
    s.set(Light_Work_State::BlockSeed,true);
    s.set(Light_Work_State::BlockFrontier,true);
    s.set(Light_Work_State::FluidQueue,true);
    assert(s.sky_pending()&&s.block_pending());
    s.set(Light_Work_State::SkySlice,false);
    s.set(Light_Work_State::BlockSeed,false);
    assert(!s.sky_pending()&&s.block_pending()&&!s.stable());
    s.set(Light_Work_State::BlockFrontier,false);assert(!s.stable());
    s.set(Light_Work_State::FluidQueue,false);assert(s.stable());
    Resident_Sky_Edit_Queue edits;
    edits.enqueue(-1,2,31);
    edits.set_column_resident(-1,0,false);
    assert(!edits.empty()&&edits.active_empty()&&edits.has_dormant());
    s.set(Light_Work_State::SkyDormant,edits.has_dormant());
    assert(s.stable()&&s.has_dormant()&&!s.sky_pending());
    edits.set_column_resident(-1,0,true);
    assert(!edits.active_empty()&&!edits.has_dormant());
    s.set(Light_Work_State::SkyDormant,edits.has_dormant());
    s.set(Light_Work_State::SkyEdits,!edits.active_empty());
    assert(!s.stable()&&s.sky_pending());
    assert(edits.pop_nearest(0,0,true).has_value());
    s.set(Light_Work_State::SkyEdits,!edits.active_empty());
    assert(s.stable()&&edits.empty());
    std::cout<<"all eleven live phases, dormant reactivation and cold compaction PASS\n";
}
