#include "utils/configs/Config_Player.h"
#include "entities/player/Player.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <thread>
#include <iostream>
#include <algorithm>
#include <vector>
#include <cmath>
int main(){
    using namespace std::chrono_literals;using Clock=std::chrono::steady_clock;
    World_File file("worlds/survival-probe/world.json");World_Settings st;
    st.name="ORGASM Survival probe";st.dimension="overworld";st.generation_algorithm=9;st.seed=31337;
    if(!file.save(st))return 2;
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);gen->set_generation_algorithm(9);
    const auto folder=get_dimension_info(Dimension_Id::Overworld).storage_key("Classic");
    Chunk_Block_Grid floor;
    for(int z=0;z<32;++z)for(int x=0;x<32;++x)floor.set(x,25,z,Block_Types::Stone);
    // Authored clear floor in disposable world. Natural V9 terrain remains
    // outside the route. Verify actual collision against saved floor.
    for(int x=-2;x<=23;++x){
        if(x==20){
            auto wall=floor;for(int z=0;z<32;++z)for(int y=26;y<32;++y)wall.set(1,y,z,Block_Types::Stone);
            if(!file.save_chunk(x,2,0,folder,wall))return 3;
        }else if(!file.save_chunk(x,2,0,folder,floor))return 3;
    }
    if(!file.flush_chunks(folder))return 4;
    Chunk_Manager world(10,false,false);world.set_world_generator(gen);world.set_world_storage(file,folder);
    world.set_vulkan_primary(true);world.set_gpu_generation_cpu_radius(2);world.set_vertical_radius(4);
    Player player;player.set_fall_damage_enabled(true);player.set_position({16,90,16});
    const auto view=[&]{auto p=player.get_position();world.update_player_position(p.x,p.y,p.z,Config::player_height);};
    for(int i=0;i<1600;++i){
        view();if(world.is_chunk_loaded(-1,2,0)&&world.is_chunk_loaded(0,2,0)&&world.is_chunk_loaded(1,2,0))break;
        std::this_thread::sleep_for(5ms);
    }
    if(!world.is_chunk_loaded(0,2,0))return 5;
    size_t stalled=0,unsafe=0;std::vector<double> owner;
    const auto begin=Clock::now();double distance=0;
    for(int f=0;f<240;++f){
        const auto t=Clock::now();
        view();owner.push_back(std::chrono::duration<double,std::milli>(Clock::now()-t).count());
        const auto old=player.get_position();
        player.set_movement_input({f<120?1.f:-1.f,0.f,false,false},{1,0,0},{0,0,1});
        player.update(1.f/60.f,world);
        const auto p=player.get_position();const float moved=std::abs(p.x-old.x);
        distance+=moved;if(moved<4.99f)++stalled;
        const auto k=world.get_chunk_coords_for_world(int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));
        if(!world.is_chunk_loaded(k.x,k.y,k.z)||p.y<89.99f||p.y>90.05f)++unsafe;
        std::this_thread::sleep_until(t+16667us);
    }
    const auto seconds=std::chrono::duration<double>(Clock::now()-begin).count();
    std::sort(owner.begin(),owner.end());
    std::cout<<"SURVIVAL_300 actual_distance="<<distance<<" simulated_speed="<<(distance/4)
      <<" wall_speed="<<(distance/seconds)<<" stalled_frames="<<stalled<<" unsafe_frames="<<unsafe
      <<" owner_p95_ms="<<owner[owner.size()*95/100]<<" loaded="<<world.get_loaded_count()<<std::endl;
    if(unsafe)return 6; // speed shortfall is recorded, never disguised as a pass
    // Actual 5-block/frame horizontal displacement must not tunnel through a
    // one-block saved wall. Test after the normal streaming route.
    player.set_position({638.5f,90,16});player.reset_velocity();
    for(int i=0;i<1000;++i){view();if(world.is_chunk_loaded(19,2,0)&&world.is_chunk_loaded(20,2,0))break;
        std::this_thread::sleep_for(5ms);}
    if(!world.is_chunk_loaded(19,2,0)||!world.is_chunk_loaded(20,2,0)||
       world.get_block_world(641,90,16)!=Block_Types::Stone)return 8;
    player.set_position({638.5f,90,16});player.reset_velocity();
    player.set_movement_input({1.f,0.f,false,false},{1,0,0},{0,0,1});
    player.update(1.f/60.f,world);
    const auto wallEnd=player.get_position();
    if(wallEnd.x>640.701f)return 9;
    std::cout<<"SURVIVAL_WALL_300 saved one-block wall, reached "<<wallEnd.x<<": no tunneling PASS"<<std::endl;
    if(!world.save_all())return 7;
}
