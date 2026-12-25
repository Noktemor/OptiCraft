#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Hostile_Mob.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];
    if(argc==3){
        std::ifstream in(root/"wild_mobs_superflat.txt");ck(bool(in),"wild owner");Wild_Mob_Save::Store m;m.load(in);unsigned seen=0;
        m.each([&](const auto& r){if(r.custom_name=="Climbing spider"){
            std::cout<<"saved spider x="<<r.position.x<<" y="<<r.position.y<<" hp="<<r.hp<<'\n';
            ck(r.position.y>=9.f&&r.hp==16.f,"actual climbing safe and persisted");++seen;
        }});ck(seen==1,"one named spider");return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"root");
    World_Settings s;s.name="Spider climb";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=10.25f;s.player_y=12.001f;s.player_z=12.5f;s.day_time=.75f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid grid;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)grid.set(x,y,z,B::Dirt);grid.set(x,6,z,B::Stone);if(x>=10)for(int y=7;y<=11;++y)grid.set(x,y,z,B::Stone);}
    ck(f.save_chunk(0,0,0,g.get_storage_key(),grid)&&f.flush_chunks(g.get_storage_key()),"section");
    std::ofstream out(root/"wild_mobs_superflat.txt");out<<Wild_Mob_Save::magic<<'\n';
    Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(Hostile_Kind::Spider);r.tier=2;r.hp=16;r.position={8.3f,7.001f,12.5f};r.yaw=90;r.custom_name="Climbing spider";Wild_Mob_Save::write(out,r);
    ck(bool(out),"wild fixture");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
