// Actual Crop_Manager, world edits and physical drops.
#include "world/blocks/Snow_Layers.h"
#include "world/crafting/Cactus_Rules.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident world");
    const V p{8,240,8},up{0,1,0};
    auto set=[&](V q,B b,uint8_t m=0){if(w.get_block_world(q.x,q.y,q.z)!=b||w.get_block_meta_world(q.x,q.y,q.z)!=m)ck(w.set_block_world(q.x,q.y,q.z,b,m),"fixture write");};
    set(p-up,B::Stone);set(p,Snow_Layers::block,0);
    Player player;player.set_fall_damage_enabled(true);
    ck(!player.check_collision({8.5f,240.01f,8.5f},w),"dusting passable");
    set(p,Snow_Layers::block,3);
    ck(player.check_collision({8.5f,240.49f,8.5f},w),"four layer intersection");
    ck(!player.check_collision({8.5f,240.51f,8.5f},w),"air above half layer");
    player.set_position({8.5f,243.f,8.5f});
    for(int i=0;i<180;++i){player.set_movement_input({0.f,0.f,false,false},{1,0,0},{0,0,1});player.update(1.f/60.f,w);}
    ck(player.is_on_ground()&&player.get_position().y>=240.499f&&player.get_position().y<240.65f,"real player supported at half block");
    Dropped_Item_Manager drops;drops.spawn({B::Dirt,1},{8.5f,242.f,8.5f},{0,-1,0},0);
    for(int i=0;i<180;++i)drops.update(1.f/60.f,w,{0,240,0},1.8f,nullptr,{});
    ck(drops.get_items().size()==1&&drops.get_items()[0].on_ground,"item rests");
    const auto first=drops.get_items()[0].position.y;
    ck(first>=240.499f&&first<240.65f,"item support half layer");
    set(p,Snow_Layers::block,1);
    for(int i=0;i<180;++i)drops.update(1.f/60.f,w,{0,240,0},1.8f,nullptr,{});
    const auto second=drops.get_items()[0].position.y;
    ck(second>=240.249f&&second<240.38f,"metadata version invalidates rest cache and settles on quarter");
    std::cout<<"PASS dusting, half-layer collision, real player and item y="<<first<<" then "<<second<<" after thickness edit\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
