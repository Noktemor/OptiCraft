#include "mobs/Mobs_Update.h"
#include "mobs/Slime_Habitat.h"
#include "core/game/Day_Night_Cycle.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>

using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(int argc,char** argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::absolute(argv[1]);
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh root");
    auto lane=[&](const char* label,Biome_Id biome,int y,int day,bool night,bool expect){
        const auto path=root/label;ck(std::filesystem::create_directories(path),"fresh world");
        auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Single_Biome);
        g->set_generation_algorithm(9);g->set_hydrology_revision(2);g->set_biome(biome);
        World_Settings st;st.seed=31337;st.name=label;st.generation_algorithm=9;st.hydrology_revision=2;
        st.dimension="single_biome";World_File f(path/"world.json");ck(f.save(st),"settings");
        const int floor=y-1,cy=floor/32,ly=floor%32;
        Chunk_Block_Grid ground,air;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z)ground.set(x,ly,z,B::Grass);
        ck(f.save_chunk(0,cy,0,g->get_storage_key(),ground),"platform");
        if(y/32!=cy)ck(f.save_chunk(0,y/32,0,g->get_storage_key(),air),"air above platform");
        ck(f.flush_chunks(g->get_storage_key()),"commit platform");
        Chunk_Manager world(1,false);world.set_world_generator(g);world.set_world_storage(f,g->get_storage_key());world.set_vertical_radius(1);
        const glm::vec3 p{16.5f,float(y)+.02f,16.5f};
        for(int n=0;n<1500&&(!world.is_chunk_loaded(0,cy,0)||!world.is_chunk_loaded(0,y/32,0));++n){
            world.update_player_position(p.x,p.y,p.z);
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        ck(world.is_chunk_loaded(0,cy,0)&&world.is_chunk_loaded(0,y/32,0),"resident platform");
        ck(world.get_block_world(16,floor,16)==B::Grass&&world.get_block_world(16,y,16)==B::Air,"fixture cells");
        ck(g->try_biome_id(16,floor,16)==biome,"biome owner");
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        Mob_Player_View player;player.position=p;player.alive=true;player.survival=false;player.overworld=true;
        player.spawn_radius=4;player.night=night;player.day_count=day;player.sky_brightness=night?0.f:1.f;
        Day_Night_Cycle moon;moon.set_day_count(day);player.night_light_floor=moon.get_night_light_floor();
        unsigned seen=0;
        for(int tick=1;tick<=480;++tick){
            (void)mobs.update_tick(.05f,player,world,drops);
            if(tick%10)continue;
            std::stringstream ss;mobs.save_wild(ss);W::Store store;store.load(ss);
            unsigned count=0;store.each([&](const W::Record& r){
                if(r.group!=W::Group::Hostile||r.kind!=unsigned(Hostile_Kind::Slime))return;
                ++count;ck(r.tier<=2,"valid natural size");
            });
            seen=std::max(seen,count);if(seen&&expect)break;
        }
        ck(bool(seen)==expect,"swamp/moon/height admission");
        mobs.shutdown();
        std::cout<<label<<" moon phase "<<moon.get_moon_phase()<<" Y "<<y<<" slimes "<<seen<<"\n";
    };
    lane("bright-swamp",Biome_Id::Swamp,64,30,true,true);
    lane("new-moon",Biome_Id::Swamp,64,0,true,false);
    lane("daytime",Biome_Id::Swamp,64,30,false,false);
    lane("high-swamp",Biome_Id::Swamp,75,30,true,false);
    lane("special-night",Biome_Id::Swamp,64,31,true,false);
    lane("original-slime-biome",Biome_Id::Slime,64,0,true,true);
    std::cout<<"PASS live swamp moon rule, altitude, original habitat and special-night control.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
