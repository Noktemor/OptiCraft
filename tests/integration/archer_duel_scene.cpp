#include "entities/items/Dropped_Item.h"
#include "entities/hostile/Hostile_Mob.h"
#include "entities/hostile/Hostile_Extras.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/transport/Row_Boats.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <map>
#include <stdexcept>
#include <thread>

using B=Block_Types;using K=Hostile_Kind;namespace W=Wild_Mob_Save;namespace fs=std::filesystem;
static void ck(bool x,const char* msg){if(!x)throw std::runtime_error(msg);}
static std::map<std::string,float> seated_health(const Mobs_Update& m){
    std::ostringstream out;m.save_boat_animals(out);std::istringstream in(out.str());std::string line;std::getline(in,line);std::map<std::string,float> hp;
    while(std::getline(in,line)){std::istringstream row(line);uint64_t id;W::Record r;ck(bool(row>>id)&&W::read(row,r,14),"exact seated owner");hp[r.custom_name]=r.hp;}
    return hp;
}
static constexpr float y=705.f;
static constexpr glm::vec3 shooter{8.5f,y,8.5f},victim{10.f,y,8.5f},player{22.5f,y,8.5f};
static void native(Chunk_Manager& w){
    for(K archer:{K::Skeleton,K::RimeArcher})for(int scenario=0;scenario<4;++scenario){
        const bool melee=scenario==1,known=scenario!=2,wall=scenario==3;
        const K source_kind=melee?K::Zombie:K::Skeleton;
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        const auto a=Row_Boats::resident_seat(shooter+glm::vec3(0,.18f,0),0);
        const auto v=Row_Boats::resident_seat(glm::vec3(13.5f,y+.18f,8.5f),0);
        std::ostringstream rows;rows<<"OC_BOAT_ANIMALS_1\n";
        unsigned id=0;for(const auto& [kind,pos,name]:{std::tuple{source_kind,a,"Shooter"},std::tuple{archer,v,"Victim"}}){
            W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(kind);r.tier=2;r.position=pos;r.hp=kind==K::Zombie?20:16;r.custom_name=name;
            rows<<++id<<' ';W::write(rows,r,14);
        }
        std::istringstream in(rows.str());ck(mobs.load_boat_animals(&in,[](uint64_t,glm::vec3){return true;}),"two exact real characters");
        const auto source=mobs.trace_archer_arrow(a+glm::vec3(-2,.8f,0),{1,0,0},3.f,0);
        const auto target=mobs.trace_archer_arrow(v+glm::vec3(2,.8f,0),{-1,0,0},3.f,source.target);
        ck(source.target&&target.target&&source.target!=target.target,"exact identities");
        ck(mobs.damage_hostile_crossfire(known?source.target:UINT64_MAX,target.target,4,a,drops,true,!melee),"injury by real opponent");
        ck(seated_health(mobs).at("Victim")==12,"injury only target");
        if(wall)for(int h=int(y);h<int(y)+3;++h)ck(w.set_block_world(11,h,8,B::Stone),"wall");
        Mob_Player_View view;view.position=player;view.overworld=false;view.survival=true;view.alive=false;view.natural_spawning=false;view.spawn_radius=32;view.night=true;
        std::optional<Mob_Result::Potion_Throw> shot;
        for(int n=0;n<85&&!shot;++n){
            const auto step=mobs.update_tick(.05f,view,w,drops);
            ck(!step.player_damage&&!step.hunted_species,"no player combat or credit");
            if(!step.witch_throws.empty()){
                ck(step.witch_throws.size()==1,"single actual revenge shot");shot=step.witch_throws.front();
            }
        }
        ck(bool(shot)==(known&&!wall),"only live visible opponent releases a shot");
        if(wall)for(int h=int(y);h<int(y)+3;++h)ck(w.set_block_world(11,h,8,B::Air),"clear wall");
        if(shot){
            ck(shot->type==B::Arrow&&shot->archer_owner==target.target&&shot->aimed_contact==source.target&&shot->velocity.x<0,"exact opponent aimed away from player");
            ck((shot->arrow_mark==Rime_Archer::Arrow_Mark::Rime)==(archer==K::RimeArcher),"ordinary and glacial projectile ownership");
            Dropped_Item_Manager flight;
            ck(flight.spawn_thrown({shot->type,1},shot->origin,shot->velocity,true,4,false,false,shot->arrow_mark,Arrow_Recovery::Normal,Ember_Arrow::Shot::None,false,shot->archer_owner),"actual return projectile");
            bool hit=false;
            for(int n=0;n<45;++n){
                flight.update(.025f,w,player,1.8f,nullptr,{},[&](glm::vec3 o,glm::vec3 d,float r,uint64_t owner){return mobs.trace_archer_arrow(o,d,r,owner);});
                auto events=flight.take_thrown_hits();if(events.empty())continue;
                ck(events.size()==1&&events[0].entity&&!events[0].hostile&&events[0].archer_target==source.target,"actual arrow hits opponent only");
                ck(mobs.damage_archer_target(events[0].archer_owner,events[0].archer_target,4,events[0].segment_start,drops,true),"physical counterhit");
                hit=true;break;
            }
            ck(hit&&seated_health(mobs).at("Shooter")==(melee?16:12),"counterhit HP exact");
            ck(drops.get_items().empty(),"no loot or XP on nonlethal duel");
        }
        std::cout<<"PASS archer "<<unsigned(archer)<<" scenario "<<scenario<<": exact real revenge and ballistic outcome.\n";
    }
}
int main(int argc,char**argv)try{
    ck(argc==3,"mode path");ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=fs::path(argv[2]);const std::string mode=argv[1];
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="verify"){
        World_Settings s;ck(f.load(s)&&s.player_vitals,"vitals");
        std::ifstream in(root/"boat_animals.txt");std::string header;ck(bool(std::getline(in,header))&&header=="OC_BOAT_ANIMALS_1","passenger owners");std::map<std::string,float> hp;std::string line;while(std::getline(in,line)){std::istringstream row(line);uint64_t id;W::Record r;ck(bool(row>>id)&&W::read(row,r,14),"passenger row");hp[r.custom_name]=r.hp;}
        ck(hp.contains("Shooter")&&hp.at("Shooter")<16&&hp.at("Shooter")>0,"shooter hurt by actual zombie retaliation");
        ck(hp.contains("Victim")&&hp.at("Victim")<=12&&hp.at("Victim")>0&&s.player_vitals->health==20,"victim injured, player untouched");
        std::cout<<"PASS actual two-way mob duel, victim="<<hp.at("Victim")<<" shooter="<<hp.at("Shooter")<<" player="<<s.player_vitals->health<<'\n';return 0;
    }
    ck(fs::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Archer duel";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
    s.game_mode="survival";s.difficulty=1;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.day_time=.75f;
    s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Natural_Regeneration,false);
    s.player_vitals=Player_Vitals::State{20,18,0,0,0,0,0};ck(f.save(s),"settings");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    if(mode=="seed"){
        // Land boats pin the AI bodies, and the raised victim intersects the
        // actual parabolic trajectory (not a fictitious horizontal AI shot).
        for(int x=10;x<=11;++x)for(int z=7;z<=9;++z)b.set(x,1,z,B::Stone);
        const glm::vec3 a=shooter+glm::vec3(0,.18f,0),v=glm::vec3(10.f,y+1.18f,8.5f);
        std::ofstream boats(root/"row_boats.txt");boats<<"OPTICRAFT_ROW_BOATS 3\n2 3\n"<<a.x<<' '<<a.y<<' '<<a.z<<" 0 0 1\n"<<v.x<<' '<<v.y<<' '<<v.z<<" 0 0 2\n";ck(bool(boats),"two stable land boats");
        std::ofstream actors(root/"boat_animals.txt");actors<<"OC_BOAT_ANIMALS_1\n";
        for(const auto& [kind,pos,id,name]:{std::tuple{K::Skeleton,a,1,"Shooter"},std::tuple{K::Zombie,v,2,"Victim"}}){
            W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(kind);r.tier=2;r.position=Row_Boats::resident_seat(pos,0);r.hp=kind==K::Skeleton?16:20;r.custom_name=name;
            actors<<id<<' ';W::write(actors,r,14);
        }
        ck(bool(actors),"two seated actor owners");
    }
    ck(f.save_chunk(0,22,0,key,b)&&f.flush_chunks(key),"floor");
    if(mode=="seed")return 0;
    ck(mode=="native","native");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0),"resident");native(w);
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
