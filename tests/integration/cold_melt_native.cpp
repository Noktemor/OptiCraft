// Actual Crop_Manager, world edits and physical drops.
#include "world/decoration/Cold_Melt.h"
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
    const V p{8,240,8},snow{12,240,8},dry{22,240,8},full{16,240,8},up{0,1,0},side{1,0,0};
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b,uint8_t m=0){if(get(q)!=b||w.get_block_meta_world(q.x,q.y,q.z)!=m)ck(w.set_block_world(q.x,q.y,q.z,b,m),"fixture write");};
    for(auto q:{p,snow,dry,full})set(q-up,B::Stone);
    set(p,B::Ice);set(snow,Snow_Layers::block,3);set(dry,B::Ice);set(full,B::Snow_Block);
    set(p+side,B::Glowstone);set(snow+side,B::Glowstone);set(full+side,B::Glowstone);
    auto stable=[&]{
        auto end=std::chrono::steady_clock::now()+35s;
        do{w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
        while(!w.block_light_stable_for_simulation()&&std::chrono::steady_clock::now()<end);
        ck(w.block_light_stable_for_simulation(),"resolved artificial light");
    };
    stable();
    auto light=[&](V q){return w.get_packed_light_world(q.x,q.y,q.z);};
    std::cout<<"packed ice="<<int(light(p))<<" snow="<<int(light(snow))<<" far="<<int(light(dry))<<" full="<<int(light(full))<<"\n";
    ck((light(p)&15)>=12&&(light(snow)&15)>=12&&(light(dry)&15)<12,"actual high source light and distant control");
    // A source deletion invalidates the old high light before its wave
    // settles. The cold sweep must not consume the stale sample.
    set(p+side,B::Air);
    ck(!w.block_light_stable_for_simulation(),"source deletion queued light work");
    w.tick_cold_melt(.5f,p);
    ck(get(p)==B::Ice,"pending light refuses melt");
    set(p+side,B::Glowstone);stable();
    for(int i=0;i<60;++i){w.tick_cold_melt(.5f,p);if(!w.block_light_stable_for_simulation())stable();}
    ck(get(p)==B::Water&&w.get_block_meta_world(p.x,p.y,p.z)==0,"ice melted to source");
    ck(get(snow)==B::Air,"snow layer melted");
    ck(get(dry)==B::Ice&&get(full)==B::Snow_Block,"cold and full snow controls");
    ck(!Cold_Melt::replacement(B::Ice,0xf0,false)&&!Cold_Melt::replacement(B::Ice,11,false),"sky and threshold");
    ck(Cold_Melt::replacement(B::Ice,12,true)==B::Air,"nether evaporation");
    ck(!Cold_Melt::replacement(B::Snow_Block,15,false),"full snow never melts");
    std::cout<<"PASS actual resolved emitter light melts ice and snow layer; cold and full block retained\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
