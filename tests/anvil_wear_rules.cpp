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
    for(unsigned distance=0;distance<100;++distance){
        const int expected=distance<2?0:std::min(int((distance-1)*2),40);
        assert(Anvil_Wear::impact_damage(distance)==expected);
        unsigned hits=0;
        for(unsigned roll=0;roll<100;++roll)hits+=Anvil_Wear::wears_on_landing(distance,roll);
        assert(hits==(distance?std::min(100u,(distance+1)*5):0u));
        assert(Anvil_Wear::helmet_damage(expected)==(expected*3+3)/4);
    }
    assert(Anvil_Wear::impact_damage(std::numeric_limits<unsigned>::max())==40);
    std::cout<<"PASS stable anvil IDs, 12/100 use wear rolls, bounded fall damage and 10000 landing wear cases\n";
}
