// Link with a complete native build from the source root:
//   python3 tools/link_mesh_fixture.py BUILD_DIR OUT_BINARY tests/integration/heathwatch_stage96.cpp
// Run from the build folder with a new disposable directory and optional world seed.
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Block_Entity.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/structures/Temple_Regions.h"
#include "world/survey/Ocean_Chart.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

using V=glm::ivec3;
using B=Block_Types;
namespace fs=std::filesystem;
using namespace std::chrono_literals;
static void check(bool p,const char* what){if(!p)throw std::runtime_error(what);}
static void load(Chunk_Manager& world,V p){
    const auto c=world.get_chunk_coords_for_world(p.x,p.y,p.z);
    const auto until=std::chrono::steady_clock::now()+40s;
    do{
        world.update_player_position(p.x+.5f,p.y+.5f,p.z+.5f);
        std::this_thread::sleep_for(8ms);
    }while(!world.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<until);
    check(world.is_chunk_loaded(c.x,c.y,c.z),"structure chunk did not load");
}
int main(int argc,char** argv) try{
    check(argc>=2&&argc<=4,"expected disposable directory [seed] [--locate-only]");
    const uint32_t seed=argc>=3?uint32_t(std::stoul(argv[2])):96;
    const bool search_only=argc==4&&std::string_view(argv[3])=="--locate-only";
    check(argc!=4||search_only,"unknown mode");
    check(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas setup");
    using namespace Temple_Regions;
    World_Generator old("Classic",seed,Dimension_Id::Overworld);
    old.set_generation_algorithm(9);old.set_classic_landmarks(true);
    check(!old.heathwatch_landmarks_enabled()&&!old.locate_heathwatch_landmark(0,0),"old V9 world sees new landmarks");
    auto gen=std::make_shared<World_Generator>("Classic",seed,Dimension_Id::Overworld);
    gen->set_generation_algorithm(9);gen->set_classic_landmarks(true);gen->set_heathwatch_landmarks(true);
    check(gen->heathwatch_landmarks_enabled()&&!gen->locate_heathwatch_landmark(INT32_MAX,0),"new V9 world or integer guard");
    const auto start=std::chrono::steady_clock::now();
    const auto hit=gen->locate_heathwatch_landmark(0,0);
    const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"SEARCH seed="<<seed<<" found="<<hit.has_value()<<" ms="<<ms<<std::endl;
    if(search_only)return 0;
    check(hit.has_value(),"no natural target within chart range for seed");
    const V base=*hit-V{heathwatch_entry_x,heathwatch_entry_y,heathwatch_entry_z};
    std::cout<<"SITE seed="<<seed<<" centre="<<base.x+24<<","<<base.z+24<<" base_y="<<base.y
             <<" entry="<<hit->x<<","<<hit->y<<","<<hit->z<<" search_ms="<<ms<<std::endl;
    check(gen->locate_heathwatch_landmark(hit->x,hit->z)==hit,"marker not reversible at entry");
    World_Generator nether("Classic",seed,Dimension_Id::Nether);
    nether.set_generation_algorithm(9);nether.set_heathwatch_landmarks(true);
    check(!nether.heathwatch_landmarks_enabled()&&!nether.locate_heathwatch_landmark(0,0),"wrong dimension placement");
    const V prize=base+V{24,12,12}, left=base+V{16,6,15},right=base+V{32,6,15};
    const auto guards=gen->nearby_heathwatch_spawners(base.x+24,base.y+7,base.z+14,26);
    check(guards.size()==2&&std::find(guards.begin(),guards.end(),left)!=guards.end()&&
          std::find(guards.begin(),guards.end(),right)!=guards.end(),"encounter plan points");
    check(old.nearby_heathwatch_spawners(left.x,left.y,left.z,26).empty(),"old save has spawner");
    const auto table=gen->temple_chest_info(prize.x,prize.y,prize.z);
    check(table&&table->kind==Temple_Kind::Heathwatch&&table->upper_prize&&table->hidden,"wrong treasure lookup");
    check(!old.temple_chest_info(prize.x,prize.y,prize.z),"old save got new loot table");
    for(const V p:{prize,left,right}){
        std::vector<uint32_t> a,b,c;
        const auto cx=floor_div(p.x,32),cy=floor_div(p.y,32),cz=floor_div(p.z,32);
        Generation_Overlay cpu(cx,cy,cz,a),gpu(cx,cy,cz,b,nullptr,nullptr,true),opted_out(cx,cy,cz,c);
        gen->place_temples_in_chunk(cpu);gen->place_temples_in_chunk(gpu);old.place_temples_in_chunk(opted_out);
        check(!a.empty()&&a==b&&c.empty(),"shared CPU/native GPU structure command stream disagrees");
    }
    const fs::path path(argv[1]);check(fs::create_directories(path),"disposable directory already exists");
    const World_File save(path/"world.json");
    {std::ofstream f(save.get_path());f<<R"JSON({"name":"Legacy","seed":31337,"generation_algorithm":9,"classic_landmarks":1})JSON";}
    World_Settings settings;
    settings.heathwatch_landmarks=true;
    check(save.load(settings)&&settings.generation_algorithm==9&&!settings.heathwatch_landmarks,"missing flag must stay off");
    settings.seed=seed;settings.heathwatch_landmarks=true;
    check(save.save(settings),"new settings save");
    settings.heathwatch_landmarks=false;
    check(save.load(settings)&&settings.heathwatch_landmarks&&settings.generation_algorithm==9,"new settings roundtrip");
    {
        Chunk_Manager world(1,false);
        world.set_world_generator(gen);world.set_world_storage(save,gen->get_storage_key());world.set_vertical_radius(1);
        load(world,prize);
        check(world.get_block_world(prize.x,prize.y,prize.z)==B::Chest,"wrong native generated chest");
        auto* entity=world.get_block_entity(prize.x,prize.y,prize.z);
        check(entity&&std::count_if(entity->slots.begin(),entity->slots.end(),[](const auto& i){return i.type==k_life_charm_item&&i.count==1;})==1,
              "life charm is not present exactly once");
        load(world,left);
        check(world.get_block_world(left.x,left.y,left.z)==B::Dungeon_Spawner,"west rune cage missing");
        load(world,right);
        check(world.get_block_world(right.x,right.y,right.z)==B::Dungeon_Spawner,"east rune cage missing");
    }
    std::cout<<"PASS generated CPU chunks, shared overlay, one relic, two cages, optional saved flag and negative region lookup"<<std::endl;
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
