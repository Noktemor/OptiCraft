#include "world/crafting/Hay_Bale.h"
#include "world/crafting/Recipe.h"
#include "entities/player/Player.h"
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
    const auto bale=Hay_Bale::block;const auto& props=get_block_props(bale);
    ck(props.is_solid&&props.is_opaque&&props.orientation==Block_Orientation::Axis,"registry axis and solid");
    std::array<Item_Stack,9> grid{};for(auto& s:grid)s={B::Wheat,1};
    auto* recipe=Recipe_Registry::get_instance().match(grid);
    ck(recipe&&recipe->output_type==bale&&recipe->output_count==1,"nine wheat craft bale");
    grid={};grid[0]={bale,1};recipe=Recipe_Registry::get_instance().match(grid);
    ck(recipe&&recipe->output_type==B::Wheat&&recipe->output_count==9,"nine wheat recovered");
    Dropped_Item_Manager drops;std::function<void()> publish;
    ck(drops.prepare_player_drops({0,8,0},bale,true,0,{},publish),"prepare normal bale drop");
    publish();publish();ck(drops.get_items().size()==1&&drops.get_items()[0].stack.type==bale&&drops.get_items()[0].stack.count==1,"one bale drop");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident world");
    auto set=[&](V p,B b,uint8_t m=0){if(w.get_block_world(p.x,p.y,p.z)!=b||w.get_block_meta_world(p.x,p.y,p.z)!=m){if(!w.set_block_world(p.x,p.y,p.z,b,m))throw std::runtime_error("fixture write "+std::to_string(p.x)+","+std::to_string(p.y)+","+std::to_string(p.z)+" block="+std::to_string(int(b)));}};
    for(int z=6;z<=10;++z)for(int x=6;x<=15;++x){
        set({x,239,z},x<11?B::Stone:bale,x<11?0:Block_Meta::axis_x);
        for(int y=240;y<=254;++y)set({x,y,z},B::Air);
    }
    ck(w.get_block_meta_world(13,239,8)==Block_Meta::axis_x,"axis metadata");
    auto land=[&](float x,bool survival,bool crouch){
        Player p;p.set_fall_damage_enabled(survival);p.set_position({x,249.5f,8.5f});
        const int health=p.get_health();
        for(int i=0;i<240&&!p.is_on_ground();++i){
            p.set_movement_input({0,0,false,crouch},{1,0,0},{0,0,1});p.update(1.f/60.f,w);
        }
        ck(p.is_on_ground()&&p.get_velocity().y==0.f&&p.get_position().y>=239.99f&&p.get_position().y<240.5f,"real landing no bounce");
        return health-p.get_health();
    };
    const int stone=land(8.5f,true,false),hay=land(13.5f,true,false),sneak=land(13.5f,true,true);
    ck(stone>=10&&hay>0&&hay<=stone*.25f&&sneak==hay,"hay reduces fall damage even sneaking");
    std::cout<<"PASS actual recipes, normal loot, axis, real fall stone HP="<<stone<<" hay HP="<<hay<<" sneak HP="<<sneak<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
