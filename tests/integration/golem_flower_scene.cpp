#include "mobs/village/Village_System.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include <chrono>
#include <thread>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
namespace fs=std::filesystem;
using B=Block_Types;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V player{10.5f,705,16.5f};
static std::string actors(bool child,bool remote=false){
    std::ostringstream out;
    out<<"VILLAGE_1 100\nG 41 10.5 705 10.5 10.5 705 10.5 100 \"\" 1\n";
    out<<"R 1 "<<(remote?23.5f:12.5f)<<" 705 10.5 0 0 0 0 0 0 0 0 0 "<<(child?0:600)<<" 20 100\n";
    return out.str();
}
static unsigned flower_draws(Village_System& v){
    unsigned count=0;Mob::GL_Entity_Sink sink=[&](Mob::GL_Draw&& d){
        if(d.model&&d.model->has_animation("Offer")){
            ck(d.model->get_bones().size()==7,"compatible offering rig");
            ++count;
        }
    };
    Mob::Scoped_GL_Entity_Sink scoped(sink);const Shader unused;
    v.render(unused,glm::mat4(1.f),glm::mat4(1.f),1.f);
    return count;
}
static void model(){
    Mob base,offer;ck(base.load("assets/mobs/iron_golem.glb")&&offer.load("assets/mobs/iron_golem_flower.glb"),"real GLB loader");
    ck(base.model_asset()->get_bones().size()==offer.model_asset()->get_bones().size()&&offer.has_animation("Offer"),"base rig plus gesture");
    const auto a=base.model_asset()->vulkan_asset(),b=offer.model_asset()->vulkan_asset();
    ck(a&&b&&b->vertices.size()==a->vertices.size()+8*24,"separate eight cuboids for flower");
    const int joint=offer.bone_index("Front.R");ck(joint>=0,"right fist joint");
    for(size_t i=a->vertices.size();i<b->vertices.size();++i)ck(b->vertices[i].joints[0]==joint&&b->vertices[i].weights[0]==1.f,"flower weighted to right arm only");
    // Compare wrist rest and raised positions from the actual sampled clip.
    const std::array<int,1> bones{joint};std::array<glm::mat4,1> rest{},raised{};
    offer.play_animation("Offer",false);
    ck(offer.sample_joint_transforms(bones,0,{0,0,0},0,rest)&&offer.sample_joint_transforms(bones,2,{0,0,0},0,raised),"actual pose samples");
    const auto p=rest[0]*glm::vec4(0,-1.13f,0,1),q=raised[0]*glm::vec4(0,-1.13f,0,1);
    ck(q.y>p.y+.7f&&std::abs(q.z-p.z)>.7f,"fist actually lifts forward");
    std::cout<<"PASS actual GLB compatible rig and "<<(b->vertices.size()-a->vertices.size())<<" independently arm-weighted prop vertices\n";
}
static void native(Chunk_Manager& w){
    const auto advance=[&](Village_System& v,Mob_Nav::System& nav,unsigned ticks,const std::vector<V>& enemies={},bool thunder=false){
        for(unsigned i=0;i<ticks;++i)v.tick(.05f,player,false,w,nav,enemies,[](V,float,float){return false;},1.f,nullptr,true,thunder);
    };
    {
        Village_System v;v.deserialize(actors(true));Mob_Nav::System nav;
        advance(v,nav,1);ck(flower_draws(v)==1,"resident child gets offering model");
        advance(v,nav,12);ck(flower_draws(v)==1,"gesture persists");
        advance(v,nav,1,{{10.5f,705,12.5f}});ck(flower_draws(v)==0,"threat aborts immediately");
        advance(v,nav,20);ck(flower_draws(v)==0,"cannot spam after interruption");
        ck(v.golem_count()==1&&v.resident_count()==1,"no duplicate creatures");
    }
    {
        Village_System v;v.deserialize(actors(true));Mob_Nav::System nav;
        advance(v,nav,1);ck(flower_draws(v)==1,"second independent fixture");
        advance(v,nav,1,{},true);ck(flower_draws(v)==0,"storm interrupts");
    }
    for(auto [child,remote]:{std::pair{false,false},std::pair{true,true}}){
        Village_System v;v.deserialize(actors(child,remote));Mob_Nav::System nav;
        advance(v,nav,1);ck(flower_draws(v)==0,"adult or distant child excluded");
    }
    for(int z=9;z<=11;++z)for(int y=705;y<=707;++y)ck(w.set_block_world(11,y,z,B::Stone),"wall");
    {
        Village_System v;v.deserialize(actors(true));Mob_Nav::System nav;
        advance(v,nav,1);ck(flower_draws(v)==0,"solid wall occludes gesture");
    }
    std::cout<<"PASS live native resident behavior: offering, retained pose, threat, thunder, cooldown, adult, range, wall; no duplicate owners\n";
}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::string action=argv[1],mode=argv[3];const fs::path root=argv[2];
    if(action=="verify"){
        std::ifstream in(root/"villagers.txt");ck(bool(in),"checkpoint residents");
        const std::string saved{std::istreambuf_iterator<char>(in),{}};
        ck(saved.find("flower")==std::string::npos,"transient gesture not saved");
        Village_System v;v.deserialize(saved);ck(v.resident_count()==1&&v.golem_count()==1&&flower_draws(v)==0,"one resident and guardian; default asset on reload");
        std::cout<<"PASS actual saved identity and ordinary model restored\n";return 0;
    }
    ck(fs::create_directories(root),"fresh world");
    World_Settings s;s.name="Village flower";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=0;s.day_time=.25f;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
    World_File f(root/"world.json");ck(f.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid floor;for(int x=0;x<32;++x)for(int z=0;z<32;++z)floor.set(x,0,z,B::Stone);
    ck(f.save_chunk(0,22,0,key,floor)&&f.flush_chunks(key),"floor");
    if(action=="seed"){std::ofstream o(root/"villagers.txt");o<<actors(mode=="offer");ck(bool(o),"owners");return 0;}
    ck(action=="native","action");model();
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0),"resident chunk");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
