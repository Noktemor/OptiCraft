#include "physics/Lava_Fire.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using V=glm::ivec3;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void floor(Chunk_Block_Grid& g){for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)g.set(x,y,z,B::Stone);}
static void pool(Chunk_Block_Grid& g,int x,int z){
    g.set(x,7,z,B::Lava);
    for(const auto d:std::array<V,4>{{{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}})
        if(x+d.x>=0&&x+d.x<32)g.set(x+d.x,7,z+d.z,B::Stone);
}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::string mode=argv[1],rule=argv[3];auto root=fs::path(argv[2]);World_File f(root/"world.json");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        Chunk_Block_Grid g;ck(f.load_chunk(0,0,0,key,g),"saved grid");
        const bool enabled=rule=="on";
        // Flames may move to the adjacent fuel after the next fire wave.
        ck(enabled?(g.get(8,8,8)==B::Fire||g.get(9,8,8)==B::Fire||g.get(9,8,8)==B::Air):g.get(8,8,8)==B::Air&&g.get(9,8,8)==B(57),"dry wood ignition and disabled control");
        ck(g.get(16,8,8)==B::Air&&g.get(17,8,8)==B::Stone,"stone-only untouched");
        ck(g.get(25,8,8)==B::Oak_Slab&&Waterlogged::wet(get_block_props(B::Oak_Slab).shape,g.get_meta(25,8,8)),"waterlogged fuel protected");
        std::ifstream journal(root/"fires_superflat.txt");ck(bool(journal),"journal");int x,y,z,n;unsigned count=0;while(journal>>x>>y>>z>>n)++count;
        ck(enabled?count>0:count==0,"tracked fire owner");
        std::cout<<"PASS "<<rule<<" persisted ignition, inert stone, wet slab and fire journal "<<count<<"\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");
    World_Settings s;s.name="Lava ambient fire";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=14.5f;s.player_y=7.f;s.player_z=18.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
    if(rule=="off")s.game_rules.set(World_Game_Rules::Rule::Fire_Tick,false);
    if(rule=="random0")s.game_rules.random_tick_speed=0;
    ck(f.save(s),"settings");
    Chunk_Block_Grid g,neighbor;floor(g);floor(neighbor);
    pool(g,8,8);g.set(9,8,8,B(57));
    pool(g,16,8);g.set(17,8,8,B::Stone);
    pool(g,24,8);g.set(25,8,8,B::Oak_Slab);g.set_meta(25,8,8,Waterlogged::fill(0));
    // Protect the water pool from running into a nearby test.
    for(const auto d:std::array<V,3>{{{1,0,0},{0,0,1},{0,0,-1}}})g.set(25+d.x,8,8+d.z,B::Stone);
    if(mode=="native"){pool(g,31,16);neighbor.set(0,7,16,B::Stone);neighbor.set(0,8,16,B(57));}
    ck(f.save_chunk(0,0,0,key,g)&&f.save_chunk(1,0,0,key,neighbor)&&f.flush_chunks(key),"save pools");
    if(mode=="seed")return 0;
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);w.set_load_radius(2);
    for(int n=0;n<2000&&(!w.is_chunk_loaded(0,0,0)||!w.is_chunk_loaded(1,0,0));++n){w.update_player_position(14,7,14);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0)&&w.is_chunk_loaded(1,0,0),"resident");
    Fire_Simulation fire;
    const auto dry=[](V){return false;};const auto wet=[](V){return true;};
    ck(!Lava_Fire::tick(w,fire,{14,7,14},20,false,dry),"doFireTick gate");
    ck(!Lava_Fire::tick(w,fire,{14,7,14},19,true,dry),"tick budget");
    ck(!Lava_Fire::scan(w,fire,{0,0,0},1,wet),"rain gate");
    ck(!Lava_Fire::scan(w,fire,{1,0,0},1,dry),"palette skips no lava");
    ck(!Lava_Fire::scan(w,fire,{100,0,0},1,dry),"unloaded skipped");
    ck(Lava_Fire::scan(w,fire,{0,0,0},2,dry)==2,"two ignitions with budget");
    ck(w.get_block_world(8,8,8)==B::Fire&&w.get_block_world(31,8,16)==B::Fire,"local pool and seam fuel");
    ck(w.get_block_world(16,8,8)==B::Air&&w.get_block_world(24,8,8)==B::Air&&w.get_block_world(25,8,8)==B::Oak_Slab,"noncombustible/water controls");
    std::ostringstream out;fire.save(out);std::string rows=out.str();ck(std::count(rows.begin(),rows.end(),'\n')==2,"tracked ownership");
    std::cout<<"PASS native budget, rain and rule, palette, local and seam ignition, wet and inert controls\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
