#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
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
    World_Settings s;s.name="Festive dispensers";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.has_player_position=true;s.player_x=15.5f;s.player_y=7.f;s.player_z=12.5f;
    World_File f(path/"world.json");if(!verify)ck(f.save(s),"world");else ck(f.load(s),"saved world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(15.5f,7,12.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(verify){
        const auto* a=w.get_block_entity(14,7,10);const auto* b=w.get_block_entity(16,7,10);
        const auto* blocked=w.get_block_entity(14,7,15);const auto* drop=w.get_block_entity(14,7,18);
        ck(a&&a->slots[0].is_empty()&&b&&b->slots[0].is_empty(),"both launched exactly two lights");
        ck(blocked&&blocked->slots[0].type==B::Ruby_Festival_Light&&blocked->slots[0].count==2,"blocked kept stack");
        ck(drop&&drop->slots[0].is_empty(),"dropper physically ejected");
        ck(w.get_block_world(15,10,15)==B::Stone,"opaque roof intact");
        std::cout<<"PASS both dispensers exhausted two pulses, blocked stack intact, dropper one item.\n";return 0;
    }
    const auto place=[&](int x,int z,B machine,uint8_t direction,B item,int amount){
        ck(w.set_block_world(x,7,z,machine,direction),"place real machine");
        auto* e=w.get_block_entity(x,7,z);ck(e,"container owner");e->slots[0]={item,amount};
    };
    place(14,10,B::Copper_Dispenser,3,B::Amber_Festival_Light,2);
    place(16,10,B::Copper_Dispenser,4,B::Azure_Festival_Light,2);
    place(14,15,B::Copper_Dispenser,1,B::Ruby_Festival_Light,2);
    place(14,18,B::Copper_Dropper,1,B::Ruby_Festival_Light,1);
    ck(w.set_block_world(15,10,15,B::Stone),"blocked column");
    ck(w.save_all(),"fixture save");
    std::cout<<"PASS fresh two independent dispensers, one blocked, one dropper.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
