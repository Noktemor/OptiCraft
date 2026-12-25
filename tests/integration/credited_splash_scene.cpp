#include "mobs/Mobs_Update.h"
#include "world/progression/Advancement_Ledger.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <stdexcept>
using B=Block_Types;using K=Hostile_Kind;using I=Advancements::Id;using Advancements::Ledger;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Wild_Mob_Save::Record mob(Mobs_Update& m){std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());Wild_Mob_Save::Store s;s.load(in);Wild_Mob_Save::Record r;unsigned n=0;s.each([&](const auto& a){r=a;++n;});ck(n==1,"one hostile");return r;}
static void native(){
    for(int mode=0;mode<4;++mode){
        Mobs_Update owner;Dropped_Item_Manager drops;owner.set_hostiles_enabled(true);ck(owner.summon_enemy(K::Zombie,1,{16,7,16})==1,"actual spawn");
        auto r=mob(owner);const auto center=r.position+glm::vec3(0,.8f,0);Hunting::Mask mask=0;
        auto potion=potion_of(B::Healing_Splash_II);ck(bool(potion),"healing splash");
        const auto hit=[&](bool visible){return owner.splash_potion(center,4,*potion,[&](auto,auto){return visible;},&drops,mode==3?20:0,mode!=1,mode==2?nullptr:&mask);};
        ck(hit(false)==0&&mask==0,"obstructed splash");
        for(int i=0;i<6;++i)hit(true);
        unsigned xp=0;for(auto& d:drops.get_items())xp+=d.experience;
        ck(owner.hostile_positions().empty(),"actual death");
        ck(mask==(mode<2?Hunting::bit(K::Zombie):0),"correct attribution");
        ck((mode==0&&xp>0)||(mode!=0&&xp==0),"ordinary personal loot only");
        const auto count=drops.get_items().size();ck(hit(true)==0&&drops.get_items().size()==count,"no repeat reward");
    }
    std::cout<<"PASS credited instant splash, no-loot, automatic, contact gas, obstructed and duplicate reward controls.\n";
}
static void retaliation(Chunk_Manager& w){
    Mobs_Update owner;Dropped_Item_Manager rewards;
    Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(K::Zombie);r.hp=1;r.position={14.5f,7,14.5f};
    std::ostringstream out;out<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(out,r);std::istringstream in(out.str());owner.load_wild(in);owner.set_hostiles_enabled(true);
    Mob_Player_View v;v.position={14.5f,7,15.5f};v.survival=true;v.overworld=false;v.night=true;
    std::uint64_t contact=0;
    for(int tick=0;tick<100&&!contact;++tick){
        auto outcome=owner.update_tick(.05f,v,w,rewards);
        for(auto& hit:outcome.player_hits)if(hit.body_contact){contact=hit.body_contact;break;}
    }
    ck(contact!=0,"actual zombie contact");
    auto result=owner.retaliate_body_melee(contact,3,v.position,rewards);
    ck(result&&result->killed&&result->hunted==Hunting::bit(K::Zombie),"personal lethal retaliation");
    ck(!owner.retaliate_body_melee(contact,3,v.position,rewards),"repeat contact cannot reward");
    unsigned xp=0;for(auto& d:rewards.get_items())xp+=d.experience;ck(xp>0,"retaliation contributes ordinary XP");
    std::cout<<"PASS actual zombie body attack and credited retaliation.\n";
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");if(argc==1){native();return 0;}
    ck(argc==3,"arguments");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh world");World_Settings s;s.name="Credited hunt";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=10.5f;s.player_y=7;s.player_z=13.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
        for(int h=7;h<=10;++h){b.set(9,h,10,B::Stone);b.set(11,h,10,B::Stone);b.set(10,h,9,B::Stone);b.set(19,h,8,B::Stone);b.set(21,h,8,B::Stone);b.set(20,h,7,B::Stone);b.set(20,h,9,B::Stone);}
        b.set(10,10,10,B::Stone);b.set(20,10,8,B::Stone);
        b.set(10,7,11,B::Stone_Slab);
        ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"floor");
        std::ofstream out(root/"wild_mobs_superflat.txt");out<<Wild_Mob_Save::magic<<'\n';
        for(auto [kind,p,name]:std::initializer_list<std::tuple<K,glm::vec3,const char*>>{{K::Zombie,{10.5f,7,10.5f},"Hand hunt"},{K::Skeleton,{20.5f,7,8.5f},"Automated hunt"}}){
            Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(kind);r.position=p;r.hp=1;r.custom_name=name;Wild_Mob_Save::write(out,r);
        }
        ck(bool(out),"hostiles");
    }else{
        Ledger l;ck(l.open(root/"advancements.txt")&&l.day(I::Hunt_First)&&!l.day(I::Take_Aim)&&!l.day(I::Hunt_All),"saved milestones");
        ck(l.hunted_mask()==Hunting::bit(K::Zombie)&&l.hunted_count()==1,"only credited hostile, not dispenser");
        std::ifstream in(root/"wild_mobs_superflat.txt");Wild_Mob_Save::Store store;store.load(in);unsigned remaining=0;store.each([&](const auto&r){if(r.custom_name=="Hand hunt"||r.custom_name=="Automated hunt")++remaining;});ck(!remaining,"both deaths actually committed");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(10,7,13);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(mode=="seed"){
        retaliation(w);
        ck(w.set_block_world(19,8,8,B::Copper_Dispenser,1),"dispenser");auto* e=w.get_block_entity(19,8,8);ck(e,"entity");e->slots[0]={B::Healing_Splash,1};ck(w.save_all(),"dispenser saved");
    }else{
        auto* e=w.get_block_entity(19,8,8);ck(e&&e->slots[0].is_empty(),"automated shot spent");
        std::cout<<"PASS two killed actors, only hand zombie credited, first hunt persisted, no aim milestone.\n";
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
