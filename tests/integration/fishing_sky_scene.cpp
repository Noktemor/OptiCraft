#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/fishing/Fishing_Habitat.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace fs=std::filesystem;using B=Block_Types;
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    fs::path root(argv[1]);const bool roof=std::string(argv[2])=="roof";ck(!fs::exists(root)&&fs::create_directories(root),"fresh fixture");
    World_Generator g("Classic",31337,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    auto key=g.get_storage_key();
    World_Settings s;s.name="Fishing sky test";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="overworld";s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_mode="survival";
    s.has_player_position=true;s.player_x=16.5f;s.player_y=707.f;s.player_z=21.5f;s.day_time=.25f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    Chunk_Block_Grid base;
    for(int z=0;z<32;++z)for(int x=0;x<32;++x){
        base.set(x,0,z,B::Stone);
        for(int y=1;y<=2;++y)base.set(x,y,z,z<=20&&z>=1&&x>=1&&x<=30?B::Water:B::Stone);
        if(roof&&x>=1&&x<=30&&z>=1&&z<=29)base.set(x,10,z,B::Stone);
    }
    ck(f.save_chunk(0,22,0,key,base)&&f.flush_chunks(key),"pool");
    std::cout<<"PASS pool "<<(roof?"covered":"open")<<"\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
