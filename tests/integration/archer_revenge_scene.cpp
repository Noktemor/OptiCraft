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
    for(int scenario=0;scenario<3;++scenario){
        const bool known=scenario!=0,wall=scenario==2;
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        const auto a=Row_Boats::resident_seat(shooter+glm::vec3(0,.18f,0),0);
        const auto v=Row_Boats::resident_seat(victim+glm::vec3(0,1.18f,0),0);
        std::ostringstream rows;rows<<"OC_BOAT_ANIMALS_1\n";
        unsigned id=0;for(const auto& [kind,pos,name]:{std::tuple{K::Skeleton,a,"Shooter"},std::tuple{K::Zombie,v,"Victim"}}){
            W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(kind);r.tier=2;r.position=pos;r.hp=kind==K::Skeleton?16:20;r.custom_name=name;
            rows<<++id<<' ';W::write(rows,r,14);
        }
        std::istringstream in(rows.str());ck(mobs.load_boat_animals(&in,[](uint64_t,glm::vec3){return true;}),"two real seated owners");
        const auto source=mobs.trace_archer_arrow(a+glm::vec3(-2,.8f,0),{1,0,0},3.f,0);
        const auto target=mobs.trace_archer_arrow(v+glm::vec3(2,.8f,0),{-1,0,0},2.5f,source.target);
        ck(source.target&&target.target&&source.target!=target.target,"physical actor identities");
        ck(mobs.damage_archer_target(known?source.target:UINT64_MAX,target.target,4,a,drops,true),"actual injury");
        ck(seated_health(mobs).at("Victim")==16,"victim health after arrow");
        if(wall)for(int h=int(y);h<int(y)+3;++h)ck(w.set_block_world(9,h,8,B::Stone),"LOS wall");
        Mob_Player_View view;view.position=player;view.overworld=false;view.survival=true;view.alive=false;view.natural_spawning=false;view.spawn_radius=32;view.night=true;
        bool fought=false;
        for(int n=0;n<80;++n){
            const auto step=mobs.update_tick(.05f,view,w,drops);
            ck(!step.player_damage&&!step.hunted_species&&step.witch_throws.empty(),"no player-directed attack or credit");
            const auto hp=seated_health(mobs);
            if(hp.at("Shooter")<16){fought=true;ck(hp.at("Shooter")==13,"exact uncredited zombie melee HP");break;}
        }
        ck(fought==(known&&!wall),"retaliation targets a live exact source only and respects walls");
        if(wall)for(int h=int(y);h<int(y)+3;++h)ck(w.set_block_world(9,h,8,B::Air),"clear LOS wall");
        ck(drops.get_items().empty(),"no fabricated loot or XP");
        std::cout<<"PASS "<<(wall?"wall: no attack":known?"live source: actual AI melee against skeleton":"missing source: no attack")<<" and no player damage.\n";
    }
    {
        // Ordinary free zombie follows the actual source, not the distant player.
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        const auto a=Row_Boats::resident_seat(shooter+glm::vec3(0,.18f,0),0),z=glm::vec3(12.5f,y,8.9f);
        W::Record shooter_row;shooter_row.group=W::Group::Hostile;shooter_row.kind=unsigned(K::Skeleton);shooter_row.tier=2;shooter_row.hp=16;shooter_row.position=a;shooter_row.custom_name="Shooter";
        std::ostringstream boat;boat<<"OC_BOAT_ANIMALS_1\n1 ";W::write(boat,shooter_row,14);std::istringstream input(boat.str());
        ck(mobs.load_boat_animals(&input,[](uint64_t,glm::vec3){return true;}),"fixed actual shooter");
        W::Record zombie;zombie.group=W::Group::Hostile;zombie.kind=unsigned(K::Zombie);zombie.tier=2;zombie.hp=20;zombie.position=z;zombie.custom_name="Chaser";
        std::ostringstream wild;wild<<W::magic<<'\n';W::write(wild,zombie);std::istringstream rows(wild.str());mobs.load_wild(rows);
        Mob_Player_View view;view.position=player;view.overworld=false;view.survival=true;view.alive=false;view.natural_spawning=false;view.spawn_radius=32;view.night=true;
        for(int n=0;n<10&&mobs.debug_counts().hostile!=2;++n)mobs.update_tick(0,view,w,drops);
        ck(mobs.debug_counts().hostile==2,"free target restored");
        const auto source=mobs.trace_archer_arrow(a+glm::vec3(-2,.8f,0),{1,0,0},3,0);
        const auto target=mobs.trace_archer_arrow(z+glm::vec3(2,.8f,0),{-1,0,0},3,source.target);
        ck(source.target&&target.target&&mobs.damage_archer_target(source.target,target.target,4,a,drops,true),"free target injury");
        bool fought=false;
        for(int n=0;n<200;++n){auto result=mobs.update_tick(.05f,view,w,drops);ck(!result.player_damage&&!result.hunted_species,"no player hit while chasing");
            if(seated_health(mobs).at("Shooter")<16){fought=true;break;}}
        ck(fought,"free zombie pursues and hits archer");
        std::cout<<"PASS ordinary walking revenge against real skeleton, not player.\n";
    }
    Hostile_Mob direct(K::Zombie,"Timer",victim,2,false);ck(direct.load_model(),"actual zombie model");
    ck(direct.begin_revenge(9876,shooter)&&direct.revenge_contact()==9876,"exact runtime opponent");
    for(int i=0;i<239;++i)direct.advance_revenge();ck(direct.revenge_contact()==9876,"bounded pursuit still live");
    direct.advance_revenge();ck(!direct.revenge_contact(),"expires without a persisted target");
    ck(direct.begin_revenge(9876,shooter),"new attack");
    direct.take_damage(1,{12,705,8});ck(!direct.revenge_contact(),"new physical attacker supersedes old target");
    std::cout<<"PASS 240-tick limit and direct hit supersedes revenge.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3,"mode path");ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=fs::path(argv[2]);const std::string mode=argv[1];
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="verify"){
        World_Settings s;ck(f.load(s)&&s.player_vitals,"vitals");
        std::ifstream in(root/"boat_animals.txt");std::string header;ck(bool(std::getline(in,header))&&header=="OC_BOAT_ANIMALS_1","passenger owners");std::map<std::string,float> hp;std::string line;while(std::getline(in,line)){std::istringstream row(line);uint64_t id;W::Record r;ck(bool(row>>id)&&W::read(row,r,14),"passenger row");hp[r.custom_name]=r.hp;}
        ck(hp.contains("Shooter")&&hp.at("Shooter")<16&&hp.at("Shooter")>0,"shooter hurt by actual zombie retaliation");
        ck(hp.contains("Victim")&&hp.at("Victim")<=16&&hp.at("Victim")>0&&s.player_vitals->health==20,"victim injured, player untouched");
        std::cout<<"PASS actual zombie retaliation, victim="<<hp.at("Victim")<<" shooter="<<hp.at("Shooter")<<" player="<<s.player_vitals->health<<'\n';return 0;
    }
    ck(fs::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Archer revenge";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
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
