#include "mobs/Mobs_Update.h"
#include "entities/hostile/Hostile_Mob.h"
#include "entities/effects/Lingering_Potion_Cloud.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using K=Hostile_Kind;using E=Status_Effect;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void close(float a,float b,const char* name){if(std::abs(a-b)>.002f){std::cerr<<name<<" actual "<<a<<" expected "<<b<<'\n';throw std::runtime_error(name);}}
static float hp(const Mobs_Update& mobs){
    std::ostringstream out;mobs.save_wild(out);std::istringstream in(out.str());W::Store data;data.load(in);
    float h=0;unsigned n=0;data.each([&](const auto&r){h=r.hp;++n;});ck(n==1,"exact saved actor");return h;
}
static void native(){
    Hostile_Mob direct(K::Witch,"Witch",{0,7,0},2,false),plain(K::Zombie,"Zombie",{0,7,0},2,false);
    ck(direct.load_model()&&plain.load_model(),"real actors");
    direct.take_magic_damage(6);close(direct.get_health(),25.1f,"witch magic 85 percent reduced");
    direct.take_drowning_damage(6);close(direct.get_health(),19.1f,"ordinary environment not reduced");
    direct.take_damage(4,{1,7,0});close(direct.get_health(),15.1f,"ordinary weapon not reduced");
    const float base=plain.get_health();plain.take_magic_damage(6);close(plain.get_health(),base-6,"normal hostile magic unchanged");
    direct.restore_wild(.8f,0);auto reject=[] {return false;};ck(!direct.take_magic_damage(6,Death_Admission::from(reject)),"death admission");
    close(direct.get_health(),.8f,"rejected death preserves owner");ck(direct.take_magic_damage(6),"actual lethal magic after scaling");
    float physical=0;for(int mode=0;mode<7;++mode){
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        ck(mobs.summon_enemy(K::Witch,1,{16,7,16})==1,"actual witch");const auto feet=mobs.hostile_positions().front();
        const auto center=feet+glm::vec3(0,.65f,0);Hunting::Mask credit=0;
        const auto potion=*potion_of(B::Harming_Splash);
        if(mode==0||mode==1){
            ck(mobs.splash_potion(center,4,potion,{},&drops,0,true,mode==1?&credit:nullptr)==1,"actual credited or uncredited splash");
            close(hp(mobs),25.1f,"splash scale");
        }else if(mode==2){
            ck(mobs.splash_potion(center,4,potion,{},&drops,6,true,&credit)==1,"original contact damage");
            close(hp(mobs),20.f,"nonmagic gas damage unchanged");
        }else if(mode==3||mode==4){
            Lingering_Potion::Cloud cloud;cloud.center=center;cloud.effect=potion;cloud.age=10;cloud.player_credit=mode==4;
            ck(mobs.apply_instant_cloud(cloud,[](auto,auto){return true;},&drops,true,mode==4?&credit:nullptr)==1,"actual cloud");
            const float delta=float(-instant_health_delta(potion,false,Instant_Brews::cloud_strength));
            close(hp(mobs),26.f-delta*.15f,"cloud magic reduced");
        }else{
            const auto eye=feet+glm::vec3(-2.5f,.85f,0);const glm::vec3 dir(1,0,0);
            ck(mobs.aim(eye,dir,4)>=0,"actual witch geometry");Mob_Interact_Input input;
            input.left_click=input.block_targets_entity=input.survival=input.player.survival=true;
            input.eye=eye;input.look_dir=dir;input.player.position=eye-glm::vec3(0,1.62f,0);input.projectile_damage=1;
            if(mode==6)input.projectile_effect=potion;
            (void)mobs.interact(input,drops);
            if(mode==5){physical=26.f-hp(mobs);ck(physical>0.f,"physical arrow landed");}else close(hp(mobs),26.f-physical-.9f,"physical arrow and magical tip separated");
        }
        ck(!credit&&drops.get_items().empty(),"no false lethal credit or rewards");
        std::cout<<"PASS damage route "<<mode<<'\n';
    }
}
struct Case {int x,z;W::Group group;unsigned kind;float hp;B potion;const char* name;};
static const Case cases[]{
    {6,8,W::Group::Hostile,unsigned(K::Witch),26,B::Harming_Splash_II,"Witch harm"},
    {16,8,W::Group::Passive,unsigned(Passive_Kind::Cow),10,B::Harming_Splash,"Cow harm"},
    {6,20,W::Group::Hostile,unsigned(K::Witch),26,B::Potion_Poison_II,"Witch poison"},
    {16,20,W::Group::Pig,0,10,B::Potion_Poison_II,"Pig poison"}
};
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");if(argc==1){native();return 0;}
    ck(argc==3,"arguments");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh world");
        World_Settings s;s.name="Witch magic resistance";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=1;s.has_player_position=true;s.player_x=16.5f;s.player_y=705;s.player_z=27.5f;s.day_time=.75f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Natural_Regeneration,false);ck(f.save(s),"settings");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        for(auto& c:cases)for(int x=c.x-1;x<=c.x+1;++x)for(int z=c.z-1;z<=c.z+1;++z)for(int h=1;h<=4;++h)if(x==c.x-1||x==c.x+1||z==c.z-1||z==c.z+1||h==4)b.set(x,h,z,B::Stone);
        ck(f.save_chunk(0,22,0,key,b)&&f.flush_chunks(key),"floor cages");
        std::ofstream out(root/"wild_mobs.txt");out<<W::magic<<'\n';
        for(auto& c:cases){W::Record r;r.group=c.group;r.kind=c.kind;r.tier=c.group==W::Group::Hostile?2:0;r.position={c.x+.5f,705,c.z+.5f};r.hp=c.hp;r.custom_name=c.name;ck(W::valid(r),"valid mob");W::write(out,r);}ck(bool(out),"actors");
    }else{
        std::ifstream in(root/"wild_mobs.txt");W::Store store;store.load(in);std::map<std::string,W::Record> all;store.each([&](const auto&r){all[r.custom_name]=r;});
        for(auto& c:cases){ck(all.contains(c.name),"saved named actor");const auto& r=all.at(c.name);Status_Effects saved;if(!r.effects.empty())ck(saved.deserialize(r.effects),"saved timed effects");
            const std::string name=c.name;
            if(name=="Pig poison")ck(r.hp<10&&r.hp>=1&&saved.has(E::Poison),"ordinary poisoned control");
            else if(name=="Cow harm")close(r.hp,4.f,"unreduced instant harm control");
            else if(name=="Witch harm")close(r.hp,24.2f,"actual 12 HP harm reduced to 1.8");
            else ck(r.hp<25.9f&&r.hp>24.9f&&saved.has(E::Poison),"actual reduced poison pulses");
            std::cout<<name<<" HP="<<r.hp<<"\n";
        }
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(16,705,27);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    for(auto& c:cases){const glm::ivec3 p(c.x-1,706,c.z);if(mode=="seed"){ck(w.set_block_world(p.x,p.y,p.z,B::Copper_Dispenser,1),"device");auto* e=w.get_block_entity(p.x,p.y,p.z);ck(e,"entity");e->slots[0]={c.potion,1};}else{auto* e=w.get_block_entity(p.x,p.y,p.z);ck(e&&e->slots[0].is_empty(),"four real spent potions");}}
    if(mode=="seed")ck(w.save_all(),"devices stored");else std::cout<<"PASS witch magic resistance and unreduced control HP, effect ownership and device consumption.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
