#include "mobs/Mobs_Update.h"
#include "mobs/Fauna_Spawn_Rules.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <iostream>
using B=Block_Types;using K=Aquatic::Kind;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static int count(Mobs_Update& m){std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());Wild_Mob_Save::Store store;store.load(in);int n=0;store.each([&](const auto&r){n+=r.group==Wild_Mob_Save::Group::Fauna&&r.kind==unsigned(Aquatic::Kind::Llama);});return n;}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"root");
    for(auto biome:{Biome_Id::Desert,Biome_Id::Tundra}){
        const auto sub=root/std::to_string(unsigned(biome));ck(std::filesystem::create_directory(sub),"world directory");
        World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
        World_File f(sub/"world.json");ck(f.save(s),"settings");
        auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);g->set_biome(biome);
        for(int x=-1;x<=1;++x)for(int z=-1;z<=1;++z){Chunk_Block_Grid c;for(int bx=0;bx<32;++bx)for(int bz=0;bz<32;++bz)c.set(bx,15,bz,B::Stone);ck(f.save_chunk(x,7,z,g->get_storage_key(),c),"platform");}
        ck(f.flush_chunks(g->get_storage_key()),"flush");
        Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(2);w.set_vertical_radius(1);
        auto end=std::chrono::steady_clock::now()+45s;auto ready=[&](){for(int x=-1;x<=1;++x)for(int z=-1;z<=1;++z)if(!w.is_chunk_loaded(x,7,z))return false;return true;};
        while(!ready()&&std::chrono::steady_clock::now()<end){w.update_player_position(16.5f,240,16.5f);std::this_thread::sleep_for(8ms);}ck(ready(),"9 resident platform sections");
        ck(g->try_biome_id(16,240,16)==biome,"actual biome");
        Mobs_Update m;m.set_hostiles_enabled(false);Dropped_Item_Manager drops;Mob_Player_View p;p.position={16.5f,240.f,16.5f};p.overworld=true;p.survival=false;p.spawn_radius=48;p.sky_brightness=1.f;
        int n=0,steps=0;for(;steps<1800&&n<1;++steps){m.update_tick(.05f,p,w,drops);if(steps%30==0){
            std::ostringstream o;m.save_wild(o);std::istringstream in(o.str());Wild_Mob_Save::Store store;store.load(in);
            store.each([&](const auto& r){if(r.group==Wild_Mob_Save::Group::Fauna&&r.kind==unsigned(K::Rabbit)){++n;ck(biome==Biome_Id::Desert?(r.rabbit_coat==4||r.rabbit_coat==2):(r.rabbit_coat==1||r.rabbit_coat==5),"actual climate coat");}});
        }}
        ck(n>=1&&n<=Aquatic::get(K::Rabbit).cap,"natural spawn");
        std::cout<<"PASS natural biome "<<unsigned(biome)<<" rabbits="<<n<<" after "<<steps<<" ticks\n";
    }
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
