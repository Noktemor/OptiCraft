// Real production-linked melee, using only a disposable world.
#include "entities/effects/Sprint_Hit.h"
#include "world/chunks/Chunk.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/village/Village_System.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <new>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace fs=std::filesystem;
using namespace std::chrono_literals;
using B=Block_Types;
using R=Wild_Mob_Save::Record;
using Group=Wild_Mob_Save::Group;
constexpr glm::vec3 player{8.5f,8.f,12.5f};
constexpr glm::vec3 primary{8.5f,8.f,10.0f};
void ck(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
void eq(float v,float expected,const char* why){
    if(std::abs(v-expected)>0.0005f){
        std::cerr<<why<<": actual "<<v<<", expected "<<expected<<'\n';throw std::runtime_error(why);
    }
}
std::vector<R> rows(const Mobs_Update& mobs){
    std::ostringstream out;mobs.save_wild(out);std::istringstream in(out.str());
    Wild_Mob_Save::Store records;records.load(in);
    std::vector<R> result;records.each([&](const auto& r){result.push_back(r);});return result;
}
float hp(const std::vector<R>& saved,glm::vec3 target,Group group=Group::Hostile){
    for(const auto& r:saved)if(r.group==group&&glm::distance(r.position,target)<.04f)return r.hp;
    throw std::runtime_error("expected living actor missing from ordinary saved mob rows");
}
void spawn(Mobs_Update& m,Chunk_Manager& w,glm::vec3 q,B egg=B::Zombie_Spawn_Egg){
    ck(m.spawn_from_egg(egg,q,w),"normal spawn egg actor");
}
void seed_targets(Mobs_Update& m,Chunk_Manager& w,Dropped_Item_Manager& drops,
                  std::initializer_list<glm::vec3> positions){
    std::ostringstream out;out<<Wild_Mob_Save::magic<<'\n';
    for(const auto& q:positions){
        R r;r.group=Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.position=q;r.hp=20;
        ck(Wild_Mob_Save::valid(r),"ordinary deterministic defense-free resident row");
        Wild_Mob_Save::write(out,r);
    }
    std::istringstream in(out.str());m.load_wild(in);
    Mob_Player_View viewer;viewer.position=player;viewer.overworld=false;viewer.survival=true;viewer.spawn_radius=5;
    for(int step=0;step<6&&std::size_t(m.debug_counts().hostile)<positions.size();++step)
        m.update_tick(0.f,viewer,w,drops);
    ck(std::size_t(m.debug_counts().hostile)==positions.size(),"all fixture hostiles awake in resident chunk");
}
static void exercise(Chunk_Manager& w);
int main(int argc,char** argv)try{
    ck(argc==3,"mode and disposable path");
    const auto path=fs::absolute(argv[2]);const std::string mode=argv[1];
    auto& atlases=Atlas_Registry::get_instance();ck(atlases.load_all("assets/atlases",false)>0,"atlases");
    if(mode=="verify"){std::ifstream in(path/"wild_mobs_superflat.txt");Wild_Mob_Save::Store st;ck(bool(in),"saved actors");st.load(in);
       bool found=false;st.each([&](const R& r){if(r.custom_name=="Sprint target"){found=true;ck(r.hp<20&&r.hp>0,"real nonfatal strike");}});ck(found,"saved target");return 0;}
    ck(fs::create_directories(path),"refuse existing save path");
    if(mode=="seed"){
       World_File f(path/"world.json");World_Settings st;st.name="Sprint combat";st.seed=31237;st.generation_algorithm=9;st.hydrology_revision=2;st.dimension="superflat";st.game_mode="survival";st.difficulty=1;st.day_time=.75f;st.has_player_position=true;st.player_x=8.5f;st.player_y=8.f;st.player_z=15.5f;st.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(st),"world");
       World_Generator g("Classic",st.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid grid;
       for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=7;++y)grid.set(x,y,z,B::Stone);
       for(int z=3;z<=22;++z)for(int y=8;y<=10;++y){grid.set(7,y,z,B::Stone);grid.set(9,y,z,B::Stone);}
       ck(f.save_chunk(0,0,0,g.get_storage_key(),grid)&&f.flush_chunks(g.get_storage_key()),"grid");
       std::ofstream out(path/"wild_mobs_superflat.txt");out<<Wild_Mob_Save::magic<<'\n';R r;r.group=Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.position={8.5f,8.f,8.5f};r.hp=20;r.custom_name="Sprint target";Wild_Mob_Save::write(out,r);ck(bool(out),"seed actor");return 0;
    }
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_File terrain(path/"world.json");World_Settings st;st.dimension="superflat";st.seed=31237;st.generation_algorithm=9;
    ck(terrain.save(st),"isolated world settings");
    auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(9);
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(terrain,gen->get_storage_key());
    w.set_vertical_radius(2);w.set_texture_atlas(*atlases.get_atlas("blocks_main"));
    const auto until=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){
        w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(8ms);
    }
    ck(w.is_chunk_loaded(0,0,0),"resident fixture section");
    auto block=[&](int x,int y,int z,B b){if(w.get_block_world(x,y,z)!=b)ck(w.set_block_world(x,y,z,b),"edit disposable pen");};
    for(int x=4;x<=15;++x)for(int z=5;z<=15;++z){
        block(x,7,z,B::Stone);
        for(int y=8;y<=12;++y)block(x,y,z,B::Air);
    }
    exercise(w);return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}

