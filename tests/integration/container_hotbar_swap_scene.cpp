#include "world/blocks/Container_Session.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using E=Block_Entity_Type;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void put(Inventory& i,size_t panel,Item_Stack item){i.set_carried_stack(std::move(item));i.click_panel_slot(panel);ck(!i.has_carried_stack(),"seed slot");}
static Item_Stack pick(){Item_Stack s{B(92),1};s.damage=13;s.enchant_efficiency=3;s.custom_name="Chest pick";return s;}
static void native(){
    Inventory i;i.set_mode(Game_Mode::Survival);Container_Session ui;
    auto chest=Block_Entity::make(E::Chest),paired=Block_Entity::make(E::Chest);ui.open(chest);chest.slots[0]=pick();paired.slots[0]={B::Sand,2};
    put(i,27,{B::Stone,9});put(i,28,{B::Gold_Ingot,5});put(i,29,{B::Iron_Helmet,1});put(i,0,{B::Dirt,4});
    ck(ui.swap_hotbar(0,i,0,&paired)&&chest.slots[0].type==B::Stone&&i.get_hotbar_slot(0).damage==13&&i.get_hotbar_slot(0).custom_name=="Chest pick","own chest exact");
    ck(ui.swap_hotbar(chest.slots.size(),i,1,&paired)&&paired.slots[0].type==B::Gold_Ingot&&i.get_hotbar_slot(1).type==B::Sand,"paired chest");
    ck(ui.swap_hotbar(chest.slots.size()+paired.slots.size(),i,2,&paired)&&i.get_panel_slot(0).type==B::Iron_Helmet&&i.get_hotbar_slot(2).type==B::Dirt,"player half");
    ui.click_slot(0,i,&paired);ck(ui.has_carried()&&!ui.swap_hotbar(chest.slots.size(),i,1,&paired),"container cursor occupied");ck(ui.close(i),"close");
    {
        Inventory j;j.set_mode(Game_Mode::Survival);auto e=Block_Entity::make(E::Furnace);ui.open(e);
        put(j,27,{B::Stone,7});put(j,28,{B::Coal,4});put(j,29,{B::Iron_Bucket,2});e.slots[2]={B::Iron_Ingot,2};
        ck(!ui.swap_hotbar(1,j,0)&&e.slots[1].is_empty(),"invalid fuel");
        ck(ui.swap_hotbar(1,j,1)&&e.slots[1].type==B::Coal&&e.slots[1].count==4,"valid fuel");
        ck(!ui.swap_hotbar(1,j,2),"stacked bucket rejected");
        ck(!ui.swap_hotbar(2,j,0)&&e.slots[2].count==2,"output cannot be filled");
        ck(ui.swap_hotbar(2,j,3)&&j.get_hotbar_slot(3).type==B::Iron_Ingot&&e.slots[2].is_empty(),"real output extraction");ck(ui.close(j),"close");
    }
    {
        Inventory j;j.set_mode(Game_Mode::Survival);auto e=Block_Entity::make(E::Enchanting_Table);ui.open(e);
        put(j,27,{B::Book,2});put(j,28,pick());put(j,29,{B::Lapis_Lazuli,4});
        ck(!ui.swap_hotbar(0,j,0),"stacked book rejected");ck(ui.swap_hotbar(0,j,1)&&e.slots[0].damage==13,"valid enchant tool");
        ck(!ui.swap_hotbar(1,j,0)&&ui.swap_hotbar(1,j,2),"lapis only");ck(ui.close(j),"close");
    }
    {
        Inventory j;j.set_mode(Game_Mode::Survival);auto e=Block_Entity::make(E::Infusion_Station);ui.open(e);
        put(j,27,{B::Water_Flask,2});put(j,28,{B::Water_Flask,1});
        ck(!ui.swap_hotbar(Block_Entity_Slots::infusion_vessels[0],j,0),"stacked vessel rejected");
        ck(ui.swap_hotbar(Block_Entity_Slots::infusion_vessels[0],j,1),"single vessel");ck(ui.close(j),"close");
    }
    {
        Inventory j;j.set_mode(Game_Mode::Survival);auto e=Block_Entity::make(E::Copper_Assembler);e.assembler_mask=1;ui.open(e);put(j,27,{B::Stone,1});
        ck(!ui.swap_hotbar(0,j,0)&&ui.swap_hotbar(1,j,0),"disabled assembler slot");ck(ui.close(j),"close");
        auto coffer=Block_Entity::make(E::Rift_Coffer);ui.open(coffer);put(j,27,{B::Rift_Coffer,1});ck(!ui.swap_hotbar(0,j,0),"nested coffer rejected");ck(ui.close(j),"close");
        auto workbench=Block_Entity::make(E::Crafting_Table);ui.open(workbench);
        ck(!ui.swap_hotbar(Container_Session::k_output_slot,j,0),"computed output excluded");ck(ui.close(j),"close");
    }
    std::cout<<"PASS real paired, player, cursor, fuel, real furnace output, enchanting, infusion, assembler, coffer and computed-output controls.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];if(mode=="native"){native();return 0;}
    const bool furnace=mode.ends_with("furnace");World_File f(root/"world.json");World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();const auto be=root/("block_entities_"+key+".json");const glm::ivec3 pos{16,7,13};
    if(mode.starts_with("verify")){
        Block_Entity_Map map;ck(Block_Entity_Store::load(be,map),"container checkpoint");auto it=map.find(pos);ck(it!=map.end(),"container owner");const auto& e=it->second;
        std::ifstream in(root/"inventory.txt");ck(bool(in),"inventory");Inventory i;i.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));
        if(furnace){
            ck(e.type==E::Furnace&&e.slots[2].is_empty()&&e.furnace_xp_hundredths==0,"output and XP claim");
            ck(i.get_hotbar_slot(1).type==B::Iron_Ingot&&i.get_hotbar_slot(1).count==2,"output in chosen hotbar");
            ck(i.get_hotbar_slot(2).type==B::Stone&&i.get_hotbar_slot(2).count==1,"occupied output key blocked");
            ck(e.slots[1].type==B::Coal&&((e.slots[1].count==3&&e.burn_time_left>0.f)||(e.slots[1].count==4&&e.burn_time_left==0.f))&&i.get_hotbar_slot(0).is_empty(),"fuel transferred with only ordinary ignition debit");
            int xp=i.total_xp();std::ifstream dropfile(root/"dropped_items_superflat.txt");if(dropfile){Dropped_Item_Manager d;ck(d.load(dropfile),"XP drops");for(const auto&a:d.get_items())xp+=a.experience;}
            ck(xp==2,"exact furnace XP");std::cout<<"PASS actual furnace number keys, output XP "<<xp<<".\n";
        }else{
            ck(e.type==E::Chest&&e.slots[0].type==B::Stone&&e.slots[0].count==9&&e.slots[1].type==B::Dirt&&e.slots[1].count==6,"chest swapped contents");
            ck(i.get_hotbar_slot(0).type==B::Bread&&i.get_hotbar_slot(0).count==4&&i.get_hotbar_slot(1).type==B(92)&&i.get_hotbar_slot(1).damage==13&&i.get_hotbar_slot(1).custom_name=="Chest pick","exact personal items");
            ck(i.get_panel_slot(0).type==B::Iron_Helmet&&i.get_hotbar_slot(2).type==B::Gold_Ingot&&i.get_hotbar_slot(2).count==3,"player bag swap");
            std::cout<<"PASS actual chest, player slots and exact pick saved.\n";
        }return 0;
    }
    ck(mode.starts_with("seed")&&std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Container hotbar";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    grid.set(pos.x,pos.y,pos.z,furnace?B::Furnace:B::Chest);ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"floor");
    Inventory i;i.set_mode(Game_Mode::Survival);auto e=Block_Entity::make(furnace?E::Furnace:E::Chest);
    if(furnace){
        e.slots[0]={B::Iron_Ore,1};e.slots[2]={B::Iron_Ingot,2};e.furnace_xp_hundredths=200;put(i,27,{B::Coal,4});put(i,29,{B::Stone,1});
    }else{
        e.slots[0]={B::Bread,4};e.slots[1]=pick();put(i,27,{B::Stone,9});put(i,28,{B::Dirt,6});put(i,29,{B::Iron_Helmet,1});put(i,0,{B::Gold_Ingot,3});
    }
    Block_Entity_Map map;map.emplace(pos,std::move(e));ck(Block_Entity_Store::save(be,map),"container seed");std::ofstream out(root/"inventory.txt");out<<i.serialize();ck(bool(out),"inventory");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
