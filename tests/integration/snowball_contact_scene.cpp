#include "entities/items/Snowball_Contact.h"
#include "entities/hostile/Hostile_Mob.h"
#include "mobs/Mobs_Update.h"
#include "mobs/village/Village_System.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <iostream>
#include <map>
#include <thread>
#include <stdexcept>
using B=Block_Types;using K=Hostile_Kind;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static W::Record only(Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());W::Store s;s.load(in);W::Record r;unsigned n=0;s.each([&](const auto& a){r=a;++n;});ck(n==1,"one actual actor");return r;
}
static void hit(Mobs_Update& m,const W::Record& r,float height,bool survival,Dropped_Item_Manager& drops){
    const glm::vec3 dir(0,0,-1);
    glm::vec3 eye=r.position+glm::vec3(0,height*.55f,3);
    float range=m.aim(eye,dir,5.f);
    if(range<0.f){eye.y=r.position.y+height*.35f;range=m.aim(eye,dir,5.f);}
    if(range<0.f){eye.y=r.position.y+height*.8f;range=m.aim(eye,dir,5.f);}
    ck(range>=0.f,"actual actor ray");
    Mob_Interact_Input input;input.left_click=true;input.block_targets_entity=true;input.survival=survival;input.projectile_damage=1.f;input.projectile_snowball=true;input.look_dir=dir;input.player.position=eye;
    const auto result=m.interact(input,drops);
    ck(!result.damage_held_tool&&result.exhaustion==0.f,"projectile never melee cost");
}
static void native(){
    const auto impulse=Snowball_Contact::impulse({3,100,4});
    ck(std::abs(glm::length(impulse)-2.f)<.001f&&impulse.y==0&&Snowball_Contact::impulse({0,1,0})==glm::vec3(0),"horizontal impulse");
    for(bool survival:{false,true}){
        for(K k:{K::Zombie,K::Skeleton,K::Spider,K::Emberback,K::BasaltHopper,K::Witch}){
            Mobs_Update m;m.set_hostiles_enabled(true);Dropped_Item_Manager drops;ck(m.summon_enemy(k,1,{16,7,16})==1,"spawn hostile");
            const auto r=only(m);hit(m,r,hostile_stats(k).height,survival,drops);const auto after=only(m);
            ck(std::abs(after.hp-(r.hp-(k==K::Emberback?3.f:0.f)))<.001f,"exact thermal vs ordinary HP");
            hit(m,after,hostile_stats(k).height,survival,drops);
            ck(only(m).hp==after.hp,"no repeat thermal cooldown and no ordinary damage");ck(drops.get_items().empty(),"no nonlethal loot");
        }
        for(int kind=0;kind<3;++kind){
            Mobs_Update m;Dropped_Item_Manager drops;int n=kind==0?m.summon_pigs(1,{16,7,16}):kind==1?m.summon_cows(1,{16,7,16}):m.summon_horses(1,{16,7,16});
            ck(n==1,"spawn passive");const auto r=only(m);hit(m,r,kind==0?Config::pig_height:kind==1?passive_stats(Passive_Kind::Cow).height:Config::horse_height,survival,drops);
            ck(only(m).hp==r.hp&&drops.get_items().empty(),"ordinary passive nonlethal");
        }
    }
    {
        Hostile_Mob m(K::Emberback,"thermal",{8.5f,7,8.5f});m.restore_wild(3.f,0.f);
        auto deny=[] {return false;};ck(!m.take_snowball_damage(3,{1,0,0},Death_Admission::from(deny))&&m.get_health()==3.f&&!m.is_dying(),"lethal admission");
        auto allow=[] {return true;};ck(m.take_snowball_damage(3,{1,0,0},Death_Admission::from(allow))&&m.is_dying(),"admitted thermal death");
    }
    Village_System v;v.deserialize("VILLAGE_1 100\nR 41 8.5 8 8.5 1 0 0 0 0 0 0 0 0 520 18 0 \"\"\nG 42 14.5 8 8.5 14.5 8 8.5 100 \"\" 1\n");
    for(float x:{8.5f,14.5f}){const auto before=v.serialize();ck(v.aim({x,9,11.5f},{0,0,-1},5.f)>=0,"village ray");ck(v.snowball_contact({0,0,-1})&&v.serialize()==before,"no village damage or reputation");}
    std::cout<<"PASS ordinary/thermal native 18 actors in both modes, cooldown, admission, village and horizontal impulse.\n";
}
static constexpr int y=705,cy=22;
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    if(argc==1){native();return 0;}
    ck(argc==3,"arguments");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh world");World_Settings s;s.name="Snowball contacts";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=y;s.player_z=20.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Natural_Regeneration,false);s.player_vitals=Player_Vitals::State{20,18,0,0,0,0,0};ck(f.save(s),"settings");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        // First outlet: a broad creature with a width-2 enclosure. Next two
        // are smaller ordinary bodies. Roofs prevent environmental sunlight.
        for(int x=4;x<=7;++x)for(int z=7;z<=10;++z)for(int h=1;h<=4;++h)if(x==4||x==7||z==7||z==10||h==4)b.set(x,h,z,B::Stone);
        for(int a:{13,22})for(int x=a;x<=a+2;++x)for(int z=7;z<=9;++z)for(int h=1;h<=4;++h)if(x==a||x==a+2||z==7||z==9||h==4)b.set(x,h,z,B::Stone);
        // Resident in a roofed narrow stall with its own dispenser.
        for(int h=1;h<=4;++h){b.set(15,h,16,B::Stone);b.set(17,h,16,B::Stone);b.set(16,h,15,B::Stone);b.set(16,h,17,B::Stone);}
        b.set(16,4,16,B::Stone);
        // Ordinary hand-thrown snowball target; low front slab retains the
        // animal without obstructing its upper body.
        for(int h=1;h<=3;++h){b.set(15,h,18,B::Stone);b.set(17,h,18,B::Stone);b.set(15,h,19,B::Stone);b.set(17,h,19,B::Stone);}
        b.set(16,1,19,B::Stone_Slab);
        ck(f.save_chunk(0,cy,0,key,b)&&f.flush_chunks(key),"floor");
        std::ofstream out(root/"wild_mobs.txt");out<<W::magic<<'\n';
        auto mob=[&](W::Group group,unsigned kind,glm::vec3 p,const char* name){W::Record r;r.group=group;r.kind=kind;r.position=p;r.hp=10;r.custom_name=name;W::write(out,r);};
        mob(W::Group::Hostile,unsigned(K::Emberback),{6.f,y,9.f},"Thermal");mob(W::Group::Hostile,unsigned(K::Zombie),{14.5f,y,8.5f},"Ordinary zombie");mob(W::Group::Pig,0,{23.5f,y,8.5f},"Ordinary pig");mob(W::Group::Passive,unsigned(Passive_Kind::Cow),{16.5f,y,18.5f},"Hand cow");ck(bool(out),"wild");
        std::ofstream vs(root/"villagers.txt");vs<<"VILLAGE_1 100\nR 41 16.5 "<<y<<" 16.5 1 0 0 0 0 0 0 0 0 520 18 0 \"\"\n";ck(bool(vs),"resident");
    }else{
        World_Settings s;ck(f.load(s)&&s.player_vitals&&s.player_vitals->health==20,"player unharmed");
        std::ifstream in(root/"wild_mobs.txt");W::Store store;store.load(in);std::map<std::string,float> hp;store.each([&](const auto&r){hp[r.custom_name]=r.hp;});
        for(auto [name,want]:std::initializer_list<std::pair<const char*,float>>{{"Thermal",7},{"Ordinary zombie",10},{"Ordinary pig",10},{"Hand cow",10}}){ck(hp.contains(name)&&hp[name]==want,"saved exact mob health");std::cout<<name<<" "<<hp[name]<<'\n';}
        std::ifstream vs(root/"villagers.txt");std::string line;bool found=false;
        while(std::getline(vs,line)){std::istringstream row(line);std::string tag;unsigned id;if(!(row>>tag>>id)||tag!="R"||id!=41)continue;float x,health,age,cool;int prof,a,b,c,d,e,f,h,i;ck(bool(row>>x>>x>>x>>prof>>a>>b>>c>>d>>e>>f>>h>>i>>age>>health>>cool)&&health==18,"resident unharmed");found=true;}
        ck(found,"resident persisted");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,cy,0);++i){w.update_player_position(16,y,20);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,cy,0),"resident");
    for(auto p:{glm::ivec3(4,y+1,8),glm::ivec3(13,y+1,8),glm::ivec3(22,y,8),glm::ivec3(13,y+1,20),glm::ivec3(15,y+1,16)}){
        if(mode=="seed"){ck(w.set_block_world(p.x,p.y,p.z,B::Copper_Dispenser,1),"dispenser");auto* e=w.get_block_entity(p.x,p.y,p.z);ck(e,"entity");e->slots[0]={B::Snowball,1};}
        else{auto* e=w.get_block_entity(p.x,p.y,p.z);ck(e&&e->slots[0].is_empty(),"one projectile issued");}
    }
    if(mode=="seed")ck(w.save_all(),"save owner");else std::cout<<"PASS actual saved 3/0/0/0 HP and village/player untouched, five spent dispenser snowballs.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
