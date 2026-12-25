#include "mobs/village/Village_System.h"
#include "mobs/village/Village_Offer_Value.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/Inventory_Codec.h"
#include <iostream>
#include <stdexcept>
#include <sstream>
using B=Block_Types;using P=Village::Profession;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static std::string resident(P p,uint64_t key){
    std::ostringstream s;s<<"VILLAGE_1 2\nR 1 16.5 705 14.5 "<<int(p)<<" 0 0 0 0 17 705 14 1 600 20 0\nT 1 M4 "<<key<<" 0 0 0 0 -2147483648 0";
    for(int n=0;n<20;++n)s<<" 0";s<<'\n';return s.str();
}
static void open(Village_System& v){
    std::string feedback;const glm::vec3 eye{16.5f,706,16.5f};
    ck(v.aim(eye,{0,0,-1},5)>=0&&v.interact(true,false,eye,{},true,feedback)&&v.trade_open(),"actual owner");
}
static int count(const Inventory& inv,B t){int n=0;for(size_t i=0;i<Inventory::k_panel_slot_count;++i){const auto s=inv.get_panel_slot(i);if(s.type==t)n+=s.count;}return n;}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    Village_System v;v.deserialize(resident(P::Archer,1));open(v);
    const auto listing=Village::offer_value(P::Archer,0,1);
    ck(listing.offer.cost==unsigned(B::Gravel)&&listing.offer.cost_count==10&&listing.extra_cost==B::Emerald&&listing.extra_count==1&&listing.output.type==B(1300)&&listing.output.count==10,"fletcher fixture");
    const auto token=v.trade_token();ck(v.select_trade(0)&&v.trade_token()!=token,"selected panel token");
    Inventory bag;bag.set_mode(Game_Mode::Survival);ck(bag.add_resource(B::Gravel,10),"gravel");
    ck(bag.prepare_trade_inputs(B::Gravel,B::Emerald)&&count(bag,B::Gravel)==0&&bag.get_craft_slot(0).count==10&&!bag.trade_inputs_ready(B::Gravel,10,B::Emerald,1),"selection moves physical inputs but does not buy");
    std::string feedback;Dropped_Item_Manager drops;
    auto before=bag.serialize();
    ck(!v.trade(0,bag,feedback,nullptr,nullptr,&drops,true,false)&&bag.serialize()==before&&v.trader()->stock.trades==0&&drops.size()==0,"missing second input no debit");
    ck(bag.add_resource(B::Emerald,1)&&bag.prepare_trade_inputs(B::Gravel,B::Emerald)&&bag.trade_inputs_ready(B::Gravel,10,B::Emerald,1),"refill both inputs");
    ck(v.trade(0,bag,feedback,nullptr,nullptr,&drops,true,false)&&bag.get_carried_stack().type==B(1300)&&bag.get_carried_stack().count==10&&count(bag,B(1300))==0&&bag.get_craft_slot(0).is_empty()&&bag.get_craft_slot(1).is_empty()&&v.trader()->stock.uses[0]==1&&drops.size()==1,"normal output goes to cursor only once");
    bag.drop_carried_into_inventory();ck(count(bag,B(1300))==10,"close returns cursor");
    ck(bag.add_resource(B::Gravel,10)&&bag.add_resource(B::Emerald,1)&&bag.prepare_trade_inputs(B::Gravel,B::Emerald),"more payment");
    bag.set_carried_stack({B::Stone,1});before=bag.serialize();
    ck(!v.trade(0,bag,feedback,nullptr,nullptr,&drops,true,false)&&bag.serialize()==before&&v.trader()->stock.uses[0]==1&&drops.size()==1,"occupied cursor refuses without loss");
    // A save while the panel owns both inputs and a cursor is fully durable.
    Inventory reload;reload.deserialize(before);ck(reload.get_craft_slot(0).count==10&&reload.get_craft_slot(1).count==1&&reload.get_carried_stack().type==B::Stone,"pending inputs and cursor saved");
    reload.drop_carried_into_inventory();ck(count(reload,B::Gravel)==10&&count(reload,B::Emerald)==1&&count(reload,B::Stone)==1&&count(reload,B(1300))==10,"close/reload returns each item once");
    reload.drop_carried_into_inventory();ck(count(reload,B::Gravel)==10&&count(reload,B::Emerald)==1,"second close cannot duplicate");
    // Manual reversed payment is valid, wrong named materials are not.
    Inventory manual;manual.set_mode(Game_Mode::Survival);
    manual.set_carried_stack({B::Emerald,1});manual.click_craft_slot(0);
    manual.set_carried_stack({B::Gravel,10});manual.click_craft_slot(1);
    ck(manual.trade_inputs_ready(B::Gravel,10,B::Emerald,1),"manual swapped payments matched");
    ck(v.trade(0,manual,feedback,nullptr,nullptr,&drops,true,true)&&count(manual,B(1300))==10&&manual.get_carried_stack().is_empty(),"shift output directly in bag");
    Inventory wrong;wrong.set_mode(Game_Mode::Survival);Item_Stack named{B::Gravel,10};named.custom_name="My gravel";
    wrong.set_carried_stack(named);wrong.click_craft_slot(0);wrong.set_carried_stack({B::Emerald,1});wrong.click_craft_slot(1);before=wrong.serialize();
    ck(!v.trade(0,wrong,feedback,nullptr,nullptr,&drops,true,false)&&wrong.serialize()==before,"custom material not silently destroyed");
    // Full destination and same-owner escrow retain all inputs.
    Inventory full;full.set_mode(Game_Mode::Survival);
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i)*full.get_panel_slot_mutable(i)={B::Stone,64};
    full.set_carried_stack({B::Gravel,10});full.click_craft_slot(0);full.set_carried_stack({B::Emerald,1});full.click_craft_slot(1);
    before=full.serialize();ck(!v.trade(0,full,feedback,nullptr,nullptr,&drops,true,true)&&full.serialize()==before,"full shift output no stock or debit");
    full.drop_carried_into_inventory();ck(full.get_craft_slot(0).count==10&&full.get_craft_slot(1).count==1,"full bag retains owned inputs");
    *full.get_panel_slot_mutable(0)={};*full.get_panel_slot_mutable(1)={};full.drop_carried_into_inventory();
    ck(count(full,B::Gravel)==10&&count(full,B::Emerald)==1&&full.get_craft_slot(0).is_empty()&&full.get_craft_slot(1).is_empty(),"space later safely returns inputs");
    Village_System bulk;bulk.deserialize(resident(P::Cleric,10));open(bulk);ck(bulk.select_trade(0),"select copper");
    Inventory many;many.set_mode(Game_Mode::Survival);ck(many.add_resource(B::Emerald,20)&&many.prepare_trade_inputs(B::Emerald,B::Air),"bulk selection");
    unsigned n=0;while(bulk.trade(0,many,feedback,nullptr,nullptr,nullptr,true,true)){++n;ck(n<=12,"stock cap");}
    many.drop_carried_into_inventory();
    ck(n==12&&count(many,B(156))==24&&count(many,B::Emerald)==8&&bulk.trader()->stock.level()==2,"12 actual bulk purchases exhaust stock");
    std::cout<<"PASS real selected/physical payment ownership, normal cursor, manual swapped inputs, full bag, reload, named protection and bulk stock.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
