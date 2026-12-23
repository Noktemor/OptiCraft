#include "world/fluids/Liquid_Bucket.h"
#include "entities/player/Inventory.h"
#include "world/blocks/Block_Shapes.h"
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

    // Facing, shape half and water are independent bits. The old default
    // (meta 0) must still put the full slab/stair half on the floor.
    assert(Half_Block::placement(1,.75f)==0 && Half_Block::placement(-1,.25f)==Half_Block::upper_bit);
    assert(Half_Block::placement(0,.25f)==0 && Half_Block::placement(0,.75f)==Half_Block::upper_bit);
    Shape_Box normal[16], upper[16];
    for(const auto shape:{Block_Shape::Slab,Block_Shape::Stairs}){
        for(uint8_t facing=0;facing<4;++facing){
            for(uint8_t corner=0;corner<3;++corner)for(uint8_t side=0;side<2;++side){
                const uint8_t dry=facing|(corner<<2)|(side<<4);
                const int n=shape_boxes(shape,dry,normal);
                assert(n==shape_boxes(shape,dry|Half_Block::upper_bit|Waterlogged::bit,upper));
                for(int i=0;i<n;++i){
                    assert(normal[i].lo.x==upper[i].lo.x && normal[i].hi.x==upper[i].hi.x);
                    assert(normal[i].lo.z==upper[i].lo.z && normal[i].hi.z==upper[i].hi.z);
                    assert(upper[i].lo.y==1.f-normal[i].hi.y && upper[i].hi.y==1.f-normal[i].lo.y);
                }
            }
        }
    }
    for(uint8_t f=0;f<4;++f){
        const uint8_t u=f|Half_Block::upper_bit, side=(f+1)&3;
        assert(stairs_effective_meta(u,true,side,true,side)==u);
        assert(stairs_effective_meta(f,true,side|Half_Block::upper_bit,true,side|Half_Block::upper_bit)==f);
        assert(stairs_effective_meta(u,true,side|Half_Block::upper_bit|Waterlogged::bit,false,0)==(u|4|16));
        assert(stairs_effective_meta(u,true,side,true,side|Half_Block::upper_bit)==(u|8|16));
    }

    for(const auto shape:{Block_Shape::Slab,Block_Shape::Stairs,Block_Shape::Fence,Block_Shape::Wall,Block_Shape::Pane}){
      for(const uint8_t half:{uint8_t(0),Half_Block::upper_bit}){
        if(half&&!Half_Block::supported(shape))continue;
        const auto dry=uint8_t(2|half);
        const auto wet=pour(B::Water_Bucket,B::Stone,dry,false,shape);
        assert(wet&&wet->result==B::Iron_Bucket&&wet->cell==B::Stone&&wet->meta==Waterlogged::fill(dry));
        assert(Waterlogged::wet(shape,wet->meta)&&!Waterlogged::wet(Block_Shape::None,wet->meta));
        assert(!pour(B::Water_Bucket,wet->cell,wet->meta,false,shape));
        assert(!pour(B::Lava_Bucket,B::Stone,dry,false,shape));
        const auto dry_again=collect(wet->cell,wet->meta,shape);
        assert(dry_again&&dry_again->cell==B::Stone&&dry_again->result==B::Water_Bucket&&dry_again->meta==dry);
        const auto steam=pour(B::Water_Bucket,B::Stone,dry,true,shape);
        assert(steam&&steam->steam&&steam->meta==dry&&steam->cell==B::Stone);
        assert(dispenser(B::Water_Bucket,B::Stone,dry,false,shape)->meta==wet->meta);
        assert(dispenser(B::Iron_Bucket,B::Stone,wet->meta,false,shape)->meta==dry);
      }
    }
}
