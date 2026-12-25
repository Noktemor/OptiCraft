#include "mobs/Canine_Pose.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Pet_Save.h"
#include "world/decoration/Precipitation_Climate.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using K=Aquatic::Kind;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    for(bool wolf:{false,true}){
        Mob m;ck(m.load(wolf?"assets/mobs/ashen_wolf.glb":"assets/mobs/dog.glb"),"actual canine model");
        m.play_animation("Idle",true);
        auto bone=m.bone_index(wolf?"tail":"Tail");ck(bone>=0,"tail joint");
        const glm::vec3 local{0,0,wolf?.24f:-.24f};glm::vec3 full{},weak{};
        m.set_pose_offset(0,bone,glm::angleAxis(glm::radians(Canine_Pose::tail_pitch(10,10,wolf)),glm::vec3(1,0,0)));
        ck(m.sample_joint_points(bone,0.f,{0,0,0},0.f,std::span{&local,1},std::span{&full,1}),"full health pose");
        m.set_pose_offset(0,bone,glm::angleAxis(glm::radians(Canine_Pose::tail_pitch(1,10,wolf)),glm::vec3(1,0,0)));
        ck(m.sample_joint_points(bone,0.f,{0,0,0},0.f,std::span{&local,1},std::span{&weak,1}),"weak health pose");
        std::cout<<"tail "<<(wolf?"wolf":"dog")<<" healthy y="<<full.y<<" weak y="<<weak.y<<'\n';
        ck(weak.y<full.y-.06f,"in-game tail point visibly lowers");
    }
    Canine_Pose::State state;state.observe(true);ck(!state.tick(.05f,true)&&state.roll()==0,"wet won't shake");
    state.observe(false);ck(!state.tick(.05f,false)&&state.pending,"moving defers");ck(state.tick(.05f,true),"dry and resting starts");
    float max=0;for(int i=0;i<25;++i){state.tick(.05f,true);max=std::max(max,std::abs(state.roll()));}
    ck(max>5&&max<=17.1f&&state.roll()==0,"bounded finite shake and neutral end");
    state.observe(false);ck(!state.tick(.05f,true),"does not loop while dry");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.biome="Plains";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);g->set_biome(Biome_Id::Plains);
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(2);
    const glm::vec3 open{8.5f,240.f,8.5f},roof{16.5f,240.f,8.5f};
    const auto key=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(key.x,key.y,key.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(10,240,8);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(key.x,key.y,key.z),"resident");
    for(int x=6;x<=18;++x)for(int z=6;z<=10;++z){if(w.get_block_world(x,239,z)!=B::Stone)ck(w.set_block_world(x,239,z,B::Stone),"floor");}
    ck(w.set_block_world(16,243,8,static_cast<B>(260)),"glass roof");
    end=std::chrono::steady_clock::now()+30s;
    do{w.update_player_position(10,240,8);std::this_thread::sleep_for(8ms);}while((!Precipitation_Climate::liquid_exposed(w,{8,240,8})||Precipitation_Climate::liquid_exposed(w,{16,240,8}))&&std::chrono::steady_clock::now()<end);
    ck(Precipitation_Climate::liquid_exposed(w,{8,240,8})&&!Precipitation_Climate::liquid_exposed(w,{16,240,8}),"exact rain exposure");
    Mobs_Update m;Dropped_Item_Manager drops;Mob_Player_View p;p.position={12.5f,240,10.5f};p.overworld=false;
    std::ostringstream out;out<<Pet_Save::magic<<'\n';
    for(bool sheltered:{false,true}){Pet_Save::Record r;r.kind=sheltered?K::Wolf:K::Dog;r.position=sheltered?roof:open;r.health=5.f;r.state.tamed=true;r.state.sitting=true;r.custom_name=sheltered?"Sheltered wolf":"Wet dog";Pet_Save::write(out,r);}
    std::istringstream in(out.str());ck(m.load_pets(in),"two real canine owners");
    setenv("OPTICRAFT_CMDFILE","fixture",1);
    m.damage_environment(p.position,w,drops,true);for(int i=0;i<5;++i)m.update_tick(.05f,p,w,drops);
    m.damage_environment(p.position,w,drops,false);for(int i=0;i<30;++i)m.update_tick(.05f,p,w,drops);
    m.damage_environment(p.position,w,drops,false);for(int i=0;i<30;++i)m.update_tick(.05f,p,w,drops);
    std::cout<<"PASS actual rain-to-dry and sheltered control; tail pose and finite shake\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
