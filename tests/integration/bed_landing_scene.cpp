#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Bed_Mechanics.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
using B=Block_Types;static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];
    if(argc==3){World_Settings s;World_File f(root/"world.json");ck(f.load(s)&&s.player_vitals.has_value(),"saved health");
        std::cout<<"saved player y="<<s.player_y<<" hp="<<s.player_vitals->health<<"\n";
        ck(s.player_y>=7.56f&&s.player_vitals->health>=8&&s.player_vitals->health<=15,"bounce and half damage persisted");return 0;}
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"root");
    World_Settings s;s.name="Mattress landing";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=12.5f;s.player_y=17.5625f;s.player_z=8.5f;s.day_time=.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    const auto bed=static_cast<B>(420);c.set(12,7,8,bed);c.set_meta(12,7,8,Block_Meta::facing_east);c.set(13,7,8,bed);c.set_meta(13,7,8,Block_Meta::facing_east|Bed_Mechanics::kHead);
    ck(f.save_chunk(0,0,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"bed section");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
