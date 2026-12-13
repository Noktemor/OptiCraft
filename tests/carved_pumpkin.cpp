#include "world/blocks/Gourd_Carving.h"
#include <cassert>
#include <string>
int main(){
    using namespace Gourd_Carving;
    static_assert(facing(1,0,0,1)==Block_Meta::facing_east);
    static_assert(facing(0,-1,1,0)==Block_Meta::facing_north);
    static_assert(facing(0,0,1,.1f)==Block_Meta::facing_west);
    static_assert(facing(0,0,0,-1)==Block_Meta::facing_south);
    static_assert(seed_count==4);
    std::string calls;
    bool allowed=false,have_drop=false;
    auto prepare=[&]{calls+='p';return have_drop;};
    auto edit=[&]{calls+='e';return allowed;};
    auto publish=[&]{calls+='d';};
    auto wear=[&]{calls+='w';};
    assert(!carve(true,prepare,edit,publish,wear)&&calls=="p");
    have_drop=true;calls.clear();
    assert(!carve(true,prepare,edit,publish,wear)&&calls=="pe");
    allowed=true;calls.clear();
    assert(carve(true,prepare,edit,publish,wear)&&calls=="pedw");
    calls.clear();
    assert(carve(false,prepare,edit,publish,wear)&&calls=="e");
}
