#include "world/crafting/Soil_Cover.h"
#include "world/crafting/Crop_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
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
    const V p{8,240,8},m{18,240,8},up{0,1,0},east{1,0,0},covered{24,240,24};
    auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);
    auto wait=[&](auto good){
        auto end=std::chrono::steady_clock::now()+40s;
        while(!good()&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
        return good();
    };
    ck(wait([&]{return w.is_chunk_loaded(c.x,c.y,c.z);}),"resident");
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(get(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture edit");};
    for(auto s:{p,m,covered}){
        set(s+up,B::Air);set(s+east,B::Dirt);set(s+east+up,B::Air);
        set(s+V(0,1,1),B::Glowstone);
    }
    set(p,B::Grass);set(m,Mushroom_Growth::mycelium);set(covered,Mushroom_Growth::mycelium);
    set(covered+V(0,1,1),B::Air);set(covered+up,B::Stone);
    ck(!w.light_stable_for_simulation()&&!Soil_Cover::step(w,p,p+east),"pending light rejects mutation");
    ck(wait([&]{return w.light_stable_for_simulation();}),"resolved sky and block waves");
    ck(Soil_Cover::step(w,p,p+east)&&get(p+east)==B::Grass,"grass spreads");
    ck(Soil_Cover::step(w,m,m+east)&&get(m+east)==Mushroom_Growth::mycelium,"mycelium spreads");
    ck(!Soil_Cover::step(w,p,m+east),"out-of-range cannot overwrite");
    ck(Soil_Cover::step(w,covered,covered+east)&&get(covered)==B::Dirt,"dark covered soil decays");
    ck(!Soil_Cover::step(w,{100000,240,100000},{100001,240,100000}),"unknown source");
    // Actual paced owner path on a checkerboard of exposed valid soil.
    for(int z=2;z<30;++z)for(int x=2;x<30;++x){set({x,244,z},(x+z)%2==0?B::Grass:B::Dirt);set({x,245,z},B::Air);}
    ck(wait([&]{return w.light_stable_for_simulation();}),"patch stable");
    auto grass=[&]{int n=0;for(int z=2;z<30;++z)for(int x=2;x<30;++x)n+=get({x,244,z})==B::Grass;return n;};
    const int before=grass();
    Crop_Manager crops;
    for(int i=0;i<1000&&grass()==before;++i)for(int n=0;n<27;++n)crops.discover_stack_plants(.25f,w,{16,244,16});
    ck(grass()>before,"actual bounded natural spread");
    std::cout<<"PASS direct grass/mycelium spread, covered decay, pending and unknown guard, natural patch "<<before<<" -> "<<grass()<<"\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
