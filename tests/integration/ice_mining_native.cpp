// Actual Crop_Manager, world edits and physical drops.
#include "world/blocks/Ice_Mining.h"
#include "world/enchanting/Silk_Mining.h"
#include "world/crafting/Recipe.h"
#include "world/crafting/Cactus_Rules.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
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
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(get(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture write");};
    bool unknown=false;
    auto read=[&](V q)->std::optional<B>{if(unknown&&q==p-up)return {};auto c=w.get_chunk_coords_for_world(q.x,q.y,q.z);if(!w.is_chunk_loaded(c.x,c.y,c.z))return {};return get(q);};
    auto supported=[](B b){const auto& a=get_block_props(b);return a.is_solid||a.state==Block_State::Liquid;};
    auto commit=[&](V q,B b,uint8_t m){return w.set_plant_block_world(q,b,m);};
    auto remove=[&](bool silk,bool nether){return Ice_Mining::remove(p,silk,nether,read,supported,commit);};
    set(p-up,B::Stone);set(p,B::Ice);
    unknown=true;ck(!remove(false,false)&&get(p)==B::Ice,"unknown floor refuses");unknown=false;
    ck(remove(false,false)&&get(p)==B::Water&&w.get_block_meta_world(p.x,p.y,p.z)==0,"supported normal ice source");
    set(p-up,B::Air);set(p,B::Ice);ck(remove(false,false)&&get(p)==B::Air,"unsupported ice air");
    set(p-up,B::Water);set(p,B::Ice);ck(remove(false,false)&&get(p)==B::Water,"water below makes source");
    set(p-up,B::Stone);set(p,B::Ice);ck(remove(false,true)&&get(p)==B::Air,"nether normal ice evaporates");
    set(p,B::Ice);
    Item_Stack pick{static_cast<B>(92),1};pick.enchant_silk_touch=1;
    ck(Silk_Mining::captures(B::Ice,0,pick,true),"actual registered iron pick silk");
    Dropped_Item_Manager drops;std::function<void()> publish;
    ck(drops.prepare_player_drops(p,B::Ice,true,0,{},publish,true),"reserve actual silk ice");
    ck(remove(true,false)&&get(p)==B::Air,"silk no water");publish();publish();
    ck(drops.get_items().size()==1&&drops.get_items()[0].stack.type==B::Ice&&drops.get_items()[0].stack.count==1,"one physical ice only");
    std::cout<<"PASS support, water, air, unknown, Nether rules, actual silk pick and prepared ice drop\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
