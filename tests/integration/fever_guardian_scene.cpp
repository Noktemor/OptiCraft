#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Hostile_Kind.h"
#include "mobs/Aquatic_Mob.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);const int group=std::stoi(argv[2]);
    ck((group==0||group==1)&&!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Fever guardian gallery";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.has_player_position=true;s.player_x=15.5f;s.player_y=705.f;s.player_z=18.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,key,c)&&file.flush_chunks(key),"farm floor");
    std::ofstream output(root/"villagers.txt");
    output<<"VILLAGE_1 100\n"
          <<"G 41 11.5 705 13.5 11.5 705 13.5 100 \"\" 1\n"
          <<"G 42 15.5 705 13.5 15.5 705 13.5 4 \"\" 2\n"
          <<"G 43 19.5 705 13.5 19.5 705 13.5 4 \"\" 3\n";
    ck(bool(output),"saved three guardians");std::cout<<"PASS three guardian records in scene "<<group<<'\n';
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
