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
static void native(){
    for(K k:{K::Zombie,K::DuneWorn,K::Skeleton,K::RimeArcher,K::Spider,K::MineSpinner,K::Witch,K::Slime}){
        const bool undead=undead_hostile(k),immune=poison_immune_hostile(k);
        Hostile_Mob h(k,"traits",{0,7,0},2,false);ck(h.load_model(),"real species model");auto& effects=h.effects();
        effects.apply(E::Poison,15,1);effects.apply(E::Regeneration,15,1);effects.apply(E::Weakness,15,0);
        ck(effects.has(E::Poison)==!immune&&effects.has(E::Regeneration)==!undead&&effects.has(E::Weakness),"intrinsic timed admission");
        Status_Effects old;old.apply(E::Poison,20,1);old.apply(E::Regeneration,20,1);old.apply(E::Weakness,20,0);old.update(1.5f);
        ck(effects.deserialize(old.serialize()),"legacy serialized effects read");
        ck(effects.has(E::Poison)==!immune&&effects.has(E::Regeneration)==!undead&&effects.has(E::Weakness),"legacy immune entries removed without changing weakness");
        const int regen=effects.update(3);const int poison=effects.take_poison_ticks();
        ck((regen==0)==undead&&(poison==0)==immune,"no forbidden pending pulse");
        effects.clear();effects.apply(E::Poison,12,0);ck(effects.has(E::Poison)==!immune,"clear does not clear traits");
        Lingering_Potion::Cloud cloud;cloud.center={0,7.7f,0};cloud.effect={E::Poison,12,0};cloud.age=10;
        const auto r=cloud.radius_milli;ck(cloud.apply({0,7,0},2,effects)==!immune,"cloud accepts only susceptible actor");
        ck(cloud.radius_milli==(immune?r:r-cloud.use_loss),"no consumed dose on immunity");
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        if(k==K::MineSpinner){
            W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(k);r.tier=2;r.position={16,7,16};r.hp=hostile_stats(k).max_health;
            std::ostringstream out;out<<"OC_BOAT_ANIMALS_1\n1 ";W::write(out,r,14);
            std::istringstream in(out.str());ck(mobs.load_boat_animals(&in,[](uint64_t,glm::vec3){return true;}),"real reserved mine spider owner");
        }else ck(mobs.summon_enemy(k,1,{16,7,16})==1,"real mob from registry");
        const auto pos=mobs.hostile_positions().front();
        ck(mobs.splash_potion(pos+glm::vec3(0,.5f,0),4,{E::Poison,12,1},{},&drops)==unsigned(!immune),"actual splash poison count");
        ck(mobs.splash_potion(pos+glm::vec3(0,.5f,0),4,{E::Regeneration,12,1},{},&drops)==unsigned(!undead),"actual splash regen count");
        ck(mobs.splash_potion(pos+glm::vec3(0,.5f,0),4,{E::Weakness,12,0},{},&drops)==1,"weakness unaffected");
        std::cout<<"PASS species "<<unsigned(k)<<" poison immune="<<immune<<" regeneration immune="<<undead<<'\n';
    }
    Status_Effects ordinary;ordinary.apply(E::Poison,10,1);ordinary.apply(E::Regeneration,10,1);
    ck(ordinary.has(E::Poison)&&ordinary.has(E::Regeneration),"ordinary entities unchanged");
}
struct Case {int x,z;W::Group group;unsigned kind;float hp;B potion;const char* name;};
static const Case cases[]{
    {6,8,W::Group::Hostile,unsigned(K::Zombie),10,B::Potion_Poison_II,"Zombie poison"},
    {16,8,W::Group::Hostile,unsigned(K::Skeleton),8,B::Potion_Regeneration_II,"Skeleton regen"},
    {26,8,W::Group::Hostile,unsigned(K::Spider),10,B::Potion_Poison_II,"Spider poison"},
    {6,20,W::Group::Pig,0,10,B::Potion_Poison_II,"Pig poison"},
    {16,20,W::Group::Passive,unsigned(Passive_Kind::Cow),5,B::Potion_Regeneration_II,"Cow regen"},
    {26,20,W::Group::Hostile,unsigned(K::Zombie),10,B::Potion_Speed_II,"Zombie speed"}
};
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");if(argc==1){native();return 0;}
    ck(argc==3,"arguments");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh world");
        World_Settings s;s.name="Species potions";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=1;s.has_player_position=true;s.player_x=16.5f;s.player_y=705;s.player_z=27.5f;s.day_time=.75f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Natural_Regeneration,false);ck(f.save(s),"settings");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        for(auto& c:cases)for(int x=c.x-2;x<=c.x+2;++x)for(int z=c.z-2;z<=c.z+2;++z)for(int h=1;h<=4;++h)if(x==c.x-2||x==c.x+2||z==c.z-2||z==c.z+2||h==4)b.set(x,h,z,B::Stone);
        ck(f.save_chunk(0,22,0,key,b)&&f.flush_chunks(key),"floor cages");
        std::ofstream out(root/"wild_mobs.txt");out<<W::magic<<'\n';
        for(auto& c:cases){W::Record r;r.group=c.group;r.kind=c.kind;r.tier=c.group==W::Group::Hostile?2:0;r.position={c.x+.5f,705,c.z+.5f};r.hp=c.hp;r.custom_name=c.name;ck(W::valid(r),"valid mob");W::write(out,r);}ck(bool(out),"actors");
    }else{
        std::ifstream in(root/"wild_mobs.txt");W::Store store;store.load(in);std::map<std::string,W::Record> all;store.each([&](const auto&r){all[r.custom_name]=r;});
        for(auto& c:cases){ck(all.contains(c.name),"saved named actor");const auto& r=all.at(c.name);Status_Effects saved;if(!r.effects.empty())ck(saved.deserialize(r.effects),"saved timed effects");
            const std::string name=c.name;
            if(name=="Pig poison")ck(r.hp<10&&r.hp>=1&&saved.has(E::Poison),"ordinary poisoned control");
            else if(name=="Cow regen")ck(r.hp>5&&saved.has(E::Regeneration),"ordinary regenerated control");
            else if(name=="Zombie speed")ck(r.hp==c.hp&&saved.has(E::Speed),"unrelated effect allowed");
            else ck(r.hp==c.hp&&!saved.has(E::Poison)&&!saved.has(E::Regeneration),"exact immune HP and no saved slot");
            std::cout<<name<<" HP="<<r.hp<<"\n";
        }
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(16,705,27);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    for(auto& c:cases){const glm::ivec3 p(c.x-2,706,c.z);if(mode=="seed"){ck(w.set_block_world(p.x,p.y,p.z,B::Copper_Dispenser,1),"device");auto* e=w.get_block_entity(p.x,p.y,p.z);ck(e,"entity");e->slots[0]={c.potion,1};}else{auto* e=w.get_block_entity(p.x,p.y,p.z);ck(e&&e->slots[0].is_empty(),"six real spent potions");}}
    if(mode=="seed")ck(w.save_all(),"devices stored");else std::cout<<"PASS all real immunity and control HP, effect ownership and device consumption.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
