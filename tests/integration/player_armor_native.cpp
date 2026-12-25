#include "entities/player/Player_Model.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <stdexcept>
#include <map>
using B=Block_Types;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"registry");
    Inventory inventory;inventory.set_mode(Game_Mode::Survival);
    Item_Stack chest{B::Leather_Chestplate,1,3},legs{B::Iron_Leggings,1},boots{B::Gold_Boots,1},helmet{B::Iron_Helmet,1};
    chest.leather_color=0x01d83084;chest.custom_name="Test dye";
    for(auto* item:{&chest,&legs,&boots,&helmet})ck(inventory.equip_armor_from(*item)&&item->is_empty(),"worn piece");
    const auto before=inventory.serialize();
    Player_Model player;player.ensure_loaded();ck(player.is_loaded(),"model");
    player.sync_armor(inventory);player.update(.2f,{1,2,3},30,true);
    auto g=player.capture_frame({1,2,3},30,false,0xf0);
    auto v=player.capture_frame({1,2,3},30,true,0xf0);
    ck(g&&v,"published pose");
    unsigned actual=0;std::map<B,int> counts;
    for(size_t i=0;i<g->world.armor.size();++i){
        const auto& a=g->world.armor[i];const auto& b=v->vulkan_world.armor[i];
        ck(uint16_t(a.type)==b.type&&a.joint==b.joint&&a.leather_color==b.leather_color,"same captured material/joint in GL/VK");
        if(a.type==B::Air)continue;
        ++actual;counts[a.type]++;
        ck(a.joint>=0&&a.joint!=2,"no camera helmet or unbound piece");
        if(a.type==B::Leather_Chestplate)ck(a.leather_color==0x01d83084,"preserved color");
    }
    ck(actual==7&&counts[B::Leather_Chestplate]==3&&counts[B::Iron_Leggings]==2&&counts[B::Gold_Boots]==2,"seven fitted armor volumes");
    unsigned emitted=0;Mob::emit_vulkan_armor(v->vulkan_world,[&](auto&& piece){ck(piece.asset!=nullptr,"armor has immutable asset");++emitted;});
    ck(emitted==7&&inventory.serialize()==before,"actual Vulkan pieces and untouched inventory");
    inventory.click_armor_slot(1);player.sync_armor(inventory);
    auto clean=player.capture_frame({1,2,3},30,false);
    ck(clean&&std::count_if(clean->world.armor.begin(),clean->world.armor.end(),[](auto& a){return a.type==B::Leather_Chestplate;})==0,"remove chest visual only");
    ck(std::count_if(g->world.armor.begin(),g->world.armor.end(),[](auto& a){return a.type==B::Leather_Chestplate;})==3,"retained pose unchanged");
    std::cout<<"PASS seven fitted armor pieces, same GL/Vulkan color and bones, no helmet, immutable removal and inventory untouched.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
