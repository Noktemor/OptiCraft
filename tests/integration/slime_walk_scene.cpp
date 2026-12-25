#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <cmath>
using B=Block_Types;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    auto root=fs::path(argv[2]);World_File file(root/"world.json");World_Settings s;
    if(std::string(argv[1])=="seed"){
        ck(fs::create_directories(root),"fresh");s.name="Walking on slime";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=24.5f;s.player_y=7.f;s.player_z=18.5f;s.day_time=.25f;
        s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"settings");
        World_Generator gen("Classic",31337,Dimension_Id::Superflat);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);const auto key=gen.get_storage_key();
        Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)g.set(x,y,z,y==6&&x>=16?B::Slime_Block:B::Stone);
        ck(file.save_chunk(0,0,0,key,g)&&file.flush_chunks(key),"floor");return 0;
    }
    ck(file.load(s)&&s.has_player_position,"saved position");const float travel=18.5f-s.player_z;
    std::cout<<"travel "<<travel<<" feet "<<s.player_y<<"\n";
    ck(std::abs(s.player_x-24.5f)<.05f&&std::abs(s.player_y-7.f)<.025f&&travel>1.5f&&travel<5.5f,"real slime walking movement");
    std::cout<<"PASS saved player physical movement on slime\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
