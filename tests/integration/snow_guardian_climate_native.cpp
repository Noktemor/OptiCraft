// Production-linked fixture. Run from the build assets with one new /tmp path.
// tools/link_mesh_fixture.py BUILD OUT tests/integration/snow_guardian_climate_native.cpp
#include "mobs/village/Village_System.h"
#include "mobs/village/Snow_Guardian_Climate.h"
#include "entities/effects/Environment_Damage.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <cmath>
namespace fs=std::filesystem;
using B=Block_Types;
using V=glm::ivec3;
using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
static std::string row(unsigned id,glm::vec3 pos,unsigned built=2,
                       std::optional<Status_Effect> effect={}){
    Status_Effects effects;
    if(effect)effects.apply(*effect,120.f,0);
    std::ostringstream s;
    s<<"G "<<id<<' '<<pos.x<<' '<<pos.y<<' '<<pos.z<<' '<<pos.x<<' '<<pos.y<<' '<<pos.z<<' '
     <<(built==1?100:4)<<' '<<std::quoted(effects.serialize())<<' '<<built<<'\n';
    return s.str();
}
static float hp(const Village_System& v,unsigned id){
    std::istringstream doc(v.serialize());std::string line;
    while(std::getline(doc,line)){
        std::istringstream fields(line);char kind;unsigned who;
        if(!(fields>>kind>>who)||kind!='G'||who!=id)continue;
        float value=0.f;
        for(int i=0;i<7;++i)ck(bool(fields>>value),"golem HP row");
        return value;
    }
    return 0.f; // dead actors are not serialized
}
static void eq(const Village_System& v,unsigned id,float expected,const char* reason){
    const float actual=hp(v,id);
    if(std::abs(actual-expected)>.001f){
        std::cerr<<"id="<<id<<" expected="<<expected<<" actual="<<actual<<"\n";
        throw std::runtime_error(reason);
    }
}
static void put(Chunk_Manager& w,V v,B type,uint8_t meta=0){
    ck(w.is_chunk_loaded(w.get_chunk_coords_for_world(v.x,v.y,v.z).x,
                         w.get_chunk_coords_for_world(v.x,v.y,v.z).y,
                         w.get_chunk_coords_for_world(v.x,v.y,v.z).z),"fixture exact cell");
    if(w.get_block_world(v.x,v.y,v.z)!=type||w.get_block_meta_world(v.x,v.y,v.z)!=meta)
        ck(w.set_block_world(v.x,v.y,v.z,type,meta),"fixture edit");
}
static void ready(Chunk_Manager& w,glm::vec3 p){
    const auto c=w.get_chunk_coords_for_world(int(p.x),int(p.y),int(p.z));
    const auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){
        w.update_player_position(p.x,p.y,p.z);
        std::this_thread::sleep_for(5ms);
    }
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"exact guardian body chunk ready");
}
template<class Fn> static void fixture(fs::path path,Dimension_Id dim,Biome_Id biome,Fn&& use){
    ck(fs::create_directories(path),"new world dir");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension=dim==Dimension_Id::Superflat?"superflat":"single_biome";s.biome=biome_name(biome);
    World_File f(path/"world.json");ck(f.save(s),"new world settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,dim);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);g->set_biome(biome);
    Chunk_Manager w(1,false);
    w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    constexpr glm::vec3 center{12.5f,240.f,8.5f};
    ready(w,center);
    for(int x=6;x<=24;++x)for(int y=240;y<=245;++y)
        put(w,{x,y,8},B::Air);
    use(w,center);
}
int main(int argc,char** argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets and fresh path");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"refuse existing fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    fixture(path/"flat",Dimension_Id::Superflat,Biome_Id::Plains,[](Chunk_Manager& w,glm::vec3 p){
        put(w,{8,240,8},B::Water,0);
        put(w,{10,240,8},B::Water,0);
        put(w,{12,244,8},static_cast<B>(260));// transparent solid roof protects
        put(w,{16,240,8},B::Water,0);
        put(w,{18,240,8},B::Oak_Slab,128); // actual waterlogged top gap of bottom slab
        put(w,{20,240,8},B::Water,7); // shallow flow, toes above surface
        put(w,{22,240,8},B::Water,0);
        Village_System owner;
        owner.deserialize("VILLAGE_1 100\n"+
            row(11,{6.5f,240.f,8.5f})+
            row(12,{8.5f,240.f,8.5f})+
            row(13,{10.5f,240.f,8.5f},3,Status_Effect::Fire_Resistance)+
            row(14,{12.5f,240.f,8.5f})+
            row(15,{14.5f,240.f,8.5f})+
            row(16,{16.5f,240.f,8.5f},1)+
            row(17,{18.5f,240.55f,8.5f})+
            row(18,{20.5f,240.90f,8.5f})+
            row(19,{22.5f,240.f,8.5f},2,Status_Effect::Resistance)+
            row(20,{100000.5f,240.f,100000.5f}));
        ck(owner.golem_count()==10,"all actors loaded");
        owner.damage_environment(p,w,false);
        eq(owner,11,4,"dry neutral");
        eq(owner,12,3,"source water one pulse");
        eq(owner,13,3,"unmasked/fire resistant still wet");
        eq(owner,14,4,"roof/dry");
        eq(owner,15,4,"open/dry");
        eq(owner,16,100,"iron unaffected by water");
        eq(owner,17,3,"real logged slab gap");
        eq(owner,18,4,"above shallow waterline");
        eq(owner,19,3.2f,"ordinary resistance applied once");
        // Wait for the nonblocking saved-roof proof to become available;
        // an early storage Busy intentionally refuses rain exposure.
        const auto rain_deadline=std::chrono::steady_clock::now()+10s;
        while((!w.precipitation_open_column({6,241,8})||!w.precipitation_open_column({14,241,8}))&&
              std::chrono::steady_clock::now()<rain_deadline){
            w.update_player_position(p.x,p.y,p.z);std::this_thread::sleep_for(10ms);
        }
        ck(w.world_generator()->try_biome_id(6,241,8)==Biome_Id::Plains,"actual rain biome");
        ck(w.precipitation_open_column({6,241,8})&&w.precipitation_open_column({14,241,8}),"confirmed open precipitation columns");
        ck(!w.precipitation_open_column({12,241,8}),"confirmed glass roof");
        ck(Environment_Damage::doused(w,{6.5f,240.f,8.5f},1.9f,true),"actual open wet predicate");
        ck(!Environment_Damage::doused(w,{12.5f,240.f,8.5f},1.9f,true),"actual dry roof predicate");
        owner.damage_environment(p,w,true);
        eq(owner,11,3,"open rain");
        eq(owner,12,2,"water plus rain only one pulse");
        eq(owner,13,2,"water/rain through fire resistance");
        eq(owner,14,4,"transparent solid roof blocks rain");
        eq(owner,15,3,"open rain control");
        eq(owner,16,100,"iron unaffected by rain");
        eq(owner,19,2.4f,"wet plus rain resistance once");
        owner.damage_environment({100000.5f,240.f,100000.5f},w,true);
        eq(owner,20,4,"unavailable exact body undamaged");
        std::cout<<"PASS actual neutral waters, waterlogged slab, shallow line, exposed rain/glass roof, resistor, iron, unavailable body\n";
    });
    fixture(path/"desert",Dimension_Id::Single_Biome,Biome_Id::Desert,[](Chunk_Manager& w,glm::vec3 p){
        put(w,{12,240,8},B::Water,0);
        Village_System owner;owner.deserialize("VILLAGE_1 100\n"+
            row(31,{8.5f,240.f,8.5f})+
            row(32,{10.5f,240.f,8.5f},3,Status_Effect::Fire_Resistance)+
            row(33,{12.5f,240.f,8.5f},2,Status_Effect::Fire_Resistance)+
            row(34,{14.5f,240.f,8.5f},1));
        owner.damage_environment(p,w,true);
        eq(owner,31,3,"hot palette dry melt");
        eq(owner,32,4,"heat resistance, no desert rain");
        eq(owner,33,3,"heat resistance doesn't protect water");
        eq(owner,34,100,"iron unaffected by heat");
        for(int i=0;i<3;++i)owner.damage_environment(p,w,false);
        eq(owner,31,0,"four pulses finish snow guardian");
        eq(owner,32,4,"resistant remains alive");
        eq(owner,33,0,"wet guardian finishes");
        eq(owner,34,100,"iron still unchanged");
        std::cout<<"PASS actual Desert melts, heat resistance only climate, four pulses, iron unaffected\n";
    });
    fixture(path/"snowy",Dimension_Id::Superflat,Biome_Id::Snowy_Taiga,[](Chunk_Manager& w,glm::vec3 p){
        Village_System owner;owner.deserialize("VILLAGE_1 100\n"+row(41,{8.5f,240.f,8.5f}));
        ck(w.world_generator()->try_biome_id(8,241,8)==Biome_Id::Snowy_Taiga,"known snowy climate");
        owner.damage_environment(p,w,true);eq(owner,41,4,"snowfall not liquid rain");
        std::cout<<"PASS snowy biome precipitation does not melt\n";
    });
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
