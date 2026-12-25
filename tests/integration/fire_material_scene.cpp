#include "physics/Fire_Simulation.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void catalogue(){
    for(unsigned i=225;i<=256;++i)ck(Fire_Simulation::flammable(B(i)),"wood stairs/slabs");
    for(unsigned i=265;i<=385;i+=8){ck(Fire_Simulation::flammable(B(i))&&Fire_Simulation::flammable(B(i+1)),"wood fences/gates");for(unsigned j=2;j<8;++j)ck(!Fire_Simulation::flammable(B(i+j)),"other wood devices not consumed");}
    for(unsigned i:{126,127,393,394,396,397,399,400,402,403,1115,1116,1117,1118,1119,1134,1135,1161,1162,1166,1167,1172,1173,82,83,84,85,86,106,110,1055,182,183,184,185,186,187,188,37,38})ck(!Fire_Simulation::flammable(B(i)),"inert masonry/items/aquatic");
    for(unsigned i:{15,17,56,57,58,124,128,133,209,220,261,412,476,1153,1288,1319,1320,1344})ck(Fire_Simulation::flammable(B(i)),"material controls");
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");catalogue();
    std::string mode=argv[1];fs::path root=argv[2];World_File f(root/"world.json");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        Chunk_Block_Grid g;ck(f.load_chunk(0,0,0,key,g),"saved section");ck(g.get(5,7,4)!=B::Oak_Stairs,"dry wood consumed");
        ck(g.get(11,7,4)==B(126),"stone stairs survived");ck(g.get(18,7,3)==B::Oak_Slab&&Waterlogged::wet(get_block_props(B::Oak_Slab).shape,g.get_meta(18,7,3)),"wet slab retained");
        std::cout<<"PASS saved dry wood consumed, stone stair and submerged slab survived\n";return 0;
    }
    ck((mode=="seed"||mode=="native")&&fs::create_directories(root),"fresh root");
    World_Settings s;s.name="Material aware fire";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=12.5f;s.player_y=7.f;s.player_z=18.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"settings");
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)g.set(x,y,z,B::Stone);
    const std::array<glm::ivec3,3> fires{{{4,7,4},{12,7,4},{18,7,4}}};
    for(auto p:fires)g.set(p.x,p.y,p.z,B::Fire);
    g.set(5,7,4,B::Oak_Stairs);
    g.set(11,7,4,B(126));g.set(13,7,4,B(57));
    g.set(18,7,3,B::Oak_Slab);g.set_meta(18,7,3,Waterlogged::fill(0));g.set(19,7,4,B(57));
    // Enclose the logged slab on the other sides; fuel next to fire is dry.
    g.set(17,7,3,B::Stone);g.set(19,7,3,B::Stone);g.set(18,7,2,B::Stone);
    ck(f.save_chunk(0,0,0,key,g)&&f.flush_chunks(key),"seed");
    std::ostringstream records;for(auto p:fires)records<<p.x<<' '<<p.y<<' '<<p.z<<" 60\n";
    if(mode=="seed"){std::ofstream out(root/"fires_superflat.txt");out<<records.str();ck(bool(out),"records");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int n=0;n<2000&&!w.is_chunk_loaded(0,0,0);++n){w.update_player_position(12,7,12);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    ck(Fire_Simulation::burnable_at({5,7,4},w)&&!Fire_Simulation::burnable_at({11,7,4},w)&&!Fire_Simulation::burnable_at({18,7,3},w),"material/metadata predicate");
    Fire_Simulation fire;std::istringstream input(records.str());fire.load(input);
    for(int n=0;n<4;++n)fire.tick(.25f,w);
    ck(w.get_block_world(5,7,4)==B::Fire,"dry stairs spread");ck(w.get_block_world(11,7,4)==B(126),"stone untouched");ck(w.get_block_world(18,7,3)==B::Oak_Slab,"wet wood untouched");
    std::cout<<"PASS canonical material catalogue, exact deterministic spread and waterlogging\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