static auto strike(Mobs_Update& m,Chunk_Manager& w,Dropped_Item_Manager& d,bool sprint,float projectile=0.f,float strength=0.f,float eye_height=1.15f){
    Mob_Interact_Input in;in.player.position=player;in.player.forward={0,0,-1};in.player.survival=true;in.player.horizontal_speed=6.5f;in.player.melee_strength=strength;
    in.world=&w;in.block_targets_entity=true;in.left_click=true;in.survival=true;in.sprint_hit_ready=sprint;
    in.projectile_damage=projectile;in.eye=player+glm::vec3(0,eye_height,0);in.look_dir={0,0,-1};
    ck(m.aim(in.eye,in.look_dir,3.25f)>=0.f,"aim");return m.interact(in,d);
}
static void exercise(Chunk_Manager& w){
    ck(Sprint_Hit::ready(true,true,true,20,6.5f),"ready");
    for(unsigned mask=0;mask<8;++mask)ck(Sprint_Hit::ready(mask&1,mask&2,mask&4,20,6.5f)==(mask==7),"motion gate");
    ck(!Sprint_Hit::ready(true,true,true,6,6.5f)&&!Sprint_Hit::ready(true,true,true,20,5.f),"hunger speed");
    auto v=Sprint_Hit::impulse(player,primary,3.f);eq(v.z,-5.25f,"directed impulse");eq(v.y,0.f,"no vertical override");
    float damage[2]={};float moved[2]={};
    for(int i=0;i<2;++i){
       Mobs_Update mobs;Dropped_Item_Manager drops;mobs.set_hostiles_enabled(true);seed_targets(mobs,w,drops,{primary});
       const auto a=strike(mobs,w,drops,i);eq(a.sprint_hit_impulse,i?5.25f:0.f,"actual sprint impulse");
       damage[i]=20.f-hp(rows(mobs),primary);ck(damage[i]>0,"accepted HP");
       Mob_Player_View viewer;viewer.position=player;viewer.overworld=false;viewer.survival=true;viewer.spawn_radius=5;viewer.natural_spawning=false;
       for(int tick=0;tick<3;++tick)mobs.update_tick(.05f,viewer,w,drops);
       const auto state=rows(mobs);ck(state.size()==1,"one living owner");moved[i]=primary.z-state[0].position.z;
       std::cout<<"displacement "<<i<<" "<<moved[i]<<" HP loss "<<damage[i]<<"\n";
    }
    eq(damage[0],damage[1],"same damage");ck(moved[1]>moved[0]+.08f,"physical sprint displacement exceeds ordinary");
    for(int mode=0;mode<2;++mode){
       Mobs_Update mobs;Dropped_Item_Manager drops;mobs.set_hostiles_enabled(true);seed_targets(mobs,w,drops,{primary});
       const auto a=strike(mobs,w,drops,true,mode==0?2.f:0.f,mode==1?-100.f:0.f);
       eq(a.sprint_hit_impulse,0.f,"projectile or zero HP excluded");
    }
    for(auto egg:{B::Pig_Spawn_Egg,B::Cow_Spawn_Egg,B::Horse_Spawn_Egg}){
       Mobs_Update mobs;Dropped_Item_Manager drops;spawn(mobs,w,primary,egg);
       const auto a=strike(mobs,w,drops,true,0.f,0.f,.65f);eq(a.sprint_hit_impulse,8.75f,"animal accepted sprint");
    }
    std::cout<<"PASS sprint/movement masks, real physical displacement, unchanged damage, projectile/zero HP controls.\n";
}
