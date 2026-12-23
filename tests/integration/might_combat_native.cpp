// Standalone real-owner test, linked to all production objects and run from BUILD_DIR.
// From the source root:
//   python3 tools/link_mesh_fixture.py BUILD_DIR OUT_BIN tests/integration/might_combat_native.cpp
//   (cd BUILD_DIR && ./might_combat_native ./might-disposable)
// Argument must be a fresh directory. No saved player worlds are opened.
#include "entities/effects/Status_Effects.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/village/Village_System.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;
using namespace std::chrono_literals;
using B=Block_Types;
constexpr glm::vec3 target{8.5f,8.f,8.5f}, attacker{8.5f,8.f,11.2f};
static void ck(bool v,const char* why){if(!v)throw std::runtime_error(why);}
static void near(float v,float expected,const char* why){if(std::abs(v-expected)>0.0004f){
    std::cerr<<why<<": actual "<<v<<", expected "<<expected<<'\n';throw std::runtime_error(why);
}}
static float horse_hp(const Mobs_Update& mobs){
    std::ostringstream save;mobs.save_wild(save);std::istringstream read(save.str());
    std::string schema;std::getline(read,schema);
    ck(schema==Wild_Mob_Save::v9_magic,"uncolored wild save schema");
    Wild_Mob_Save::Record r;
    ck(Wild_Mob_Save::read(read,r,9)&&r.group==Wild_Mob_Save::Group::Horse,"real injured horse still alive");
    return r.hp;
}
static float horse_hit(Chunk_Manager& w,const Status_Effects& source,float projectile=0.f,bool resistant=false){
    Mobs_Update mobs;Dropped_Item_Manager drops;
    ck(mobs.spawn_from_egg(B::Horse_Spawn_Egg,target,w),"real horse actor spawned");
    if(resistant){
        unsigned count=0;
        mobs.visit_cloud_targets([&](glm::vec3,float,Status_Effects& effects){
            effects.apply(Status_Effect::Resistance,60.f,0);++count;
        });
        ck(count==1,"only receiver gets Resistance");
    }
    const float before=horse_hp(mobs);
    Mob_Interact_Input in;
    in.world=&w;in.block_targets_entity=true;in.left_click=true;in.survival=true;
    in.eye=attacker+glm::vec3(0,.95f,0);in.look_dir={0,0,-1};in.player.position=attacker;
    in.player.survival=true;in.player.melee_strength=source.melee_modifier();in.projectile_damage=projectile;
    ck(mobs.aim(in.eye,in.look_dir,4.f)>=0.f,"same real horse aim for all comparisons");
    (void)mobs.interact(in,drops);
    ck(drops.size()==0,"nonlethal comparator produced no loot");
    return before-horse_hp(mobs);
}
static float village_hit(const Status_Effects& source,float projectile=0.f,bool resistant=false) {
    Village_System village;std::ostringstream row;
    Status_Effects effects;if(resistant)effects.apply(Status_Effect::Resistance,60.f,0);
    row<<"VILLAGE_1 54\nR 53 8.5 8 8.5 7 0 0 0 0 0 0 0 0 600 20 0 "<<std::quoted(effects.serialize())<<'\n';
    village.deserialize(row.str());ck(village.resident_count()==1,"fresh real resident");
    const auto eye=attacker+glm::vec3(0,1.10f,0);
    ck(village.aim(eye,{0,0,-1},4.f)>=0.f,"same real professsional villager aim");
    std::string msg;
    (void)village.interact(false,true,attacker,{},true,msg,projectile,{},&source);
    std::istringstream in(village.serialize());
    std::string header,kind;int next,id,job,n;float x,y,z,age,hp;
    ck(bool(in>>header>>next>>kind>>id>>x>>y>>z>>job)&&header=="VILLAGE_1"&&kind=="R"&&id==53,"victim saved alive");
    for(int i=0;i<8;++i)ck(bool(in>>n),"home/job tuple");
    ck(bool(in>>age>>hp),"read exact remaining health");
    return 20.f-hp;
}
static auto strength(B potion){
    Status_Effects s;const auto p=potion_of(potion);
    ck(p&&p->effect==Status_Effect::Strength,"registered Might consumable maps to Strength");
    s.apply(p->effect,p->duration,p->amplifier);return s;
}
int main(int argc,char** argv)try{
    ck(argc==2,"expected new disposable save directory");
    const fs::path path=fs::absolute(argv[1]);ck(fs::create_directories(path),"refuse existing path");
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas setup");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_Settings settings;settings.dimension="superflat";settings.seed=94821;settings.generation_algorithm=9;
    World_File file(path/"world.json");ck(file.save(settings),"sandbox world settings");
    auto gen=std::make_shared<World_Generator>("Classic",settings.seed,Dimension_Id::Superflat);
    gen->set_generation_algorithm(9);
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());
    w.set_vertical_radius(2);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    const auto deadline=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<deadline){
        w.update_player_position(target.x,target.y,target.z);std::this_thread::sleep_for(8ms);
    }
    ck(w.is_chunk_loaded(0,0,0),"resident combat scene section");
    for(int x=6;x<=11;++x)for(int z=5;z<=12;++z)
        ck(w.set_block_world(x,7,z,B::Stone),"spawn on supported staged ground");

    const Status_Effects sober;
    auto one=strength(B::Might_Draught),two=strength(B::Might_Draught_II);
    near(one.melee_modifier(),3.f,"Might I raw bonus");
    near(two.melee_modifier(),6.f,"Might II raw bonus");
    const float region=horse_hit(w,sober); // fists have 1 point before regional multiplier.
    ck(region>.5f&&region<2.f,"actual fist hit has valid regional damage");
    near(horse_hit(w,one),region*4.f,"Might I via actual mob melee (+3 before region)");
    near(horse_hit(w,two),region*7.f,"Might II via actual mob melee (+6 before region)");
    near(village_hit(sober),1.f,"normal villager damage");
    near(village_hit(one),4.f,"Might I via actual village melee");
    near(village_hit(two),7.f,"Might II via actual village melee");
    near(horse_hit(w,two,3.f),horse_hit(w,sober,3.f),"Might II does not buff actual projectile contact");
    near(village_hit(two,3.f),village_hit(sober,3.f),"village projectile contact ignores attacker Might");
    auto combined=two;combined.apply(Status_Effect::Weakness,12.f,0);
    near(combined.melee_modifier(),2.f,"Might II plus Weakness I gives +2 net");
    near(horse_hit(w,combined),region*3.f,"combined Strength/Weakness actual mob melee");
    near(village_hit(combined),3.f,"combined Strength/Weakness actual village melee");
    auto cancelled=one;cancelled.apply(Status_Effect::Weakness,12.f,0);
    near(horse_hit(w,cancelled),0.f,"Might I with Weakness leaves fist unable to harm");
    near(village_hit(cancelled),0.f,"zero-floor also in village melee");
    near(horse_hit(w,two,0.f,true),region*7.f*.8f,"incoming mob resistance remains 20 percent");
    near(village_hit(two,0.f,true),7.f*.8f,"incoming villager resistance remains 20 percent");
    near(one.damage_factor(),1.f,"Might does not supply incoming resistance");
    (void)two.update(potion_of(B::Might_Draught_II)->duration+.1f);
    near(horse_hit(w,two),region,"normal mob combat after Might expiry");
    near(village_hit(two),1.f,"normal village combat after Might expiry");
    std::cout<<"PASS live mob owner melee "<<region<<" / "<<region*4.f<<" / "<<region*7.f
             <<"; live village owner melee 1 / 4 / 7; ranged and resistance unchanged, expiry and Weakness combination exact\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
