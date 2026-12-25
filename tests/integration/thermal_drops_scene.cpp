#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include "world/blocks/Magma_Block.h"
#include "world/logic/Cauldron_Logic.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <chrono>
#include <stdexcept>
#include <map>
using B=Block_Types;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void add(Dropped_Item_Manager& drops,B b,int count,const char* name,V p,V vel={}){
    Item_Stack s{b,count};s.custom_name=name;drops.spawn(s,p,vel,0);
}
static int count(const Dropped_Item_Manager& drops,const char* name){
    int n=0;for(const auto& p:drops.get_items())if(p.stack.custom_name==name)n+=p.stack.count;return n;
}
static void verify(const Dropped_Item_Manager& drops,bool native){
    for(const char* name:{"Fire","Lava","Side fire","Falling lava","Lava bowl"})ck(count(drops,name)==0,name);
    for(const auto& [name,amount]:std::map<std::string,int>{{"Halo",1},{"Dry",4},{"Water",5},{"Magma",6},{"Wall shield",7}}){
        std::cout<<name<<" count="<<count(drops,name.c_str())<<'\n';ck(count(drops,name.c_str())==amount,name.c_str());
    }
    if(native)ck(count(drops,"Unloaded")==3,"unloaded protected");
    int xp=0;for(const auto&i:drops.get_items())xp+=i.experience;ck(xp==2,"XP separate");
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];World_File file(root/"world.json");
    if(mode=="verify"){
        std::ifstream in(root/"dropped_items_superflat.txt");Dropped_Item_Manager drops;ck(in&&drops.load(in),"drop save");
        verify(drops,false);std::cout<<"PASS ordinary thermal drops consumed, all protected and safe controls persisted.\n";return 0;
    }
    ck(std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Thermal drops";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=10;s.player_z=18.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Fire_Tick,false);ck(file.save(s),"world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    auto fire=[&](int x,int z){grid.set(x,6,z,B::Nether_Rock);grid.set(x,7,z,B::Fire);};
    auto pool=[&](int x,int z,B liquid,uint8_t meta=0){grid.set(x,7,z,liquid);grid.set_meta(x,7,z,meta);for(auto d:{glm::ivec2(1,0),{-1,0},{0,1},{0,-1}})grid.set(x+d.x,7,z+d.y,B::Stone);};
    fire(6,4);fire(6,13);pool(12,4,B::Lava);pool(15,4,B::Lava);pool(18,4,B::Lava,7);pool(23,4,B::Water);
    grid.set(29,6,4,Magma_Block::block);
    grid.set(10,7,12,Cauldron_Logic::block);grid.set_meta(10,7,12,Cauldron_Logic::lava_full);
    grid.set(6,7,8,B::Stone);fire(6,9);
    ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key),"floor and hazards");
    Dropped_Item_Manager drops;
    add(drops,B::Dirt,1,"Fire",{6.5f,7.2f,4.5f});
    add(drops,B::Stone,2,"Lava",{12.5f,7.2f,4.5f});
    add(drops,B::Stick,3,"Side fire",{5.4f,7.01f,13.5f},{8,0,0});
    add(drops,B::Sand,2,"Falling lava",{15.5f,8.75f,4.5f},{0,-6,0});
    add(drops,B::Dirt,2,"Lava bowl",{10.5f,7.3f,12.5f});
    add(drops,B::Sun_Halo,1,"Halo",{12.5f,7.2f,4.5f});
    add(drops,B::Stone,4,"Dry",{26.5f,7.2f,4.5f});
    add(drops,B::Stick,5,"Water",{23.5f,7.2f,4.5f});
    add(drops,B::Sand,6,"Magma",{29.5f,7.2f,4.5f});
    add(drops,B::Dirt,7,"Wall shield",{5.87f,7.01f,8.95f},{8,0,0});
    drops.spawn_experience({12.5f,7.2f,4.5f},2);
    if(mode=="seed"){
        std::ofstream out(root/"dropped_items_superflat.txt");drops.save(out);ck(bool(out),"seed drop owners");return 0;
    }
    add(drops,B::Stone,8,"Above thin lava",{18.5f,7.7f,4.5f});
    add(drops,B::Stone,1,"Thin lava contact",{18.5f,7.05f,4.5f});
    add(drops,B::Dirt,3,"Unloaded",{100000.5f,7,100000.5f});
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(file,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    drops.update(.05f,w,{16,10,18},1.8f,nullptr);
    ck(count(drops,"Fire")==0&&count(drops,"Lava")==0&&count(drops,"Lava bowl")==0,"immediate committed overlaps");
    ck(count(drops,"Above thin lava")==8,"no heat above thin flowing lava");
    ck(count(drops,"Thin lava contact")==0,"actual shallow lava contact");
    ck(count(drops,"Wall shield")==7,"rejected movement into fire does not destroy");
    for(int i=0;i<60;++i)drops.update(.05f,w,{16,10,18},1.8f,nullptr);
    ck(count(drops,"Above thin lava")==0,"gravity brings drop into actual shallow lava");
    verify(drops,true);
    add(drops,B::Stone,9,"Cached rest",{26.5f,7.01f,10.5f});
    for(int i=0;i<60;++i)drops.update(.05f,w,{16,10,18},1.8f,nullptr);
    ck(count(drops,"Cached rest")==9,"resting owner before block edit");
    ck(w.set_plant_block_world({26,7,10},B::Fire,0),"fire edit invalidates cached rest");
    drops.update(.05f,w,{16,10,18},1.8f,nullptr);
    ck(count(drops,"Cached rest")==0,"new fire destroys previously resting item");
    std::stringstream data;drops.save(data);Dropped_Item_Manager reopened;ck(reopened.load(data),"reopened");verify(reopened,true);
    std::cout<<"PASS native thermal contacts, swept movement, height, wall, immune, XP, unloaded and saved controls.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
