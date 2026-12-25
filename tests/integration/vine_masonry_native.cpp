#include "world/blocks/Container_Session.h"
#include "world/blocks/Stone_Masonry.h"
#include "world/blocks/Wall_Vine.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
struct Pair {B stone,green,out;};
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto vine=Wall_Vine::block;
    const std::array pairs{
        Pair{B::Cobblestone,vine,B::Mossy_Stone},
        Pair{B::Cobblestone,B::Moss,B::Mossy_Stone},
        Pair{Stone_Masonry::types[0],vine,Stone_Masonry::types[1]},
        Pair{Stone_Masonry::types[0],B::Moss,Stone_Masonry::types[1]}
    };
    size_t hand=0,bench=0;
    for(auto pair:pairs){
        for(int x=0;x<4;++x)for(int y=0;y<4;++y)if(x!=y){
            Inventory inv;inv.set_mode(Game_Mode::Survival);
            ck(inv.try_add_stack_exact({pair.stone,1})&&inv.try_add_stack_exact({pair.green,1}),"actual inventory");
            std::array<B,4> grid{};grid[x]=pair.stone;grid[y]=pair.green;
            ck(inv.prepare_craft_grid(grid),"actual personal grid");
            auto out=inv.peek_craft_output();
            ck(out.type==pair.out&&out.count==1,"exact shapeless 2x2");
            inv.click_craft_output();
            ck(inv.get_carried_stack().type==pair.out&&inv.get_carried_stack().count==1,"one crafted block");
            for(int i=0;i<4;++i)ck(inv.get_craft_slot(i).is_empty(),"every input consumed once");
            ck(inv.peek_craft_output().is_empty(),"cannot duplicate");
            ++hand;
        }
        for(int x=0;x<9;++x)for(int y=0;y<9;++y)if(x!=y){
            auto t=Block_Entity::make(Block_Entity_Type::Crafting_Table);
            t.slots[x]={pair.stone,2};t.slots[y]={pair.green,2};
            Inventory inv;inv.set_mode(Game_Mode::Survival);Container_Session session;
            session.open(t);
            ck(session.peek_crafting_output().type==pair.out&&session.peek_crafting_output().count==1,"exact shapeless 3x3");
            session.click_slot(session.get_output_slot_index(),inv);
            ck(session.get_carried().type==pair.out&&session.get_carried().count==1,"one produced");
            ck(t.slots[x].count==1&&t.slots[y].count==1,"one each debited");
            session.click_slot(session.get_output_slot_index(),inv);
            ck(session.get_carried().count==2&&t.slots[x].is_empty()&&t.slots[y].is_empty(),"two and empty");
            ck(session.peek_crafting_output().is_empty(),"cannot repeat");
            ++bench;
        }
    }
    auto t=Block_Entity::make(Block_Entity_Type::Crafting_Table);
    t.slots[1]={B::Cobblestone,1};t.slots[2]={B::Cave_Vine,1};
    Container_Session session;session.open(t);ck(session.peek_crafting_output().is_empty(),"cave vine is not the same item");
    t.slots[2]={B::Sky_Vine,1};ck(session.peek_crafting_output().is_empty(),"sky vine is not the same item");
    std::cout<<"PASS "<<hand<<" actual hand crafting placements, "<<bench<<" workbench placements (two consecutive crafts each), existing Moss remains usable and no duplicates.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
