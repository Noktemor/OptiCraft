#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string_view mode=argv[1];const auto root=std::filesystem::absolute(argv[2]);World_File f(root/"world.json");World_Settings s;
    if(mode=="verify"){
        ck(f.load(s),"saved world");
        std::cout<<"Player "<<s.player_x<<' '<<s.player_y<<' '<<s.player_z<<'\n';
        ck(s.has_player_position&&s.player_y>11.35f&&s.player_y<12.05f,"player climbed into open trapdoor and held position");
        std::cout<<"PASS persisted physical trapdoor climb\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh world");
    s.name="Ladder hatch";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=11.05f;s.player_z=8.5f;s.day_time=.75f;
    ck(f.save(s),"settings");World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();
    Chunk_Block_Grid b;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    for(int y=7;y<=10;++y){b.set(8,y,7,B::Stone);b.set(8,y,8,B(411));}
    b.set(8,11,8,B(300));b.set_meta(8,11,8,4);
    ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"fixture");
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
