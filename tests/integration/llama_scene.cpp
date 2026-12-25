#include "rendering/atlas/Atlas_Registry.h"
#include "mobs/Aquatic_Mob.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "mobs/Fauna_Egg_Items.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using namespace std::chrono_literals;namespace E=Fauna_Egg_Items;namespace W=Wild_Mob_Save;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const bool verify=argc==3&&std::string_view(argv[1])=="verify";
    const auto path=std::filesystem::path(argv[verify?2:1]);if(!verify)ck(!std::filesystem::exists(path)&&std::filesystem::create_directories(path),"fresh world");
    World_Settings s;s.name="Egg dispensers";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";
    s.has_player_position=true;s.player_x=13.5f;s.player_y=705.f;s.player_z=12.5f;
    World_File f(path/"world.json");if(!verify)ck(f.save(s),"world");else ck(f.load(s),"saved world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(13.5f,705,12.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    if(verify){
        const auto* ok=w.get_block_entity(14,705,8);ck(ok&&ok->slots[0].is_empty(),"successful llama egg consumed");
        const auto* blocked=w.get_block_entity(14,705,18);ck(blocked&&blocked->slots[0].type==E::llama&&blocked->slots[0].count==1,"tall blocked llama egg retained");
        std::ifstream in(path/"wild_mobs.txt");ck(bool(in),"saved mobs");W::Store store;store.load(in);unsigned count=0;
        store.each([&](const auto&r){if(r.group==W::Group::Fauna&&r.kind==unsigned(Aquatic::Kind::Llama)){ck(r.hp==20,"llama health");++count;}});
        ck(count==2,"exact command and dispenser llama count");
        std::cout<<"PASS two real llamas, one consumed egg and one blocked tall-body egg.\n";return 0;
    }
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)if(w.get_block_world(x,704,z)!=B::Stone)ck(w.set_block_world(x,704,z,B::Stone),"floor");
    const auto place=[&](int z,B machine,B egg){ck(w.set_block_world(14,705,z,machine,1),"machine");auto* e=w.get_block_entity(14,705,z);ck(e,"owner");e->slots[0]={egg,1};};
    place(8,B::Copper_Dispenser,E::llama);place(18,B::Copper_Dispenser,E::llama);
    ck(w.set_block_world(15,707,18,B::Stone),"tall body blocked above ordinary head cell");ck(w.save_all(),"saved fixture");
    std::cout<<"PASS seeded two llama dispensers.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
