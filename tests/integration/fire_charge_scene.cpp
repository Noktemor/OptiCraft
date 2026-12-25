#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
namespace fs=std::filesystem;using B=Block_Types;
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    fs::path root(argv[1]);World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();
    if(argc==3){
        World_File file(root/"world.json");Chunk_Block_Grid b;ck(file.load_chunk(0,0,0,key,b),"load saved");
        unsigned flames=0;for(int z=0;z<32;++z)for(int x=0;x<32;++x)for(int y=0;y<32;++y)flames+=b.get(x,y,z)==B::Fire;
        ck(flames>=1,"real persistent flame in saved netherrack area");std::cout<<"PASS saved flames "<<flames<<'\n';return 0;
    }
    ck(!fs::exists(root)&&fs::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Fire charge scene";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=16.5f;s.day_time=.25f;
    World_File f(root/"world.json");ck(f.save(s),"settings");Chunk_Block_Grid b;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)b.set(x,y,z,B::Stone);b.set(x,6,z,B::Nether_Rock);}
    ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"netherrack floor");return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
