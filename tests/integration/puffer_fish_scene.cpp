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
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    fs::path root(argv[1]);ck(!fs::exists(root)&&fs::create_directories(root),"fresh fixture");
    World_Generator g("Classic",31337,Dimension_Id::Single_Biome);g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(Biome_Id::Ocean);
    auto key=g.get_storage_key();
    World_Settings s;s.name="Ocean fishing test";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="single_biome";s.biome=biome_name(Biome_Id::Ocean);s.game_mode="survival";
    s.has_player_position=true;s.player_x=16.5f;s.player_y=64.f;s.player_z=21.5f;s.day_time=.25f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    Chunk_Block_Grid base,above;
    // Uniform two-layer source water from z=1 to 20; player starts at dry edge.
    for(int z=0;z<32;++z)for(int x=0;x<32;++x){
        for(int y=0;y<30;++y)base.set(x,y,z,B::Stone);
        for(int y=30;y<32;++y)base.set(x,y,z,z<=20&&z>=1&&x>=1&&x<=30?B::Water:B::Stone);
    }
    ck(f.save_chunk(0,1,0,key,base)&&f.save_chunk(0,2,0,key,above)&&f.flush_chunks(key),"pool");
    ck(Fishing_Loot::habitat_at(g,{16,63,14})==Fishing_Loot::Habitat::Ocean,"real ocean habitat");
    std::cout<<"PASS ocean fishery with resident source water.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
