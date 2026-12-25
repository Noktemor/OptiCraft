#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/crafting/Furnace.h"
#include "world/logic/Hopper.h"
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
    World_Settings s;s.name="Ore smelting";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=12.5f;
    World_File file(path/"world.json");if(!verify)ck(file.save(s),"world");else ck(file.load(s),"saved world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(file,g->get_storage_key());w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(8.5f,7,12.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    constexpr std::array<B,4> inputs={B::Red_Sand,B::Coal_Ore,B::Diamond_Ore,B::Lapis_Ore};
    constexpr std::array<B,4> outputs={static_cast<B>(260),B::Coal,B::Diamond,B::Lapis_Lazuli};
    constexpr std::array<unsigned,4> credit={10,10,100,20};
    if(verify){
        for(unsigned i=0;i<inputs.size();++i){
            const auto* f=w.get_block_entity(8+2*i,7,10);
            ck(f&&f->type==Block_Entity_Type::Furnace,"actual saved furnace");
            ck(f->slots[0].is_empty()&&f->slots[2].type==outputs[i]&&f->slots[2].count==1,"exact persisted output");
            ck(f->furnace_xp_hundredths==credit[i],"exact persisted XP");
        }
        std::cout<<"PASS all four actual saved outputs and XP.\n";return 0;
    }
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)if(w.get_block_world(x,6,z)!=B::Stone)
        ck(w.set_block_world(x,6,z,B::Stone),"floor");
    for(unsigned i=0;i<inputs.size();++i){
        ck(w.set_block_world(8+2*i,7,10,B::Furnace),"real furnace");
        auto* f=w.get_block_entity(8+2*i,7,10);ck(f,"entity");
        f->slots[0]={inputs[i],1};f->slots[1]={B::Coal,1};
        ck(Furnace::tick(*f,9.f,Smelting_Registry::get_instance()).ignited&&f->furnace_xp_hundredths==0,"almost complete input");
    }
    ck(w.save_all(),"save fixture");
    std::cout<<"PASS all four real furnaces with unfinished recipe progress.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
