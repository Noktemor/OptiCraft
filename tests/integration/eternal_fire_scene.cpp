#include "physics/Fire_Simulation.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1],phase=argv[3];fs::path root=argv[2];World_File f(root/"world.json");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        Chunk_Block_Grid g;ck(f.load_chunk(0,0,0,key,g),"saved");const bool first=phase=="first";
        ck(g.get(8,6,8)==(first?B::Nether_Rock:B::Stone)&&g.get(12,6,8)==Magma_Block::block,"supports");
        ck(g.get(8,7,8)==(first?B::Fire:B::Air)&&g.get(12,7,8)==(first?B::Fire:B::Air)&&g.get(16,7,8)==B::Air,"flames");
        std::ifstream in(root/"fires_superflat.txt");ck(bool(in),"journal");int x,y,z,n;unsigned seen=0;
        while(in>>x>>y>>z>>n){ck(first&&(x==8||x==12)&&y==7&&z==8&&n==1,"persistent timer");++seen;}
        ck(seen==(first?2u:0u),"exact journal");std::cout<<"PASS "<<phase<<" persisted support and flames\n";return 0;
    }
    ck((mode=="seed"||mode=="native")&&fs::create_directories(root),"fresh");
    World_Settings s;s.name="Eternal fire";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=12.5f;s.player_y=7.f;s.player_z=17.5f;s.day_time=.25f;s.biome=biome_name(Biome_Id::Plains);s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"settings");
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)g.set(x,y,z,B::Stone);
    g.set(8,6,8,B::Nether_Rock);g.set(12,6,8,Magma_Block::block);
    for(int x:{8,12,16})g.set(x,7,8,B::Fire);
    ck(f.save_chunk(0,0,0,key,g)&&f.flush_chunks(key),"seed");
    std::string rows="8 7 8 1\n12 7 8 1\n16 7 8 1\n";
    if(mode=="seed"){std::ofstream out(root/"fires_superflat.txt");out<<rows;ck(bool(out),"records");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int n=0;n<2000&&!w.is_chunk_loaded(0,0,0);++n){w.update_player_position(12,7,12);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    Fire_Simulation fire;std::istringstream in(rows);fire.load(in);const auto rain=[](glm::ivec3){return true;};
    size_t extinguished=0;for(int n=0;n<480;++n)extinguished+=fire.tick(.25f,w,rain,true);
    ck(extinguished==1&&w.get_block_world(8,7,8)==B::Fire&&w.get_block_world(12,7,8)==B::Fire&&w.get_block_world(16,7,8)==B::Air,"120 seconds rain");
    std::ostringstream saved;fire.save(saved);ck(saved.str()=="8 7 8 1\n12 7 8 1\n","stable timers");
    Fire_Simulation reload;std::istringstream restart(saved.str());reload.load(restart);
    for(int n=0;n<40;++n)reload.tick(.25f,w,rain);
    ck(w.set_block_world(8,6,8,B::Stone),"remove eternal support");
    for(int n=0;n<4;++n)reload.tick(.25f,w,[](glm::ivec3){return false;});
    ck(w.get_block_world(8,7,8)==B::Air,"finite timer resumed");
    ck(reload.extinguish({12,7,8},w)&&w.get_block_world(12,7,8)==B::Air,"manual extinguish magma");
    std::ostringstream empty;reload.save(empty);ck(empty.str().empty(),"no residual records");
    std::cout<<"PASS 120 seconds rain, 10 seconds reload, support change, manual extinguish and journal\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
