#include "world/blocks/Chest_Visual.h"
#include <cassert>
#include <initializer_list>

int main() {
    using namespace Chest_Visual;
    for (unsigned a=0; a<4; ++a) for (unsigned b=0; b<4; ++b)
        for (bool x : {false,true}) {
            const auto first=pair(uint8_t(a),a,x,false);
            const auto second=pair(uint8_t(b),a,x,true);
            assert(joined(first) && joined(second));
            assert(half(first)==0 && half(second)==1);
            assert(single(first)==a && single(second)==b);
            assert(facing(first)==facing(second));
            assert(along_x(facing(first))==x);
            if (along_x(a)==x) assert(facing(first)==a);
            assert(pair(second,facing(second),x,true)==second);
            assert(!joined(single(second)) && facing(single(second))==b);
        }
}
