#include "entities/player/Inventory.h"
#include "world/enchanting/Enchant_Catalog.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using T=Inventory::Hotbar_Target;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void put(Inventory& i,size_t panel,Item_Stack item){i.set_carried_stack(std::move(item));i.click_panel_slot(panel);ck(!i.has_carried_stack(),"seed empty slot");}
static Item_Stack pick(){Item_Stack s{B(92),1};s.damage=7;s.enchant_efficiency=2;s.custom_name="Number key pick";return s;}
static void initial(Inventory& i){
    i.set_mode(Game_Mode::Survival);
    put(i,0,pick());put(i,1,{B::Gold_Ingot,4});
    put(i,27,{B::Stone,9});put(i,28,{B::Dirt,6});put(i,29,{B::Iron_Helmet,1});put(i,30,{B::Torch,8});
    i.set_carried_stack({B::Banded_Shield,1});i.click_offhand(false);ck(!i.has_carried_stack(),"offhand");
}
static void verify(const Inventory& i){
    const auto p=i.get_hotbar_slot(0);
    ck(p.type==B(92)&&p.count==1&&p.damage==7&&p.enchant_efficiency==2&&p.custom_name=="Number key pick","pick identity");
    ck(i.get_panel_slot(0).type==B::Stone&&i.get_panel_slot(0).count==9,"storage stone");
    ck(i.get_panel_slot(1).type==B::Dirt&&i.get_panel_slot(1).count==6,"storage dirt");
    ck(i.get_hotbar_slot(1).type==B::Gold_Ingot&&i.get_hotbar_slot(1).count==4,"hotbar gold");
    ck(i.get_armor_slot(0).type==B::Iron_Helmet&&i.get_hotbar_slot(2).is_empty(),"helmet equipped");
    ck(i.offhand().type==B::Torch&&i.offhand().count==8&&i.get_hotbar_slot(3).type==B::Banded_Shield,"offhand swapped");
    ck(i.get_selected_index()==0,"selected slot unchanged");
    std::cout<<"PASS exact pick/name/enchant and stack exchange, helmet, offhand, selected slot unchanged.\n";
}
static void native(){
    Inventory i;initial(i);
    ck(i.swap_hotbar(T::Panel,0,0)&&i.swap_hotbar(T::Panel,1,1),"panel exchanges");
    ck(i.swap_hotbar(T::Armor,0,2)&&i.swap_hotbar(T::Offhand,0,3),"equipment exchanges");verify(i);
    Inventory j;j.deserialize(i.serialize());verify(j);
    ck(!i.swap_hotbar(T::Panel,27,0)&&!i.swap_hotbar(T::Panel,99,0)&&!i.swap_hotbar(T::Panel,0,9),"same or invalid slot");
    ck(i.swap_hotbar(T::Panel,28,0)&&i.get_hotbar_slot(0).type==B::Gold_Ingot&&i.get_hotbar_slot(1).type==B(92),"two hotbar slots");
    i.set_carried_stack({B::Stick,1});ck(!i.swap_hotbar(T::Panel,0,1)&&i.get_carried_stack().type==B::Stick,"nonempty cursor prevents swap");i.set_carried_stack({});
    Inventory craft;craft.set_mode(Game_Mode::Survival);put(craft,27,{B::Sand,3});craft.set_carried_stack({B::Dirt,2});craft.click_craft_slot(0);
    ck(craft.swap_hotbar(T::Craft,0,0)&&craft.get_hotbar_slot(0).count==2&&craft.get_craft_slot(0).type==B::Sand&&craft.get_craft_slot(0).count==3,"craft grid exchange");
    Inventory armor;armor.set_mode(Game_Mode::Survival);Item_Stack locked{B::Iron_Helmet,1};Enchanting::commit_level(locked,Enchanting::Kind::Stone_Oath,1);
    armor.set_carried_stack(locked);armor.click_armor_slot(0);ck(armor.binding_armor_locked(0),"curse worn");
    ck(!armor.swap_hotbar(T::Armor,0,0)&&armor.get_armor_slot(0).type==B::Iron_Helmet,"binding prevents hotbar removal");
    put(armor,27,{B::Stone,4});ck(!armor.swap_hotbar(T::Armor,1,0)&&armor.get_hotbar_slot(0).count==4,"wrong armor item rejected");
    put(armor,28,{B::Sun_Halo,1});put(armor,29,{B::Sun_Halo,1});
    ck(armor.swap_hotbar(T::Amulet,0,1)&&armor.get_amulet_slot(0).type==B::Sun_Halo,"amulet exchange");
    ck(!armor.swap_hotbar(T::Amulet,1,2)&&armor.get_hotbar_slot(2).type==B::Sun_Halo,"duplicate amulet rejected");
    std::cout<<"PASS native all owned slot families, invalid/cursed/duplicate/cursor controls and reopen.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];
    if(mode=="native"){native();return 0;}
    if(mode=="verify"){std::ifstream in(root/"inventory.txt");ck(bool(in),"saved inventory");Inventory i;i.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));verify(i);return 0;}
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Inventory hotbar swap";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
    World_File f(root/"world.json");ck(f.save(s),"world");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"floor");
    Inventory i;initial(i);std::ofstream out(root/"inventory.txt");out<<i.serialize();ck(bool(out),"seed inventory");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
