// Production-linked fixture. Run from the build assets with one new /tmp path.
// tools/link_mesh_fixture.py BUILD OUT tests/integration/cactus_contact_native.cpp
#include "mobs/village/Village_System.h"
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
        put(w,{8,240,8},B::Cactus);put(w,{12,240,8},B::Cactus);put(w,{16,240,8},B::Cactus);
        Village_System owner;
        owner.deserialize("VILLAGE_1 100\n"+
            row(11,{8.5f,241.001f,8.5f})+
            row(12,{12.5f,241.001f,8.5f},3,Status_Effect::Fire_Resistance)+
            row(13,{16.5f,241.001f,8.5f},2,Status_Effect::Resistance)+
            row(14,{8.5f,241.025f,8.5f})+
            row(15,{100000.5f,241.f,100000.5f}));
        owner.damage_environment(p,w,false);
        eq(owner,11,3,"cactus contact");
        eq(owner,12,3,"fire resistance does not protect from cactus");
        eq(owner,13,3.2f,"resistance once");
        eq(owner,14,4,"gap does not damage");
        owner.damage_environment({100000.5f,241.f,100000.5f},w,false);
        eq(owner,15,4,"unavailable resident");
        ck(Environment_Damage::cactus_body(w,{8.5f,241.001f,8.5f},.3f,1.8f)==1,"player body edge contact");
        Status_Effects e;e.apply(Status_Effect::Fire_Resistance,10,0);
        ck(Environment_Damage::contact_body(w,{8.5f,240.1f,8.5f},.3f,1.8f,e)==0,"cactus is not heat");
        std::cout<<"PASS actual cactus contact, heat immunity independent, ordinary resistance once, gap and unavailable body safe\n";
    });
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
