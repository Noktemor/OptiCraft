// Real production-linked melee, using only a disposable world.
#include "entities/effects/Critical_Hit.h"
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
#include <iomanip>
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
       bool found=false;st.each([&](const R& r){if(r.custom_name=="Critical target"){found=true;ck(r.hp<20&&r.hp>0,"real nonfatal strike");}});ck(found,"saved target");return 0;}
    ck(fs::create_directories(path),"refuse existing save path");
    if(mode=="seed"){
       World_File f(path/"world.json");World_Settings st;st.name="Critical combat";st.seed=31237;st.generation_algorithm=9;st.hydrology_revision=2;st.dimension="superflat";st.game_mode="survival";st.difficulty=1;st.day_time=.75f;st.has_player_position=true;st.player_x=8.5f;st.player_y=8.f;st.player_z=12.5f;st.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(st),"world");
       World_Generator g("Classic",st.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid grid;
       for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=7;++y)grid.set(x,y,z,B::Stone);
       for(int z=3;z<=22;++z)for(int y=8;y<=10;++y){grid.set(7,y,z,B::Stone);grid.set(9,y,z,B::Stone);}
       ck(f.save_chunk(0,0,0,g.get_storage_key(),grid)&&f.flush_chunks(g.get_storage_key()),"grid");
       std::ofstream out(path/"wild_mobs_superflat.txt");out<<Wild_Mob_Save::magic<<'\n';R r;r.group=Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.position={8.5f,8.f,8.5f};r.hp=20;r.custom_name="Critical target";Wild_Mob_Save::write(out,r);ck(bool(out),"seed actor");return 0;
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


static auto strike(Mobs_Update& m,Chunk_Manager& w,Dropped_Item_Manager& d,bool crit,float projectile=0.f,float strength=0.f,bool sprint=false,float eye_height=1.15f){
    Mob_Interact_Input in;in.player.position=player;in.player.forward={0,0,-1};in.player.survival=true;in.player.melee_strength=strength;
    in.world=&w;in.block_targets_entity=true;in.left_click=true;in.survival=true;in.critical_hit_ready=crit;in.sprint_hit_ready=sprint;
    in.projectile_damage=projectile;in.eye=player+glm::vec3(0,eye_height,0);in.look_dir={0,0,-1};
    ck(m.aim(in.eye,in.look_dir,3.25f)>=0.f,"aim");return m.interact(in,d);
}

static float village_hit(bool crit,bool golem,float projectile=0.f){
    Village_System village;std::ostringstream row;Status_Effects source;
    if(golem)row<<"VILLAGE_1 54\nG 53 8.5 8 8.5 8.5 8 8.5 40 \"\" 1\n";
    else row<<"VILLAGE_1 54\nR 53 8.5 8 8.5 7 0 0 0 0 0 0 0 0 600 20 0 "<<std::quoted(source.serialize())<<'\n';
    village.deserialize(row.str());ck(golem?village.golem_count()==1:village.resident_count()==1,"real village owner");
    const glm::vec3 attacker{8.5f,8.f,11.f};const auto eye=attacker+glm::vec3(0,1.1f,0);
    ck(village.aim(eye,{0,0,-1},4.f)>=0.f,"village direct aim");
    std::string msg;ck(village.interact(false,true,attacker,{},true,msg,projectile,{},&source,{},false,nullptr,true,crit),"village actual attack");
    std::istringstream save(village.serialize());std::string line;
    while(std::getline(save,line))if(line.starts_with(golem?"G 53 ":"R 53 "))break;
    std::istringstream in(line);std::string kind;int id,job,n;float x,y,z,age,hp;
    ck(bool(in>>kind>>id>>x>>y>>z)&&id==53,"saved village owner");
    if(golem){float hx,hy,hz;ck(bool(in>>hx>>hy>>hz>>hp),"golem HP");return 40.f-hp;}
    ck(bool(in>>job),"job");for(int i=0;i<8;++i)ck(bool(in>>n),"home/job tuple");
    ck(bool(in>>age>>hp),"resident HP");return 20.f-hp;
}
static void exercise(Chunk_Manager& w){
    for(unsigned mask=0;mask<16;++mask){
       bool supported=mask&1,free=mask&2,falling=mask&4,distance=mask&8;
       ck(Critical_Hit::descent(supported,free,falling?-2.f:1.f,distance?.5f:0.f)==(mask==14),"descent controls");
    }
    for(unsigned mask=0;mask<32;++mask)
       ck(Critical_Hit::eligible(mask&1,mask&2,mask&4,mask&8,mask&16)==(mask==29),"attack eligibility");
    float hit[2]={};
    for(int i=0;i<2;++i){
       Mobs_Update mobs;Dropped_Item_Manager drops;mobs.set_hostiles_enabled(true);seed_targets(mobs,w,drops,{primary});
       const auto a=strike(mobs,w,drops,i);ck(a.critical_hit==bool(i),"actual critical result");
       hit[i]=20.f-hp(rows(mobs),primary);ck(hit[i]>0,"actual damage");
       std::cout<<"HP loss "<<i<<" "<<hit[i]<<"\n";
    }
    eq(hit[1],hit[0]*1.5f,"real critical multiplier");
    for(int mode=0;mode<3;++mode){
       Mobs_Update mobs;Dropped_Item_Manager drops;mobs.set_hostiles_enabled(true);seed_targets(mobs,w,drops,{primary});
       const auto a=strike(mobs,w,drops,true,mode==0?2.f:0.f,mode==1?-100.f:0.f,mode==2);
       ck(!a.critical_hit,"projectile, zero HP or sprint excluded");
    }
    for(auto egg:{B::Pig_Spawn_Egg,B::Cow_Spawn_Egg,B::Horse_Spawn_Egg}){
       Mobs_Update mobs;Dropped_Item_Manager drops;spawn(mobs,w,primary,egg);
       const auto a=strike(mobs,w,drops,true,0.f,0.f,false,.65f);ck(a.critical_hit,"animal accepted critical hit");
    }
    for(bool golem:{false,true}){
        eq(village_hit(false,golem),1.f,"normal village hit");eq(village_hit(true,golem),1.5f,"critical village hit");
        eq(village_hit(true,golem,2.f),2.f,"village projectile excluded");
    }
    std::cout<<"PASS descent and attack masks, actual 1.5x damage, passive targets and negative controls.\n";
}
