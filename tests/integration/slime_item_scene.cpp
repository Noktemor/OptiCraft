#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
#include <map>
using B=Block_Types;using V=glm::vec3;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void seed(Dropped_Item_Manager& d){
    d.spawn({B::Iron_Ingot,2},{24.5f,12.f,8.5f},V(0));
    d.spawn({B::Gold_Ingot,3},{8.5f,12.f,8.5f},V(0));
    d.spawn({B::Stone,4},{16.f,12.f,8.5f},V(0));
    d.spawn_experience({24.5f,12.f,13.5f},5);
}
static void exact(const Dropped_Item_Manager& d){
    std::map<B,int> got;int xp=0;for(const auto& item:d.get_items()){
        if(!item.experience&&!item.stack.is_empty())got[item.stack.type]+=item.stack.count;xp+=item.experience;
    }
    ck(got==std::map<B,int>{{B::Iron_Ingot,2},{B::Gold_Ingot,3},{B::Stone,4}}&&xp==5,"exact three stacks and XP");
}
static void native(Chunk_Manager& w){
    Dropped_Item_Manager d;seed(d);std::map<B,bool> falling,bounced;bool xpfall=false,xpbounce=false;float peak=0;
    for(int i=0;i<300;++i){
        d.update(.05f,w,{1,7,1},1.8f,nullptr);
        for(auto& item:d.get_items()){
            if(item.experience){if(item.velocity.y<-.2f)xpfall=true;if(xpfall&&item.velocity.y>1.f)xpbounce=true;continue;}
            auto t=item.stack.type;if(item.velocity.y<-.2f)falling[t]=true;
            if(falling[t]&&item.velocity.y>1.f){bounced[t]=true;if(t==B::Iron_Ingot)peak=std::max(peak,item.velocity.y);}
        }
    }
    exact(d);ck(bounced[B::Iron_Ingot]&&peak>3.f&&!bounced[B::Gold_Ingot]&&!bounced[B::Stone]&&!xpbounce,"only pure slime ordinary stack rebounds");
    for(auto& item:d.get_items())if(item.experience==0)ck(item.velocity.y==0.f&&item.on_ground,"eventual stable rest");
    std::cout<<"PASS bounce speed "<<peak<<", stone/mixed/XP controls and stable final rest\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    auto root=fs::path(argv[2]);auto mode=std::string(argv[1]);World_File f(root/"world.json");
    if(mode=="verify"){std::ifstream in(root/"dropped_items_superflat.txt");Dropped_Item_Manager d;ck(bool(in)&&d.load(in),"saved drops");exact(d);std::cout<<"PASS persisted exact stacks and XP\n";return 0;}
    ck((mode=="seed"||mode=="native")&&fs::create_directories(root),"fresh");
    World_Settings s;s.name="Slime item bounce";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=21.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,y==6&&x>=16?B::Slime_Block:B::Stone);
    ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"floor");
    if(mode=="seed"){Dropped_Item_Manager d;seed(d);std::ofstream out(root/"dropped_items_superflat.txt");d.save(out);ck(bool(out),"drops");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");native(w);return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
