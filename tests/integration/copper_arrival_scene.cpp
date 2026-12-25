#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/crafting/Double_Flower.h"
#include "world/logic/Logic_Manager.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <map>
#include <stdexcept>
#include <thread>
using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
namespace F=Double_Flower;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static constexpr V machines[]={{14,7,3},{14,7,4},{48,7,8},{-17,7,8}};
static constexpr V lamps[]={{20,7,3},{49,7,12},{-16,7,12}};
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const bool verify=argc==3&&std::string_view(argv[1])=="verify";
    const auto path=std::filesystem::path(argv[verify?2:1]);if(!verify)ck(!std::filesystem::exists(path)&&std::filesystem::create_directories(path),"fresh world");
    World_Settings s;s.name="Resident copper arrival";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    s.game_mode="survival";s.has_player_position=true;s.player_x=6.5f;s.player_y=7.f;s.player_z=16.5f;
    World_File f(path/"world.json");if(!verify)ck(f.save(s),"world");else ck(f.load(s),"loaded");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(2,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(2);w.set_vertical_radius(2);
    std::map<std::tuple<int,int,int>,int> arrived;
    w.set_copper_arrival_listener([&](V p,B type,uint8_t){
        ck(Logic_Manager::arrival_candidate(type),"only valid copper candidates");
        ++arrived[{p.x,p.y,p.z}];
    });
    auto loaded=[&]{
        for(V p:machines){auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);if(!w.is_chunk_loaded(c.x,c.y,c.z))return false;}
        return true;
    };
    auto deadline=std::chrono::steady_clock::now()+40s;
    while(!loaded()&&std::chrono::steady_clock::now()<deadline){w.update_player_position(6.5f,7,16.5f);std::this_thread::sleep_for(5ms);}
    ck(loaded(),"all target sections resident");
    auto at=[&](V p){return w.get_block_world(p.x,p.y,p.z);};
    auto put=[&](V p,B t,uint8_t meta=0){if(at(p)!=t||w.get_block_meta_world(p.x,p.y,p.z)!=meta)ck(w.set_block_world(p.x,p.y,p.z,t,meta),"block transaction");};
    if(verify){
        for(V p:machines){
            const auto* e=w.get_block_entity(p.x,p.y,p.z);ck(e&&e->slots[0].count==1,"one of two doses consumed; second growth rejected");
            ck(at(p+V(1,0,0))==F::long_grass&&at(p+V(1,1,0))==F::other(F::long_grass),"both growth cells");
            ck(arrived[{p.x,p.y,p.z}]==1,"one native admission on fresh reload");
        }
        for(V p:lamps){
            ck(at(p)==B::Copper_Lamp_On,"already powered saved lamp wakes without player approaching");
            ck(arrived[{p.x,p.y,p.z}]==1,"lamp admission exactly once");
        }
        std::cout<<"PASS four dispensers and three lamps beyond the old discovery cube; checkpoint and native admission once\n";return 0;
    }
    for(V p:machines){
        put(p+V(1,-1,0),B::Grass);put(p+V(1,1,0),B::Air);put(p+V(1,0,0),B::Tall_Grass);
        put(p-V(1,0,0),B::Air);put(p,B::Copper_Dispenser,1);
        auto* e=w.get_block_entity(p.x,p.y,p.z);ck(e,"machine owner");e->slots[0]={B::Bone_Meal,2};
    }
    for(V p:lamps){put(p,B::Copper_Lamp);put(p+V(1,0,0),B::Copper_Cell);}
    ck(w.save_all(),"fixture save");
    std::cout<<"PASS four machines at signed and remote section positions, three saved powered lamps\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
