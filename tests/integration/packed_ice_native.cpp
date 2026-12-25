#include "world/blocks/Packed_Ice.h"
#include "world/decoration/Cold_Melt.h"
#include "world/enchanting/Silk_Mining.h"
#include "entities/items/Dropped_Item.h"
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
    const auto packed=Packed_Ice::block;
    ck(get_block_props(packed).is_solid&&get_block_props(packed).is_opaque,"opaque solid");
    Item_Stack pick{static_cast<B>(82),1};pick.enchant_silk_touch=1;
    Item_Stack shovel{static_cast<B>(89),1};shovel.enchant_silk_touch=1;
    ck(Silk_Mining::captures(packed,0,pick,true)&&!Silk_Mining::captures(packed,0,shovel,true),"silk pick only");
    Dropped_Item_Manager normal,silk;
    for(auto entry:{std::pair{&normal,false},std::pair{&silk,true}}){
        std::function<void()> publish;
        ck(entry.first->prepare_player_drops({0,0,0},packed,true,0,{},publish,entry.second),"loot prep");
        publish();publish();
    }
    ck(normal.get_items().empty()&&silk.get_items().size()==1&&silk.get_items()[0].stack.type==packed&&silk.get_items()[0].stack.count==1,"normal none silk exact");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    const V p{8,240,8},q{12,240,8},up{0,1,0},east{1,0,0};
    auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident");
    auto get=[&](V p){return w.get_block_world(p.x,p.y,p.z);};
    auto set=[&](V p,B b){if(get(p)!=b)ck(w.set_block_world(p.x,p.y,p.z,b),"fixture write");};
    for(auto v:{p,q}){set(v-up,B::Stone);set(v+up,B::Air);set(v+east,B::Glowstone);}
    set(p,B::Ice);set(q,packed);
    auto stable=[&]{
        auto end=std::chrono::steady_clock::now()+35s;
        do{w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
        while(!w.block_light_stable_for_simulation()&&std::chrono::steady_clock::now()<end);
        ck(w.block_light_stable_for_simulation(),"block light settled");
    };
    stable();
    ck((w.get_packed_light_world(p.x,p.y,p.z)&15)>=12,"real light at normal ice");
    ck((w.get_packed_light_world(q.x,q.y+1,q.z)&15)>=12,"real bright area around packed ice");
    for(int i=0;i<60;++i){w.tick_cold_melt(.5f,p);if(!w.block_light_stable_for_simulation())stable();}
    ck(get(p)==B::Water&&get(q)==packed,"ice melts but packed remains");
    ck(!Cold_Melt::candidate(packed)&&!Cold_Melt::replacement(packed,15,true),"never melt even Nether");
    ck(w.set_block_world(q.x,q.y,q.z,B::Air)&&get(q)==B::Air,"packed ice destruction not water");
    std::cout<<"PASS actual bright area, ordinary ice melts, packed ice persists, Silk pick and normal no loot\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
