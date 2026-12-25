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
    World_Settings s;s.name="Egg dispensers";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.has_player_position=true;s.player_x=13.5f;s.player_y=7.f;s.player_z=12.5f;
    World_File f(path/"world.json");if(!verify)ck(f.save(s),"world");else ck(f.load(s),"saved world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(13.5f,7,12.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(verify){
        for(int z:{6,10,15,22}){const auto* e=w.get_block_entity(14,7,z);ck(e&&e->slots[0].is_empty(),"successful exact consumed egg");}
        const auto* blocked=w.get_block_entity(14,7,19);ck(blocked&&blocked->slots[0].type==E::rabbit&&blocked->slots[0].count==1,"blocked egg intact");
        std::ifstream in(path/"wild_mobs_superflat.txt");ck(bool(in),"saved mobs");W::Store store;store.load(in);
        int pigs=0,wolves=0,squids=0,rabbits=0;
        store.each([&](const auto&r){
            if(r.group==W::Group::Pig)++pigs;
            if(r.group==W::Group::Fauna){
                wolves+=r.kind==unsigned(Aquatic::Kind::Wolf);
                squids+=r.kind==unsigned(Aquatic::Kind::Squid);
                rabbits+=r.kind==unsigned(Aquatic::Kind::Rabbit);
            }
        });
        ck(pigs>=1&&wolves==1&&squids==1&&!rabbits,"exact ordinary fauna spawns, no blocked/dropper spawn");
        std::ifstream d(path/"dropped_items_superflat.txt");Dropped_Item_Manager drops;ck(bool(d)&&drops.load(d),"saved physical drops");
        unsigned wolf_items=0,other_eggs=0;for(const auto& i:drops.get_items()){
            if(i.stack.type==E::wolf)wolf_items+=i.stack.count;
            if(i.stack.type==E::squid||i.stack.type==E::rabbit||i.stack.type==B::Pig_Spawn_Egg)other_eggs+=i.stack.count;
        }
        ck(wolf_items==1&&!other_eggs,"dropper only, no duplicate successful eggs");
        std::cout<<"PASS exact saved machines, pig/wolf/squid and single physical dropper item.\n";return 0;
    }
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)if(w.get_block_world(x,6,z)!=B::Stone)ck(w.set_block_world(x,6,z,B::Stone),"floor");
    const auto place=[&](int z,B machine,B egg){ck(w.set_block_world(14,7,z,machine,1),"machine");auto* e=w.get_block_entity(14,7,z);ck(e,"owner");e->slots[0]={egg,1};};
    place(6,B::Copper_Dispenser,B::Pig_Spawn_Egg);place(10,B::Copper_Dispenser,E::wolf);
    place(15,B::Copper_Dispenser,E::squid);place(19,B::Copper_Dispenser,E::rabbit);place(22,B::Copper_Dropper,E::wolf);
    for(int y=7;y<=9;++y){
        for(int x=15;x<=19;++x){ck(w.set_block_world(x,y,13,B::Stone),"pool edge");ck(w.set_block_world(x,y,17,B::Stone),"pool edge");}
        for(int z=14;z<=16;++z){
            ck(w.set_block_world(20,y,z,B::Stone),"pool end");
            if(y!=7||z!=15)ck(w.set_block_world(14,y,z,B::Stone),"pool nozzle wall");
            for(int x=15;x<=19;++x)ck(w.set_block_world(x,y,z,B::Water),"pond");
        }
    }
    ck(w.set_block_world(15,7,19,B::Stone),"blocked outlet");ck(w.save_all(),"saved fixture");
    std::cout<<"PASS seeded five real machines and resident pond.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
