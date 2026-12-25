#include "entities/player/Inventory.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <stdexcept>
#include <map>
using B=Block_Types;
static void ck(bool v,const char*m){if(!v)throw std::runtime_error(m);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    Inventory i;i.set_mode(Game_Mode::Survival);
    *i.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Diamond,3};
    i.swap_offhand();
    *i.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Book,2};
    Item_Stack boots{B::Iron_Boots,1};boots.damage=7;boots.custom_name="Death boots";
    ck(i.equip_armor_from(boots)&&boots.is_empty(),"real gear");
    ck(i.try_add_stack_exact({B::Coal,1}),"craft input");
    ck(i.prepare_craft_grid({B::Coal,B::Air,B::Air,B::Air}),"craft grid owns the coal");
    i.set_carried_stack({B::Apple,2});
    i.add_xp(42);const auto expected=std::min(100,i.xp_level()*7);
    Item_Stack cursor{B::Lapis_Lazuli,3};
    const auto before=i.serialize();
    const auto fail=i.drop_all_after_death(&cursor,{nullptr,[](void*,std::span<const Item_Stack>,int,std::function<void()>&){return false;}});
    ck(fail.retained&&i.serialize()==before&&i.total_xp()==42&&i.get_carried_stack().type==B::Apple&&cursor.count==3,"rejected reservation preserves all owners");
    Dropped_Item_Manager drops;
    const auto result=i.drop_all_after_death(&cursor,{&drops,[](void* owner,std::span<const Item_Stack> stacks,int xp,std::function<void()>& publish){
        return static_cast<Dropped_Item_Manager*>(owner)->prepare_mob_rewards({0,705,0},stacks,xp,publish);}});
    ck(!result.retained&&result.stacks==6&&result.xp==expected&&cursor.is_empty()&&i.total_xp()==0,"accepted exact transfer");
    ck(i.offhand().is_empty()&&i.get_carried_stack().is_empty()&&i.get_craft_slot(0).is_empty()&&i.get_selected_stack().is_empty(),"physical owner slots cleared");
    for(size_t a=0;a<i.k_armor_count;++a)ck(i.get_armor_slot(a).is_empty(),"armor clear");
    std::map<B,unsigned> quantities;int xp=0;bool exact_boots=false;
    for(const auto& item:drops.get_items()){
        if(item.experience){xp+=item.experience;continue;}
        quantities[item.stack.type]+=item.stack.count;
        exact_boots|=item.stack.type==B::Iron_Boots&&item.stack.damage==7&&item.stack.custom_name=="Death boots";
    }
    ck(xp==expected&&quantities[B::Diamond]==3&&quantities[B::Book]==2&&quantities[B::Apple]==2&&quantities[B::Coal]==1&&quantities[B::Lapis_Lazuli]==3&&quantities[B::Iron_Boots]==1&&exact_boots,"exact drop payload, gear metadata and XP");
    auto second=i.drop_all_after_death(&cursor,{});ck(!second.retained&&!second.stacks&&!second.xp,"repeated transaction cannot duplicate");
    std::cout<<"PASS complete player and container cursor ownership, rejection rollback, six stacks and "<<xp<<" XP, zero duplicate.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
