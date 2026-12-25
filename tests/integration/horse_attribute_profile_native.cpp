#include "entities/animals/Horse.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);ck(std::filesystem::create_directory(root),"fresh root");
    World_File f(root/"world.json");World_Settings st;st.seed=31337;st.generation_algorithm=9;st.dimension="superflat";ck(f.save(st),"settings");
    auto g=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)grid.set(x,6,z,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),grid)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto until=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){w.update_player_position(12,7,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    float previous=0.f;
    for(unsigned grade=1;grade<=5;++grade){
        const auto profile=Equine_Attribute_Profile::pack(grade,6-grade);
        Horse horse("Athletic fixture",{4.5f,7.f,12.5f},Equine::Kind::Horse);
        ck(horse.set_attribute_profile(profile,true)&&horse.load_equine_model(),"profile and model");
        const auto maxhp=Equine_Attribute_Profile::maximum_health(Config::horse_max_health,profile);
        ck(horse.get_health()==maxhp&&horse.max_health()==maxhp,"full individual health");
        horse.restore_tamed(maxhp-3.f,90.f,{},B::Air,B::Air,B::Air);
        horse.heal_potion(100);ck(horse.get_health()==maxhp,"healing respects cap");
        ck(horse.equip_saddle()&&horse.mount(),"saddled mount");Horse_Context context;context.player_position=horse.get_position();context.player_alive=true;
        Horse_Ride_Input drive;drive.controls_active=true;
        for(int i=0;i<8;++i)horse.update(.05f,w,context,drive);
        drive.wish_dir={1.f,0.f,0.f};drive.throttle=1;
        float top=0.f,normalized=0.f;
        for(int i=0;i<30;++i){
            horse.update(.05f,w,context,drive);
            top=std::max(top,horse.get_speed());
            // Energy is deliberately randomized by Horse_AI, so separate the
            // measured athletic limit from this existing transient modifier.
            const float energy=.5f+.5f*horse.get_ai().get_energy()/100.f;
            normalized=std::max(normalized,horse.get_speed()/energy);
        }
        ck(normalized>previous+.5f&&std::abs(normalized-Config::horse_ride_max_speed*Equine_Attribute_Profile::speed_scale(profile))<.5f,
            "strictly increasing energy-normalized actual riding speed");
        ck(horse.get_position().x>6.5f&&horse.get_position().x<31.f,"resident motion");
        previous=normalized;std::cout<<"speed grade "<<grade<<" actual peak "<<top<<", energy-normalized "<<normalized<<" blocks/s, health "<<maxhp<<"\n";
    }
    std::cout<<"PASS five independent riding speed and health grades, physical motion and healing cap.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
