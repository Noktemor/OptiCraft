#include "world/fluids/Liquid_Bucket.h"
#include "entities/player/Inventory.h"
#include <cassert>

Block_Registry::Block_Registry() = default;
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types) const {static const Block_Properties p{};return p;}

int main(){
    using namespace Liquid_Bucket;
    for(auto fluid:{B::Water,B::Lava}){
        const auto filled=full(fluid);
        assert(contents(filled)==fluid&&max_stack_for(filled)==1);
        auto take=collect(fluid,0);
        assert(take&&take->cell==B::Air&&take->result==filled&&!take->steam);
        for(uint8_t meta=1;meta<16;++meta)assert(!collect(fluid,meta));
        auto place=pour(filled,B::Air,0,false);
        assert(place&&place->cell==fluid&&place->result==B::Iron_Bucket&&!place->steam);
        assert(!pour(filled,B::Stone,0,false));
        assert(!pour(filled,B::Chest,0,false));
        assert(!pour(filled,fluid,0,false));
        assert(!pour(filled,fluid==B::Water?B::Lava:B::Water,1,false));
        assert(pour(filled,fluid,1,false)->cell==fluid);
    }
    const auto steam=pour(B::Water_Bucket,B::Air,0,true);
    assert(steam&&steam->steam&&steam->cell==B::Air&&steam->result==B::Iron_Bucket);
    assert(!pour(B::Lava_Bucket,B::Air,0,true)->steam);
    assert(!pour(B::Milk_Bucket,B::Air,0,false));
    assert(!collect(B::Air,0));
}
