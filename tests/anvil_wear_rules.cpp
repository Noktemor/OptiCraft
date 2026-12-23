// Exhaustive wear bucket and stable IDs: no random sampling noise.
#include "world/enchanting/Anvil_Wear.h"
#include <array>
#include <cassert>
#include <iostream>
#include <limits>

int main() {
    using B=Block_Types;
    constexpr auto chipped=B::Chipped_Anvil, damaged=B::Damaged_Anvil;
    constexpr std::array sequence{B::Anvil,chipped,damaged};
    static_assert(static_cast<Block_ID>(B::Anvil)==678);
    static_assert(static_cast<Block_ID>(chipped)==1257&&static_cast<Block_ID>(damaged)==1258);
    static_assert(Anvil_Wear::advanced(sequence[0])==sequence[1]);
    static_assert(Anvil_Wear::advanced(sequence[1])==sequence[2]);
    static_assert(Anvil_Wear::advanced(sequence[2])==B::Air);
    for(unsigned id=0;id<2048;++id){
        const bool recognized=id==678||id==1257||id==1258;
        assert(Anvil_Wear::is_anvil(static_cast<B>(id))==recognized);
        if(!recognized)assert(Anvil_Wear::advanced(static_cast<B>(id))==static_cast<B>(id));
    }
    unsigned count=0;
    for(unsigned roll=0;roll<=200;++roll){
        assert(Anvil_Wear::wears(roll)==(roll<12u));
        count+=roll<100&&Anvil_Wear::wears(roll);
    }
    assert(!Anvil_Wear::wears(std::numeric_limits<unsigned>::max())&&count==12);
    std::cout<<"PASS stable anvil IDs and 12/100 wear rolls\n";
}
