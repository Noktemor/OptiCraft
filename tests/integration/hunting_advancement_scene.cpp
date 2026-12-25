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
static Hunting::Mask strike(K kind,bool survival,bool automated,float damage,bool loot){
    Mobs_Update owner;Dropped_Item_Manager drops;owner.set_hostiles_enabled(true);ck(owner.summon_enemy(kind,1,{16,7,16})==1,"actual spawn");
    auto r=mob(owner);const glm::vec3 dir(0,0,-1);glm::vec3 eye=r.position+glm::vec3(0,hostile_stats(kind).height*.55f,3);
    if(owner.aim(eye,dir,5)<0){eye.y=r.position.y+hostile_stats(kind).height*.35f;ck(owner.aim(eye,dir,5)>=0,"actual ray");}
    Mob_Interact_Input in;in.left_click=true;in.block_targets_entity=true;in.survival=survival;in.uncredited_projectile=automated;in.projectile_damage=damage;in.player.position=eye;in.player.mob_loot=loot;
    const auto result=owner.interact(in,drops);return result.hunted_species;
}
static std::string bytes(const Ledger& l){std::ostringstream out;l.write(out);return out.str();}
static bool load(Ledger& l,const std::string& b){std::istringstream in(b);return l.read(in);}
static void native(){
    Ledger l;
    ck(!l.record_hunting(Hunting::required)&&!l.eligible(I::Hunt_All),"needs first kill");
    ck(l.earn(I::Hunt_First,1),"first");
    for(K k:{K::Zombie,K::Skeleton,K::Spider,K::Witch,K::Slime,K::Emberback}){
        ck(strike(k,true,false,1000,true)==Hunting::bit(k),"credited admitted kill");
        ck(strike(k,true,true,1000,true)==0&&strike(k,false,false,1000,true)==0,"automation and creative not credited");
        ck(strike(k,true,false,1,false)==0,"nonlethal not credited");
    }
    ck(strike(K::Zombie,true,false,1000,false)==Hunting::bit(K::Zombie),"mob loot rule independent");
    ck(!l.record_hunting(Hunting::Mask(1)<<13),"reserved kind rejected");
    const auto missing=Hunting::bit(K::MineSpinner);
    ck(l.record_hunting(Hunting::required&~missing)&&l.hunted_count()==11&&!l.eligible(I::Hunt_All),"partial list");
    ck(l.record_hunting(Hunting::bit(K::HeathwatchGuard))&&l.hunted_count()==11,"optional creature not required");
    ck(!l.record_hunting(Hunting::required&~missing)&&!l.earn(I::Hunt_All,2),"repeat and early full blocked");
    ck(l.earn(I::Take_Aim,3),"aim");
    ck(l.earn(I::Breed_Animal,1)&&l.record_breeding(Husbandry::bit(Husbandry::Species::Cow)),"existing husbandry data");
    const auto partial=bytes(l);ck(partial.starts_with("OPTICRAFT_ADVANCEMENTS 9\n"),"v9 format");Ledger reopened;ck(load(reopened,partial)&&reopened.hunted_count()==11&&reopened.day(I::Take_Aim)==3&&reopened.bred_count()==1,"v9 reload both masks");
    ck(reopened.record_hunting(missing)&&reopened.earn(I::Hunt_All,4)&&reopened.hunted_count()==12,"full list");
    const auto full=bytes(reopened);Ledger end;ck(load(end,full)&&end.day(I::Hunt_All)==4,"full exact load");
    const auto mask_pos=full.find_last_of('\n',full.size()-2)+1;
    ck(!load(end,full.substr(0,mask_pos)+"0\n")&&bytes(end)==full,"invalid completed checklist");
    ck(!load(end,full.substr(0,mask_pos)+"8388608x\n")&&!load(end,full.substr(0,mask_pos)+"8192\n"),"malformed and reserved mask");
    std::cout<<"PASS six actual credited kills, creative/automated/nonlethal controls, 12-species ledger and strict v9 save/reopen.\n";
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
        Ledger l;ck(l.open(root/"advancements.txt")&&l.day(I::Hunt_First)&&l.day(I::Take_Aim)&&!l.day(I::Hunt_All),"saved milestones");
        ck(l.hunted_mask()==Hunting::bit(K::Zombie)&&l.hunted_count()==1,"only credited hostile, not dispenser");
        std::ifstream in(root/"wild_mobs_superflat.txt");Wild_Mob_Save::Store store;store.load(in);unsigned remaining=0;store.each([&](const auto&r){if(r.custom_name=="Hand hunt"||r.custom_name=="Automated hunt")++remaining;});ck(!remaining,"both deaths actually committed");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(10,7,13);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(mode=="seed"){
        ck(w.set_block_world(19,8,8,B::Copper_Dispenser,1),"dispenser");auto* e=w.get_block_entity(19,8,8);ck(e,"entity");e->slots[0]={B::Arrow,1};ck(w.save_all(),"dispenser saved");
    }else{
        auto* e=w.get_block_entity(19,8,8);ck(e&&e->slots[0].is_empty(),"automated shot spent");
        std::cout<<"PASS two killed actors, only hand zombie credited, aim and first hunt persisted.\n";
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
