#include "world/blocks/Cake_Rules.h"
#include "world/blocks/Block_Shapes.h"
#include <array>
#include <cassert>

Block_Registry::Block_Registry()=default;
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types)const {static const Block_Properties p{};return p;}

int main(){
    using namespace Cake_Rules;
    std::array<Item_Stack,9> grid{{
        {B::Milk_Bucket,1},{B::Milk_Bucket,1},{B::Milk_Bucket,1},
        {B::Sugar,3},{B::Egg,1},{B::Sugar,1},
        {B::Wheat,1},{B::Wheat,1},{B::Wheat,1}}};
    assert(valid_grid(B::Cake,grid));
    grid[0].count=2;assert(!valid_grid(B::Cake,grid));grid[0].count=1;
    pay_grid(B::Cake,grid);
    for(unsigned i=0;i<3;++i)assert(grid[i].type==B::Iron_Bucket&&grid[i].count==1);
    assert(grid[3].type==B::Sugar&&grid[3].count==2);
    for(unsigned i=4;i<9;++i)assert(grid[i].is_empty());
    assert(!valid_grid(B::Cake,grid));
    auto ordinary=grid;ordinary[0]={B::Milk_Bucket,1};pay_grid(B::Bread,ordinary);
    assert(ordinary[0].is_empty()); // no change to existing crafting

    uint8_t state=0;bool allows=false;int attempts=0,nutrition=0;B cell=B::Cake;
    auto commit=[&](B type,uint8_t meta){++attempts;if(!allows)return false;state=meta;cell=type;return true;};
    auto feed=[&](int food,float saturation){assert(food==2&&saturation==.4f);nutrition+=food;};
    assert(!slice(state,false,commit,feed)&&attempts==0);
    assert(!slice(state,true,commit,feed)&&state==0&&nutrition==0);
    allows=true;
    for(uint8_t n=0;n<slices;++n){
        Shape_Box boxes[16];
        assert(shape_boxes(Block_Shape::Cake,state,boxes)==1);
        assert(boxes[0].lo.x==float(1+2*n)/16.f&&boxes[0].hi.y==.5f);
        assert(boxes[0].lo.x<boxes[0].hi.x);
        assert(slice(state,true,commit,feed));
        assert(nutrition==int(n+1)*2);
        if(n+1<slices)assert(state==n+1&&cell==B::Cake);
    }
    assert(cell==B::Air&&state==0&&nutrition==14);
    assert(!slice(255,true,commit,feed)&&attempts==8);
}
