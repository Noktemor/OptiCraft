#include "entities/player/Inventory.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void put(Inventory& i,size_t slot,Item_Stack item){i.set_carried_stack(std::move(item));i.click_panel_slot(slot);ck(!i.has_carried_stack(),"empty fixture target");}
static void initial(Inventory& i){
    i.set_mode(Game_Mode::Survival);
    put(i,0,{B::Stone,10});put(i,1,{B::Stone,12});put(i,2,{B::Stone,40});put(i,3,{B::Stone,64});
    Item_Stack named{B::Stone,7};named.custom_name="Named stone";put(i,4,named);
    put(i,5,{B::Gold_Ingot,4});put(i,6,{B::Gold_Ingot,8});
    put(i,27,{B::Stone,5});
}
static void verify(Inventory& i){
    for(size_t n:{0u,1u,2u})ck(i.get_panel_slot(n).is_empty(),"partial source removed");
    ck(i.get_panel_slot(3).type==B::Stone&&i.get_panel_slot(3).count==64,"full source retained first");
    ck(i.get_panel_slot(4).count==7&&i.get_panel_slot(4).custom_name=="Named stone","named not merged");
    ck(i.get_panel_slot(5).type==B::Gold_Ingot&&i.get_panel_slot(5).count==4&&i.get_panel_slot(6).count==8,"slow clicks normal");
    ck(i.get_panel_slot(9).type==B::Stone&&i.get_panel_slot(9).count==64,"collected placed chosen slot");
    ck(i.get_hotbar_slot(0).count==3,"hotbar remainder exact");
    ck(!i.has_carried_stack(),"cursor empty");
    std::cout<<"PASS 64 collected, partial sources first, 64 full untouched, named7 untouched, hotbar3, slow gold clicks normal\n";
}
static void native(){
    Inventory i;initial(i);
    i.click_panel_slot(0);ck(i.collect_matching_owned()==54&&i.get_carried_stack().count==64,"double click exact rate");
    ck(i.collect_matching_owned()==0,"full cannot take");
    i.click_panel_slot(9);verify(i);
    Inventory re;re.deserialize(i.serialize());verify(re);
    Inventory craft;craft.set_mode(Game_Mode::Survival);put(craft,0,{B::Dirt,3});put(craft,1,{B::Dirt,64});
    craft.set_carried_stack({B::Dirt,5});craft.click_craft_slot(0);
    craft.set_carried_stack({B::Dirt,2});craft.click_offhand(false);
    craft.click_panel_slot(0);ck(craft.collect_matching_owned()==61&&craft.get_carried_stack().count==64,"partial first including craft then full");
    ck(craft.get_craft_slot(0).is_empty()&&craft.get_panel_slot(1).count==8&&craft.offhand().count==2,"craft input and offhand exclusion");
    craft.set_carried_stack({B::Stone,1});ck(craft.collect_matching_owned()==0,"unmatched");
    craft.set_mode(Game_Mode::Creative);craft.set_carried_stack({B::Dirt,2});ck(craft.collect_matching_owned()==0,"creative gated");
    // Payload discrimination and bounded stack size with smaller item limits.
    Item_Stack cursor{B::Stone,1};cursor.custom_name="A";
    Item_Stack a{B::Stone,2};a.custom_name="A";Item_Stack b{B::Stone,3};b.custom_name="B";
    std::array<Item_Stack*,3> range{&a,&b,&cursor};
    ck(Item_Stack_Transfer::collect_matching(range,cursor)==2&&cursor.count==3&&a.is_empty()&&b.count==3,"exact payload and alias rejection");
    std::cout<<"PASS craft, full, offhand excluded, unmatched, creative, name and alias controls\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=fs::path(argv[2]);const std::string mode=argv[1];
    if(mode=="native"){native();return 0;}
    if(mode=="verify"){std::ifstream in(root/"inventory.txt");ck(bool(in),"saved inventory");Inventory i;i.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));verify(i);return 0;}
    ck(mode=="seed"&&fs::create_directories(root),"fresh");
    World_Settings s;s.name="Inventory Collect";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
    World_File f(root/"world.json");ck(f.save(s),"world");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"floor");
    Inventory i;initial(i);std::ofstream out(root/"inventory.txt");out<<i.serialize();ck(bool(out),"seed inventory");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
