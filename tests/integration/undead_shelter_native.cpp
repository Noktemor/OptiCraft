#include "entities/hostile/Hostile_Mob.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <filesystem>
#include <chrono>
#include <iostream>
#include <thread>
#include <stdexcept>
using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z){c.set(x,0,z,B::Stone);if(x>=12&&x<=27&&z>=4&&z<=28)c.set(x,4,z,B::Stone);}
    ck(f.save_chunk(0,22,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"platform");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto end=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<end){w.update_player_position(16,705,14);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,22,0),"resident");
    auto* chunk=w.get_chunk(0,22,0);
    // Exact deterministic sky values for native behavior; real renderer scene uses computed light.
    for(int z=0;z<32;++z)for(int x=0;x<32;++x)for(int y=1;y<=3;++y)chunk->set_sky_light(x,y,z,x>=12&&x<=27&&z>=4&&z<=28?0:15);
    Hostile_Context sun;sun.allow_daylight_burning=true;sun.daylight_strength=1.f;sun.player_alive=false;
    setenv("OPTICRAFT_CMDFILE","fixture",1);
    for(auto kind:{Hostile_Kind::Zombie,Hostile_Kind::Skeleton}){
        Hostile_Mob mob(kind,"Seeking", {8.5f,705.001f,kind==Hostile_Kind::Zombie?10.5f:18.5f},2,false);Mob_Nav::System nav;
        for(int i=0;i<150;++i){nav.tick(w,mob.get_position());mob.update(.05f,w,sun,&nav);std::this_thread::sleep_for(1ms);}
        const auto at=mob.get_position();const float hp=mob.get_health();
        std::cout<<"shelter kind="<<int(kind)<<" x="<<at.x<<" y="<<at.y<<" hp="<<hp<<" fire="<<mob.daylight_fire()<<'\n';
        ck(at.x>=12.f&&at.x<28.f&&hp>9.f&&!mob.daylight_fire(),"reaches roof alive with fire stopped");
        for(int i=0;i<60;++i)mob.update(.05f,w,sun,&nav);
        ck(glm::distance(at,mob.get_position())<.2f&&mob.get_health()==hp,"stays sheltered without ongoing damage");
        if(kind==Hostile_Kind::Skeleton){
            Hostile_Context target=sun;target.player_alive=true;target.player_targetable=true;target.player_seen=true;target.player_position={5.5f,705.001f,at.z};
            bool fired=false;for(int i=0;i<60;++i)fired|=mob.update(.05f,w,target,&nav).throw_potion;
            ck(fired&&glm::distance(at,mob.get_position())<.2f,"archer attacks from shelter without leaving it");
        }
        Hostile_Context night=sun;night.daylight_strength=0.f;night.player_alive=true;night.player_targetable=true;night.player_seen=true;night.player_position={5.5f,705.001f,at.z};
        bool fired=false;for(int i=0;i<80;++i){nav.tick(w,mob.get_position());fired|=mob.update(.05f,w,night,&nav).throw_potion;std::this_thread::sleep_for(1ms);}
        ck(kind==Hostile_Kind::Skeleton?fired:mob.get_position().x<at.x-.6f,"normal pursuit or archer attack resumes after sunset");
    }
    Sun_Shelter::State search;search.start({0,0,0});unsigned checked=0;search.search({0,0,0},.05f,[&](glm::vec3){++checked;return false;});ck(checked<=3*Sun_Shelter::budget,"bounded search");
    std::cout<<"PASS zombie/skeleton real navigation to shade, stop burning, resume pursuit, bounded search\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
