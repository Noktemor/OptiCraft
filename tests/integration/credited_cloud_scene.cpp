#include "entities/effects/Lingering_Potion_Cloud.h"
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
static void native(Chunk_Manager& w){
    for(int mode=0;mode<4;++mode){
        using W=Wild_Mob_Save::Record;Mobs_Update owner;Dropped_Item_Manager drops;
        W r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(K::Zombie);r.hp=1;r.position={14.5f,7,14.5f};
        std::ostringstream out;out<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(out,r);std::istringstream in(out.str());owner.load_wild(in);owner.set_hostiles_enabled(true);
        Mob_Player_View v;v.position={14.5f,7,18.5f};v.survival=false;v.overworld=false;v.night=true;
        for(int i=0;i<5&&owner.hostile_positions().empty();++i)owner.update_tick(.05f,v,w,drops);
        ck(!owner.hostile_positions().empty(),"actual zombie awake");
        const auto pos=owner.hostile_positions().front();
        Lingering_Potion::Cloud cloud{pos+glm::vec3(0,.1f,0),*potion_of(B::Healing_Lingering_II)};
        cloud.player_credit=mode!=2;Hunting::Mask mask=0;
        while(!cloud.advance()){}
        ck(owner.apply_instant_cloud(cloud,[](auto,auto){return false;},&drops,mode!=1,&mask)==0,"blocked cloud");
        ck(owner.apply_instant_cloud(cloud,[](auto,auto){return true;},&drops,mode!=1,mode==3?nullptr:&mask)==1,"one actual dose");
        ck(owner.hostile_positions().empty(),"actual killed");
        unsigned xp=0;for(auto& d:drops.get_items())xp+=d.experience;
        ck(mask==(mode<2?Hunting::bit(K::Zombie):0),"attribution");
        ck((mode==0&&xp>0)||(mode!=0&&xp==0),"loot ownership");
        ck(owner.apply_instant_cloud(cloud,[](auto,auto){return true;},&drops,true,&mask)==0,"no duplicate dose");
        std::ostringstream stored;Lingering_Potion::save(stored,{cloud});ck(stored.str()=="OC_POTION_CLOUDS 1 0\n","instant cloud remains transient");
    }
    std::cout<<"PASS four ownership modes, blocked and repeated contact, transient instant cloud.\n";
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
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
        native(w);
        ck(w.set_block_world(19,8,8,B::Copper_Dispenser,1),"dispenser");auto* e=w.get_block_entity(19,8,8);ck(e,"entity");e->slots[0]={B::Healing_Lingering,1};ck(w.save_all(),"dispenser saved");
    }else{
        auto* e=w.get_block_entity(19,8,8);ck(e&&e->slots[0].is_empty(),"automated shot spent");
        std::cout<<"PASS two killed actors, only hand lingering zombie credited, first hunt persisted, no aim milestone.\n";
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
