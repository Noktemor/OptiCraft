// Run from the source root after linking to the exact Release objects:
// python3 tools/link_mesh_fixture.py ../build ../proof/dune_worn_world tests/integration/dune_worn_world.cpp
// ../proof/dune_worn_world /path/to/new-disposable-directory
#include "entities/hostile/Hostile_Mob.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Mobs_Update.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
namespace {
void check(bool ok,const char* error){if(!ok)throw std::runtime_error(error);}
constexpr float radius=3.f;
using H=Hostile_Kind;
struct Counts{unsigned zombies=0,dune=0;};
Counts snapshot(const Mobs_Update& mobs,const Chunk_Manager& chunks,const World_Generator& gen,
                bool validate,bool emit){
    std::ostringstream out;mobs.save_wild(out);
    std::istringstream in(out.str());
    std::string header;std::getline(in,header);
    check(header==Wild_Mob_Save::v9_magic||header==Wild_Mob_Save::magic,"unexpected owned wild save");
    Counts c;
    std::string line;
    while(std::getline(in,line)){
        std::istringstream row(line);
        Wild_Mob_Save::Record r;
        check(Wild_Mob_Save::read(row,r,header==Wild_Mob_Save::magic?10:9),"invalid owned wild record");
        if(r.group!=Wild_Mob_Save::Group::Hostile)continue;
        if(r.kind==unsigned(H::Zombie))++c.zombies;
        if(r.kind!=unsigned(H::DuneWorn))continue;
        ++c.dune;
        if(validate){
            const glm::ivec3 p(glm::floor(r.position));const auto k=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
            const unsigned light=chunks.get_packed_light_world(p.x,p.y,p.z);
            const int h=gen.get_height(p.x,p.z);
            check(chunks.is_chunk_loaded(k.x,k.y,k.z)&&gen.try_biome_id(p.x,p.y-1,p.z)==Biome_Id::Desert&&
                (light>>4)==15&&std::abs(p.y-1-h)<=1,"dune mob did not belong to loaded natural sky-lit Desert surface");
            if(emit)std::cout<<"dune at "<<r.position.x<<' '<<r.position.y<<' '<<r.position.z
                <<" terrain="<<h<<" sky="<<(light>>4)<<" block="<<(light&15)<<'\n';
        }
    }
    return c;
}
bool suitable(const World_Generator& g,int x,int z,bool desert){
    const auto b=g.surface_biome_id(x,z);
    if((desert&&b!=Biome_Id::Desert)||(!desert&&b!=Biome_Id::Plains))return false;
    const int h=g.get_height(x,z);
    if(h<68||h%32<5||h%32>27)return false;
    for(int dz=-3;dz<=3;++dz)for(int dx=-3;dx<=3;++dx){
        if(g.surface_biome_id(x+dx,z+dz)!=b||std::abs(g.get_height(x+dx,z+dz)-h)>2)return false;
    }
    return true;
}
glm::vec3 select(const World_Generator& g,bool desert){
    const int px=desert?230:0,pz=desert?-1282:0;
    for(int d=0;d<=384;d+=8)
        for(int z=pz-d;z<=pz+d;z+=8)for(int x=px-d;x<=px+d;x+=8)
            if((std::abs(z-pz)==d||std::abs(x-px)==d)&&suitable(g,x,z,desert))
                return {x+.5f,float(g.get_height(x,z)+1),z+.5f};
    throw std::runtime_error(desert?"natural Desert site not found":"natural Plains site not found");
}
void ready(Chunk_Manager& w,const World_Generator& g,glm::vec3 center){
    for(int i=0;i<2500;++i){
        w.update_player_position(center.x,center.y,center.z);
        bool loaded=true;
        for(int z=int(std::floor(center.z))-3;z<=int(std::floor(center.z))+3&&loaded;++z)
            for(int x=int(std::floor(center.x))-3;x<=int(std::floor(center.x))+3&&loaded;++x){
                const int y=g.get_height(x,z);
                const auto k=w.get_chunk_coords_for_world(x,y,z);
                loaded=w.is_chunk_loaded(k.x,k.y,k.z)&&g.try_biome_id(x,y,z).has_value()&&
                    (w.get_packed_light_world(x,y+2,z)>>4)==15;
            }
        if(loaded)return;
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    throw std::runtime_error("natural terrain/sky residency timeout");
}
}
int main(int argc,char** argv)try{
    check(argc==2,"expected unused fixture directory");
    auto& ar=Atlas_Registry::get_instance();check(ar.load_all("assets/atlases",false)>0,"missing atlas assets");
    const auto* atlas=ar.get_atlas("blocks_main");check(atlas,"missing blocks_main atlas");
    const auto path=std::filesystem::absolute(argv[1]);check(!std::filesystem::exists(path),"refuse existing path");
    std::filesystem::create_directories(path);
    std::filesystem::create_directory_symlink(std::filesystem::absolute("assets"),path/"assets");
    std::filesystem::current_path(path);
    auto gen=std::make_shared<World_Generator>("Classic",1234,Dimension_Id::Overworld);gen->set_generation_algorithm(9);
    const auto desert=select(*gen,true),plains=select(*gen,false);
    World_Settings settings;settings.seed=1234;settings.generation_algorithm=9;
    World_File terrain(path/"world.json");check(terrain.save(settings),"save fixture settings");
    Chunk_Manager world(1,false);world.set_world_generator(gen);world.set_world_storage(terrain,gen->get_storage_key());
    world.set_texture_atlas(*atlas);world.set_vertical_radius(2);
    const int difficulty=3;
    const unsigned quota=hostile_stats(H::Zombie).min_count*difficulty;
    check(quota>2,"fixture requires quota above dune cap");
    auto lane=[&](glm::vec3 p,bool night,bool hot){
        ready(world,*gen,p);
        Mob_Player_View view;view.position=p;view.spawn_radius=radius;
        view.night=night;view.sky_brightness=night?0.f:1.f;view.difficulty=difficulty;
        view.survival=false; view.visibility_factor=0.f;
        Dropped_Item_Manager drops;Mobs_Update mobs;mobs.set_hostiles_enabled(true);
        for(unsigned i=0;i<50;++i){
            mobs.update_tick(0.f,view,world,drops);
            const auto c=snapshot(mobs,world,*gen,hot&&night,false);
            check(c.dune<=2&&c.dune+c.zombies<=(night?quota:unsigned(hostile_stats(H::Zombie).min_count)),
                  "ordinary zombie quota or dune cap exceeded");
        }
        const auto final=snapshot(mobs,world,*gen,hot&&night,false);
        if(hot&&night&&final.dune==2&&final.zombies+final.dune==quota)
            return snapshot(mobs,world,*gen,true,true);
        return final;
    };
    bool saturated=false;
    for(int i=0;i<64&&!saturated;++i){
        const auto c=lane(desert,true,true);saturated=c.dune==2&&c.zombies==quota-2;
        if(saturated)std::cout<<"Desert night: dune="<<c.dune<<" ordinary="<<c.zombies<<" quota="<<quota<<'\n';
    }
    check(saturated,"natural hot Desert never filled both shared quotas");
    const auto day=lane(desert,false,true);check(day.dune==0,"dune spawned at daytime");
    const auto control=lane(plains,true,false);
    check(control.dune==0&&control.zombies==quota,"nighttime Plains must reach an ordinary zombie-only quota");
    std::cout<<"PASS unedited V9 Desert at "<<desert.x<<' '<<desert.y<<' '<<desert.z
      <<"; day dune="<<day.dune<<" ordinary="<<day.zombies
      <<"; night Plains at "<<plains.x<<' '<<plains.y<<' '<<plains.z<<" ordinary="<<control.zombies<<'\n';
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
