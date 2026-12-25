#include "world/blocks/Container_Session.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
using B=Block_Types;
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
static B item(const std::string& name){auto t=static_cast<B>(Block_Registry::get_instance().get_block_id(name));ck(t!=B::Air,"registered item");return t;}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto white=item("White Bed");
    const std::array<const char*,15> colors={"Orange","Magenta","Light Blue","Yellow","Lime","Pink","Gray","Light Gray","Cyan","Purple","Blue","Brown","Green","Red","Black"};
    size_t hand=0,bench=0,negative=0;
    for(const auto* color:colors){
        const auto dye=item(std::string(color)+" Dye"),bed=item(std::string(color)+" Bed");
        for(int x=0;x<4;++x)for(int y=0;y<4;++y)if(x!=y){
            Inventory inv;inv.set_mode(Game_Mode::Survival);
            ck(inv.try_add_stack_exact({white,1})&&inv.try_add_stack_exact({dye,1}),"actual bag");
            std::array<B,4> grid{};grid[x]=white;grid[y]=dye;
            ck(inv.prepare_craft_grid(grid),"actual personal grid");
            ck(inv.peek_craft_output().type==bed&&inv.peek_craft_output().count==1,"actual 2x2 shapeless");
            inv.click_craft_output();
            ck(inv.get_carried_stack().type==bed&&inv.get_carried_stack().count==1,"exact color");
            for(int i=0;i<4;++i)ck(inv.get_craft_slot(i).is_empty(),"inputs debited");
            ck(inv.peek_craft_output().is_empty(),"no duplicate");
            ++hand;
        }
        for(int x=0;x<9;++x)for(int y=0;y<9;++y)if(x!=y){
            auto e=Block_Entity::make(Block_Entity_Type::Crafting_Table);e.slots[x]={white,1};e.slots[y]={dye,2};
            Inventory inv;inv.set_mode(Game_Mode::Survival);Container_Session session;session.open(e);
            ck(session.peek_crafting_output().type==bed&&session.peek_crafting_output().count==1,"actual 3x3 shapeless");
            session.click_slot(session.get_output_slot_index(),inv);
            ck(session.get_carried().type==bed&&session.get_carried().count==1&&e.slots[x].is_empty()&&e.slots[y].count==1,"debit only one dye and bed");
            ck(session.peek_crafting_output().type!=bed,"no duplicate bed; black dye retains its separate ink recipe");
            ++bench;
        }
        for(const auto* other:colors){
            auto e=Block_Entity::make(Block_Entity_Type::Crafting_Table);e.slots[0]={item(std::string(other)+" Bed"),1};e.slots[1]={dye,1};
            Container_Session session;session.open(e);ck(session.peek_crafting_output().is_empty(),"colored bed not redyed");
            ++negative;
        }
    }
    std::cout<<"PASS "<<hand<<" real personal placements, "<<bench<<" workbench placements, "<<negative<<" rejected recolor cases.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
