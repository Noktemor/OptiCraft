#include "mobs/village/Village_System.h"
#include "mobs/navigation/Navigation_System.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
struct Actor{std::string type;uint64_t id;glm::vec3 p;float hp;};
static Actor record(const Village_System& v){
    std::istringstream in(v.serialize());std::string line;
    while(std::getline(in,line)){
        if(!line.starts_with("R ")&&!line.starts_with("G "))continue;
        std::istringstream r(line);Actor a{};r>>a.type>>a.id>>a.p.x>>a.p.y>>a.p.z;
        if(a.type=="R"){float tmp;for(int i=0;i<10;++i)r>>tmp;r>>a.hp;}
        else {glm::vec3 home;r>>home.x>>home.y>>home.z>>a.hp;}
        ck(bool(r),"valid persistent actor");return a;
    }throw std::runtime_error("actor lost");
}
int main(int argc,char** argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=std::filesystem::path(argv[1]);ck(!std::filesystem::exists(path)&&std::filesystem::create_directories(path),"fresh world");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
    World_File file(path/"world.json");ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);
    const auto key=gen->get_storage_key();Chunk_Block_Grid blocks;for(int x=0;x<32;++x)for(int z=0;z<32;++z)blocks.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,key,blocks)&&file.flush_chunks(key),"floor");
    Chunk_Manager world(1,false);world.set_world_generator(gen);world.set_world_storage(file,key);world.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));world.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+30s;
    while(!world.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){world.update_player_position(16.5f,705,16.5f);std::this_thread::sleep_for(8ms);}
    ck(world.is_chunk_loaded(0,22,0),"resident floor");
    const std::array<const char*,4> fixtures{
        "VILLAGE_1 2\nR 1 16.5 705 11.5 1 0 0 0 0 0 0 0 0 600 20 0\n",
        "VILLAGE_1 2\nR 1 16.5 705 11.5 0 0 0 0 0 0 0 0 0 100 20 0\n",
        "VILLAGE_1 2\nG 1 16.5 705 11.5 16.5 705 11.5 100 \"\" 1\n",
        "VILLAGE_1 2\nG 1 16.5 705 11.5 16.5 705 11.5 4 \"\" 2\n"};
    const std::array heights{1.88f,1.88f*.55f,2.75f,1.9f};
    for(size_t n=0;n<fixtures.size();++n){
        Village_System v;v.deserialize(fixtures[n]);Mob_Nav::System nav;
        auto before=record(v);const auto center=before.p+glm::vec3(0,heights[n]*.5f,0);const auto eye=center+glm::vec3(0,0,5);
        if(n==0){
            ck(v.aim(eye,{0,0,-1},6)>=0.f,"aim actual trader");
            std::string feedback;ck(v.interact(true,false,eye,{},true,feedback)&&v.trade_open(),"trade retains priority");
            v.close_trade();
        }
        auto hit=v.trace_fishing_living(eye,{0,0,-6},1,world);ck(hit&&hit->living&&hit->id,"actual contact");
        auto id=hit->id;ck(v.hooked_living_center(id,eye,32,world).has_value(),"stable id");
        ck(!v.reel_fishing_living(id,eye+glm::vec3(0,0,50),32,world),"range");
        const auto wall=glm::ivec3(glm::floor((eye+center)*.5f));
        ck(world.set_block_world(wall.x,wall.y,wall.z,B::Stone,0),"wall");
        ck(!v.trace_fishing_living(eye,{0,0,-6},1,world)&&!v.hooked_living_center(id,eye,32,world)&&!v.reel_fishing_living(id,eye,32,world),"wall rejects contact");
        ck(world.set_block_world(wall.x,wall.y,wall.z,B::Air,0),"remove wall");
        ck(v.reel_fishing_living(id,eye,32,world),"valid pull");
        for(int i=0;i<7;++i)v.tick(.05f,{16.5f,705,19.5f},false,world,nav,{},[](glm::vec3,float,float){return false;},1.f,nullptr,false,false);
        const auto after=record(v);ck(after.id==before.id&&after.hp==before.hp&&after.p.z>before.p.z+.15f&&std::abs(after.p.y-705.f)<.01f,"same actor moved on floor without damage");
        auto save=v.serialize();v.deserialize(save);
        ck(!v.hooked_living_center(id,eye,32,world)&&!v.reel_fishing_living(id,eye,32,world),"stale visual id rejected on reload");
        const auto loaded=record(v);ck(loaded.id==before.id&&loaded.hp==before.hp&&loaded.p==after.p,"saved position, health, resident id");
        std::cout<<"PASS village case "<<n<<" pull "<<after.p.z-before.p.z<<" HP "<<after.hp<<"\n";
    }
    std::cout<<"PASS four village owner types, wall, range, stable save ID, old visual ID retired, trading priority.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
