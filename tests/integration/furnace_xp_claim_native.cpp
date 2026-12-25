#include "world/crafting/Furnace_Experience.h"
#include "world/blocks/Container_Session.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <limits>
using B=Block_Types;using E=Block_Entity_Type;
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
static int xp(const Dropped_Item_Manager& d){int n=0;for(const auto& i:d.get_items())n+=i.experience;return n;}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    auto f=Block_Entity::make(E::Furnace);
    f.slots[2]={B::Iron_Ingot,2};f.furnace_xp_hundredths=770;
    Inventory inv;inv.set_mode(Game_Mode::Survival);Container_Session ui;ui.open(f);
    Dropped_Item_Manager drops;
    ck(Furnace_Experience::claim(f,[](int,std::function<void()>&){return false;})==0&&f.furnace_xp_hundredths==770&&drops.size()==0,"admission failure retains earned XP");
    auto prepare=[&](int n,std::function<void()>& c){return drops.prepare_mob_rewards({8,8,8},{},n,c,true);};
    ui.click_slot(2,inv,nullptr,true);
    ck(f.slots[2].count==1&&ui.get_carried().count==1,"actual right click");
    ck(Furnace_Experience::claim(f,prepare)==7&&f.furnace_xp_hundredths==70&&xp(drops)==7,"whole rewards exactly once");
    ui.click_slot(2,inv,nullptr,false);
    ck(f.slots[2].count==1&&Furnace_Experience::claim(f,prepare)==0&&xp(drops)==7,"blocked cursor and fractional remainder");
    ck(ui.close(inv),"cursor returns");
    f.slots[2]={B::Iron_Ingot,5};f.furnace_xp_hundredths+=280;
    ui.open(f);ui.quick_move(2,inv);
    ck(f.slots[2].is_empty()&&Furnace_Experience::claim(f,prepare)==3&&f.furnace_xp_hundredths==50&&xp(drops)==10,"actual shift and exact fractions");
    ck(Furnace_Experience::claim(f,prepare)==0&&xp(drops)==10,"no duplicate");
    std::function<void()> commit;
    ck(drops.prepare_player_drops({7,7,7},B::Furnace,true,0,{},commit,false,500)&&xp(drops)==10,"mining stages XP before world mutation");
    commit();commit();ck(xp(drops)==15,"committed break payout idempotent");
    auto huge=Block_Entity::make(E::Furnace);huge.furnace_xp_hundredths=std::numeric_limits<uint32_t>::max();
    Dropped_Item_Manager compact;
    ck(Furnace_Experience::claim(huge,[&](int n,std::function<void()>& c){return compact.prepare_mob_rewards({8,8,8},{},n,c,true);})==42949672&&huge.furnace_xp_hundredths==95&&compact.size()<=64&&xp(compact)==42949672,"bounded large batch no loss");
    std::stringstream buf;compact.save(buf);Dropped_Item_Manager reload;
    ck(bool(buf)&&reload.load(buf)&&xp(reload)==42949672&&reload.size()==compact.size(),"large orbital credit save/load");
    std::cout<<"PASS real cursor/right and shift click, failure, whole XP with remainder, idempotent mining, bounded maximum credit and drop codec.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
