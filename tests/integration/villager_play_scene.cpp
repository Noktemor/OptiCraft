#include "mobs/village/Village_System.h"
#include "mobs/village/Village_Play.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <chrono>
#include <stdexcept>
namespace fs=std::filesystem;namespace Play=Village_Play;using B=Block_Types;using V=glm::vec3;
static constexpr V player{12.5f,705,16.5f};
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static std::string actors(bool second_child=true,bool remote=false){
    std::ostringstream out;out<<"VILLAGE_1 100\nR 1 10.5 705 10.5 0 0 0 0 0 0 0 0 0 0 20 100\n";
    out<<"R 2 "<<(remote?26.5f:13.5f)<<" 705 10.5 0 0 0 0 0 0 0 0 0 "<<(second_child?0:600)<<" 20 100\n";return out.str();
}
static void native(Chunk_Manager& world){
    auto p=Play::begin(10,20,{0,0,0},{3,0,0});ck(p.chaser==0&&p.goals[0].x==3&&p.goals[1].x>3,"initial chasing goals");
    ck(p.step(.9f,{2.5f,0,0},{3,0,0})&&p.chaser==1,"tag swaps roles");
    ck(p.step(.1f,{2.5f,0,0},{3,0,0})&&p.chaser==1,"no adjacent flip-flop");
    ck(p.step(1.1f,{2.5f,0,0},{3,0,0})&&p.chaser==0,"next tag after cooldown");
    ck(!p.step(.01f,{100,0,0},{3,0,0}),"out-of-range terminates");
    auto bound=Play::begin(10,20,{0,0,0},{3,0,0});ck(bound.step(.1f,{4,0,0},{6,0,0})&&Play::dist2(bound.goals[1],bound.origin)<=Play::play_radius*Play::play_radius+.001f,"runner goal bounded");
    const auto advance=[&](Village_System& v,Mob_Nav::System& nav,unsigned n,bool night=false,const std::vector<V>& danger={},bool thunder=false){
        for(unsigned i=0;i<n;++i){v.tick(.05f,player,night,world,nav,danger,[](V,float,float){return false;},1.f,nullptr,true,thunder);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
    };
    {
        Village_System v;v.deserialize(actors());Mob_Nav::System nav;advance(v,nav,1);ck(v.play_pair_count()==1,"two actual young residents pair");
        const auto before=v.boat_resident(1)->mob.get_position();
        advance(v,nav,30);ck(v.play_pair_count()==1,"play continues");
        ck(Play::dist2(before,v.boat_resident(1)->mob.get_position())>.1f,"child actually follows navigation");
        const auto saved=v.serialize();Village_System copy;copy.deserialize(saved);ck(copy.play_pair_count()==0&&copy.resident_count()==2,"play is not a saved relation");
        advance(v,nav,1,false,{{11.5f,705,10.5f}});ck(v.play_pair_count()==0,"danger cancels pair");
    }
    {
        Village_System v;v.deserialize(actors());Mob_Nav::System nav;advance(v,nav,1);ck(v.play_pair_count()==1,"independent pair");advance(v,nav,1,true);ck(v.play_pair_count()==0,"night cancels");
    }
    {
        Village_System v;v.deserialize(actors());Mob_Nav::System nav;advance(v,nav,1);advance(v,nav,1,false,{},true);ck(v.play_pair_count()==0,"thunder cancels");
    }
    for(auto [child,remote]:{std::pair{false,false},std::pair{true,true}}){
        Village_System v;v.deserialize(actors(child,remote));Mob_Nav::System nav;advance(v,nav,1);ck(v.play_pair_count()==0,"adult and distant child excluded");
    }
    for(int z=9;z<=11;++z)for(int y=705;y<=706;++y)ck(world.set_block_world(12,y,z,B::Stone),"wall");
    {
        Village_System v;v.deserialize(actors());Mob_Nav::System nav;advance(v,nav,1);ck(v.play_pair_count()==0,"wall blocks game admission");
    }
    // A child close to the side of a full voxel must not expand into it.
    {
        for(int z=10;z<=11;++z)for(int y=705;y<=706;++y)ck(world.set_block_world(9,y,z,B::Stone),"cramped growth wall");
        Village_System v;v.deserialize("VILLAGE_1 10\nR 1 10.25 705 10.5 0 0 0 0 0 0 0 0 0 179.99 20 100\n");
        Mob_Nav::System nav;advance(v,nav,1);
        ck(!v.boat_resident(1)->adult()&&v.boat_resident(1)->mob.get_scale()<.6f,"ground child cannot grow into neighboring wall");
        for(int z=10;z<=11;++z)for(int y=705;y<=706;++y)ck(world.set_block_world(9,y,z,B::Air),"release growth");
        advance(v,nav,1);ck(v.boat_resident(1)->adult()&&v.boat_resident(1)->mob.get_scale()>.99f,"matures once clear");
    }
    std::cout<<"PASS roles/cooldown/bounds, actual child movement, danger/night/thunder/wall/adult/range, transient state and safe ground maturity\n";
}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string action=argv[1],mode=argv[3];fs::path root=argv[2];
    if(action=="verify"){
        std::ifstream in(root/"villagers.txt");ck(bool(in),"actual saved residents");
        Village_System v;v.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));
        ck(v.resident_count()==2&&v.play_pair_count()==0&&v.boat_resident(1)&&v.boat_resident(2),"two original owners, no serialized game");
        if(mode=="play")ck(!v.boat_resident(1)->adult()&&!v.boat_resident(2)->adult(),"both children remain");
        std::cout<<"PASS saved villagers unchanged as owners\n";return 0;
    }
    ck(fs::create_directories(root),"fresh");
    World_Settings s;s.name="Village play";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=0;s.day_time=.25f;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
    World_File file(root/"world.json");ck(file.save(s),"metadata");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid floor;for(int x=0;x<32;++x)for(int z=0;z<32;++z)floor.set(x,0,z,B::Stone);ck(file.save_chunk(0,22,0,key,floor)&&file.flush_chunks(key),"floor");
    if(action=="seed"){std::ofstream out(root/"villagers.txt");out<<actors(mode=="play");ck(bool(out),"owners");return 0;}
    ck(action=="native","action");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(file,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0),"resident world");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
