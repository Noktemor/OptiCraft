#include "world/portals/Fire_Charge.h"
#include "world/blocks/Container_Session.h"
#include "core/game/Hud_Item_Slot.h"
#include "utils/text/Localization.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto b=Fire_Charge::item;
    ck(get_block_props(b).is_item&&get_block_props(b).max_durability==0,"stackable consumable");
    ck(Localization::get().set_language("ru")&&make_hud_slot({b,1}).name=="Огненный заряд","ru");
    for(auto fuel:{B::Coal,B::Charcoal}){
        Inventory inv;inv.set_mode(Game_Mode::Survival);
        for(auto item:{fuel,B::Gunpowder,B::Cinder_Salt})ck(inv.try_add_stack_exact({item,1}),"actual bag");
        ck(inv.prepare_craft_grid({fuel,B::Gunpowder,B::Cinder_Salt,B::Air}),"craft grid");
        ck(inv.peek_craft_output().type==b&&inv.peek_craft_output().count==3,"three charges");
        inv.click_craft_output();
        ck(inv.get_carried_stack().type==b&&inv.get_carried_stack().count==3,"exact output after craft");
        for(int i=0;i<4;++i)ck(inv.get_craft_slot(i).is_empty(),"input consumed");
        ck(inv.peek_craft_output().is_empty(),"no repeat");
    }
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={b,3};
    int commits=0;
    ck(!inv.use_selected_after_commit(b,[]{return false;}),"failed ignition");
    ck(inv.get_selected_stack().count==3,"failed ignition preserves charges");
    for(int i=0;i<3;++i)ck(inv.use_selected_after_commit(b,[&]{++commits;return true;}),"success");
    ck(inv.get_selected_stack().is_empty()&&commits==3,"exactly three charges used");
    ck(!inv.use_selected_after_commit(b,[&]{++commits;return true;})&&commits==3,"empty stack cannot ignite");
    inv.set_mode(Game_Mode::Creative);
    ck(inv.use_selected_after_commit(b,[&]{++commits;return true;})&&commits==4,"creative no consumption");
    std::cout<<"PASS real personal crafting both fuel recipes and exact inventory owner transaction.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
