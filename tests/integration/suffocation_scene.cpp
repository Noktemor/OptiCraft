#include "entities/effects/Suffocation.h"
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
    if(mode=="verify"){
        World_File f(path/"world.json");World_Settings st;ck(f.load(st)&&st.player_vitals,"vitals");
        const auto health=st.player_vitals->health;ck(health<20&&health>=12,"actual suffocation hurts alive player");
        std::ifstream in(path/"wild_mobs_superflat.txt");ck(bool(in),"saved actors");Wild_Mob_Save::Store store;store.load(in);
        unsigned found=0;store.each([&](const R& r){
            if(r.custom_name=="Stone head"){++found;ck(r.hp<20.f&&r.hp>=10.f,"stone zombie damaged");}
            if(r.custom_name=="Glass head"){++found;ck(r.hp==20.f,"glass zombie protected");}
        });ck(found==2,"two named owners");std::cout<<"PASS actual player HP "<<health<<", opaque zombie hurt, glass immune.\n";return 0;
    }
    ck(fs::create_directories(path),"refuse existing save path");
    if(mode=="seed"){
       World_File f(path/"world.json");World_Settings st;st.name="Suffocation";st.seed=31237;st.generation_algorithm=9;st.hydrology_revision=2;st.dimension="superflat";st.game_mode="survival";st.difficulty=1;st.day_time=.75f;st.has_player_position=true;st.player_x=8.5f;st.player_y=7.f;st.player_z=8.5f;st.player_vitals=Player_Vitals::State{};st.player_vitals->food=15;st.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);st.game_rules.set(World_Game_Rules::Rule::Natural_Regeneration,false);ck(f.save(st),"world");
       World_Generator g("Classic",st.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid grid;
       for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
       for(int x:{14,18})for(int y=7;y<=9;++y)for(auto d:{glm::ivec2(1,0),glm::ivec2(-1,0),glm::ivec2(0,1),glm::ivec2(0,-1)})grid.set(x+d.x,y,8+d.y,B::Stone);
       ck(f.save_chunk(0,0,0,g.get_storage_key(),grid)&&f.flush_chunks(g.get_storage_key()),"grid");
       std::ofstream out(path/"wild_mobs_superflat.txt");out<<Wild_Mob_Save::magic<<'\n';
       for(int i=0;i<2;++i){R r;r.group=Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.position={14.5f+4.f*i,7.f,8.5f};r.hp=20;r.custom_name=i?"Glass head":"Stone head";Wild_Mob_Save::write(out,r);}
       ck(bool(out),"seed actors");return 0;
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



static void exercise(Chunk_Manager& w){
    const auto glass=B(260);
    for(auto b:{B::Stone,B(57),B(1288)})ck(Suffocation::full_opaque(b),"full opaque block");
    for(auto b:{B::Air,glass,B::Stone_Slab,B::Cactus,B::Soul_Sand,B::Chest,B::Oak_Leaf,B::Farmland,B::Anvil,B::Enchanting_Table_I,B::End_Portal_Frame})ck(!Suffocation::full_opaque(b),"non full/transparent");
    auto test_cell=[](glm::vec3 eye,float radius,std::optional<B> material){
       return Suffocation::head(eye,radius,[&](int x,int y,int z)->std::optional<B>{return x==1&&y==2&&z==1?material:B::Air;});
    };
    ck(test_cell({1.5f,2.5f,1.5f},.3f,B::Stone),"eyes inside stone");
    ck(!test_cell({.6f,2.5f,1.5f},.5f,B::Stone),"mere face contact");
    ck(test_cell({.62f,2.5f,1.5f},.5f,B::Stone),"positive overlap");
    ck(!test_cell({1.5f,2.5f,1.5f},.3f,glass)&&!test_cell({1.5f,2.5f,1.5f},.3f,std::nullopt),"glass and missing cell");
    Mobs_Update mobs;Dropped_Item_Manager drops;mobs.set_hostiles_enabled(true);
    const glm::vec3 glass_victim=primary+glm::vec3(3,0,0);
    seed_targets(mobs,w,drops,{primary,glass_victim});
    ck(w.set_block_world(8,9,10,B::Stone),"put opaque on head");
    ck(w.set_block_world(11,9,10,glass),"put glass on head");
    ck(Suffocation::mob(w,primary,.30f,1.8f)==2&&Suffocation::mob(w,glass_victim,.30f,1.8f)==0,"resident head query");
    for(int i=0;i<2;++i)mobs.damage_environment(player,w,drops,false,false);
    eq(hp(rows(mobs),primary),16.f,"actual environment damage");
    eq(hp(rows(mobs),glass_victim),20.f,"actual glass control");
    ck(w.set_block_world(8,9,10,B::Air),"open head");
    mobs.damage_environment(player,w,drops,false,false);
    eq(hp(rows(mobs),primary),16.f,"damage stops when clear");
    const glm::vec3 pig{6.5f,8.f,12.5f},cow{12.5f,8.f,13.5f};
    spawn(mobs,w,pig,B::Pig_Spawn_Egg);spawn(mobs,w,cow,B::Cow_Spawn_Egg);
    const float pig_hp=hp(rows(mobs),pig,Group::Pig),cow_hp=hp(rows(mobs),cow,Group::Passive);
    ck(w.set_block_world(6,8,12,B::Stone)&&w.set_block_world(12,9,13,B::Stone),"occlude animal eyes");
    mobs.damage_environment(player,w,drops,false,false);
    eq(hp(rows(mobs),pig,Group::Pig),pig_hp-2.f,"pig suffocates");
    eq(hp(rows(mobs),cow,Group::Passive),cow_hp-2.f,"cow suffocates");
    Village_System village;
    village.deserialize("VILLAGE_1 54\nR 51 12.5 8 5.5 7 0 0 0 0 0 0 0 0 600 20 0 \"\"\nG 52 14.5 8 5.5 14.5 8 5.5 40 \"\" 1\n");
    ck(village.resident_count()==1&&village.golem_count()==1,"village actual owners");
    ck(w.set_block_world(12,9,5,B::Stone)&&w.set_block_world(14,10,5,B::Stone),"village eye blocks");
    village.damage_environment(player,w,false);
    std::istringstream vs(village.serialize());std::string ln;bool resident=false,golem=false;
    while(std::getline(vs,ln)){
        std::istringstream row(ln);std::string kind;int id,job,n;float x,y,z,hp_value,age;
        if(!(row>>kind>>id>>x>>y>>z))continue;
        if(kind=="R"&&id==51){
            ck(bool(row>>job),"job");for(int j=0;j<8;++j)ck(bool(row>>n),"home/job");
            ck(bool(row>>age>>hp_value),"resident HP");eq(hp_value,18.f,"resident suffocates");resident=true;
        }else if(kind=="G"&&id==52){
            float hx,hy,hz;ck(bool(row>>hx>>hy>>hz>>hp_value),"golem HP");eq(hp_value,38.f,"golem suffocates");golem=true;
        }
    }
    ck(resident&&golem,"village owner results");
    std::cout<<"PASS full/partial and glass, contact boundary and unknown, real zombie/pig/cow/resident/golem damage and cessation.\n";
}
