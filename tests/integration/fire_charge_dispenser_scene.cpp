#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/portals/Fire_Charge.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const bool verify=argc==3&&std::string_view(argv[1])=="verify";
    const auto path=std::filesystem::path(argv[verify?2:1]);if(!verify)ck(!std::filesystem::exists(path)&&std::filesystem::create_directories(path),"fresh world");
    World_Settings s;s.name="Dispenser charge";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=12.5f;
    World_File f(path/"world.json");if(!verify)ck(f.save(s),"world");else ck(f.load(s),"saved world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(8.5f,7,12.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(verify){
        const auto* e=w.get_block_entity(15,7,10);
        ck(e&&e->slots[0].is_empty(),"actual saved dispenser consumed exactly its one charge");
        ck(w.get_block_world(17,7,10)==B::Fire,"actual last free cell ignited");
        ck(w.get_block_world(16,7,10)==B::Air,"not immediate front cell");
        ck(w.get_block_world(18,7,10)==B::Stone,"impact wall intact");
        std::cout<<"PASS saved dispenser now empty and exact impact cell burning.\n";return 0;
    }
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)if(w.get_block_world(x,6,z)!=B::Nether_Rock)
        ck(w.set_block_world(x,6,z,B::Nether_Rock),"floor");
    ck(w.set_block_world(15,7,10,B::Copper_Dispenser,1),"real dispenser");
    auto* e=w.get_block_entity(15,7,10);ck(e,"entity");e->slots[0]={Fire_Charge::item,1};
    for(int y=7;y<=10;++y)ck(w.set_block_world(18,y,10,B::Stone),"impact wall");
    ck(w.save_all(),"save fixture");
    std::cout<<"PASS actual saved dispenser with charge and physical wall.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
