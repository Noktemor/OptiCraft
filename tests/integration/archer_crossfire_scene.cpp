#include "utils/configs/Config_Player.h"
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
static std::map<std::string,float> health(const Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());W::Store store;store.load(in);
    std::map<std::string,float> hp;store.each([&](const auto&r){hp[r.custom_name]=r.hp;});return hp;
}
static void row(std::ostream& out,K kind,glm::vec3 pos,const char* name,float hp=20.f){
    W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(kind);r.tier=2;r.position=pos;r.hp=kind==K::Skeleton?16.f:hp;r.custom_name=name;
    ck(W::valid(r),"valid exact actor row");W::write(out,r);
}
static constexpr float y=705.f;
static constexpr glm::vec3 shooter{8.5f,y,8.5f}, victim{14.5f,y,8.5f}, far_victim{17.5f,y,8.5f}, player{22.5f,y,8.5f};
static void native(Chunk_Manager& w){
    Mobs_Update m;m.set_hostiles_enabled(true);Dropped_Item_Manager drops;
    std::ostringstream out;out<<W::magic<<'\n';row(out,K::Skeleton,shooter,"Shooter");row(out,K::Zombie,victim,"Victim");row(out,K::Zombie,far_victim,"Far");
    std::istringstream in(out.str());m.load_wild(in);
    Mob_Player_View view;view.position=player;view.overworld=false;view.survival=true;view.spawn_radius=32;
    for(int n=0;n<6&&m.debug_counts().hostile<3;++n)m.update_tick(0.f,view,w,drops);
    ck(m.debug_counts().hostile==3,"three live actors");
    const glm::vec3 direction{1,0,0},origin=shooter+glm::vec3(0,1.f,0);
    const auto source=m.trace_archer_arrow(origin-glm::vec3(3,0,0),direction,5.f,0);
    ck(source.target&&source.distance<4.f,"actual skeleton body identity");
    const auto first=m.trace_archer_arrow(origin,direction,18.f,source.target);
    ck(first.target&&first.target!=source.target&&first.distance>2.f&&first.distance<7.f,"nearest non-owner body");
    const auto beyond=m.trace_archer_arrow(victim+glm::vec3(1.f,1.f,0),direction,10.f,source.target);
    ck(beyond.target&&beyond.target!=first.target,"second actor identity");
    auto trace=[&](glm::vec3 at,glm::vec3 dir,float reach,uint64_t who){return m.trace_archer_arrow(at,dir,reach,who);};
    auto projectile=[&](glm::vec3 player_feet,bool wall){
        Dropped_Item_Manager flight;
        ck(!flight.spawn_thrown({B::Arrow,1},origin,{24,0,0},false,4,false,false,Rime_Archer::Arrow_Mark::None,Arrow_Recovery::Normal,Ember_Arrow::Shot::None,false,source.target),"reject fabricated source");
        ck(flight.spawn_thrown({B::Arrow,1},origin,{24,0,0},true,4,false,false,Rime_Archer::Arrow_Mark::None,Arrow_Recovery::Normal,Ember_Arrow::Shot::None,false,source.target),"actual archer flight");
        std::ostringstream saved;flight.save(saved);ck(saved.str()=="OC_DROPS 1 0\n","owner remains transient");
        for(int i=0;i<45;++i){
            flight.update(.025f,w,player_feet,1.8f,nullptr,{},trace);
            auto hits=flight.take_thrown_hits();if(!hits.empty()){ck(hits.size()==1,"single impact");return hits.front();}
        }throw std::runtime_error("no hit");
    };
    const auto hit=projectile(player,false);
    ck(hit.entity&&!hit.hostile&&hit.archer_owner==source.target&&hit.archer_target==first.target,"actual nearest mob before player");
    const auto intercept=projectile({11.5f,y,8.5f},false);
    ck(intercept.entity&&intercept.hostile&&!intercept.archer_target&&intercept.archer_owner==source.target,"near player intercepts first");
    for(int h=int(y);h<int(y)+3;++h)ck(w.set_block_world(11,h,8,B::Stone),"wall");
    const auto blocked=projectile(player,true);ck(!blocked.entity&&!blocked.archer_target,"wall wins");
    for(int h=int(y);h<int(y)+3;++h)ck(w.set_block_world(11,h,8,B::Air),"clear wall");
    const auto before=health(m);
    ck(!m.damage_archer_target(source.target,source.target,4,origin,drops,true),"no self hit");
    ck(!m.damage_archer_target(source.target,UINT64_MAX,4,origin,drops,true),"no stale identity");
    ck(m.damage_archer_target(hit.archer_owner,hit.archer_target,4,hit.segment_start,drops,true),"real physical injury");
    const auto after=health(m);
    ck(after.at("Victim")==before.at("Victim")-4&&after.at("Shooter")==16&&after.at("Far")==20,"only exact hit actor loses HP");
    ck(!m.damage_archer_target(source.target,first.target,4,origin,drops,true),"existing invulnerability");
    ck(m.damage_archer_target(source.target,beyond.target,100,origin,drops,false),"uncredited lethal hit");
    for(const auto& item:drops.get_items())ck(item.experience==0&&item.stack.is_empty(),"mob loot false produces no fresh loot");
    ck(!m.damage_archer_target(source.target,beyond.target,100,origin,drops,true),"no duplicate death payout");
    std::cout<<"PASS actor identity, owner exclusion, nearest actor and player, wall, injury, invulnerability, no XP or duplicate death.\n";
    for(int level:{1}){
        Mobs_Update seated;seated.set_hostiles_enabled(true);
        const auto a=Row_Boats::resident_seat(shooter+glm::vec3(0,.18f,0),0);
        const auto v=Row_Boats::resident_seat(glm::vec3(10.5f,y+float(level)+.18f,8.5f),0);
        std::ostringstream rows;rows<<"OC_BOAT_ANIMALS_1\n";
        unsigned id=0;
        for(const auto& [kind,pos,name]:{std::tuple{K::Skeleton,a,"Shooter"},std::tuple{K::Zombie,v,"Victim"}}){
            W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(kind);r.tier=2;r.position=pos;r.hp=kind==K::Skeleton?16:20;r.custom_name=name;
            rows<<++id<<' ';W::write(rows,r,14);
        }
        std::istringstream input(rows.str());ck(seated.load_boat_animals(&input,[](uint64_t,glm::vec3){return true;}),"seated exact owners");
        Hostile_Mob dummy(K::Skeleton,"Eye",a,2,false);ck(dummy.load_model()&&dummy.seat_in_boat(1,a,0),"actual archer eye");
        const auto start=dummy.get_eye();
        const auto src=seated.trace_archer_arrow(start-glm::vec3(3,.3f,0),{1,0,0},4,0);
        ck(src.target,"seated shooter identity");
        const auto velocity=Hostile_Extras::launch_velocity(start,player+glm::vec3(0,Config::player_eye_height*.55f,0),Config::mob_gravity);
        Dropped_Item_Manager flight;ck(flight.spawn_thrown({B::Arrow,1},start,velocity,true,4,false,false,Rime_Archer::Arrow_Mark::None,Arrow_Recovery::Normal,Ember_Arrow::Shot::None,false,src.target),"seated AI trajectory");
        bool confirmed=false;for(int step=0;step<45;++step){
            flight.update(.05f,w,player,1.8f,nullptr,{},[&](glm::vec3 at,glm::vec3 dir,float reach,uint64_t who){return seated.trace_archer_arrow(at,dir,reach,who);});
            auto hits=flight.take_thrown_hits();if(!hits.empty()){confirmed=hits[0].entity&&!hits[0].hostile&&hits[0].archer_target!=0;std::cout<<"ARC elevation="<<level<<" target="<<hits[0].archer_target<<" player="<<hits[0].hostile<<" position "<<hits[0].position.x<<" "<<hits[0].position.y<<" "<<hits[0].position.z<<"\n";break;}
        }
        ck(confirmed,"actual ballistic seated crossfire");
    }

}
int main(int argc,char**argv)try{
    ck(argc==3,"mode path");ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=fs::path(argv[2]);const std::string mode=argv[1];
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="verify"){
        World_Settings s;ck(f.load(s)&&s.player_vitals,"vitals");
        std::ifstream in(root/"boat_animals.txt");std::string header;ck(bool(std::getline(in,header))&&header=="OC_BOAT_ANIMALS_1","passenger owners");std::map<std::string,float> hp;std::string line;while(std::getline(in,line)){std::istringstream row(line);uint64_t id;W::Record r;ck(bool(row>>id)&&W::read(row,r,14),"passenger row");hp[r.custom_name]=r.hp;}
        ck(hp.contains("Shooter")&&hp.at("Shooter")==16,"shooter not harmed by own arrow");
        ck(hp.contains("Victim")&&hp.at("Victim")<20&&hp.at("Victim")>0,"saved injured other mob");
        std::cout<<"PASS actual skeleton shot damage, victim="<<hp.at("Victim")<<" shooter="<<hp.at("Shooter")<<" player="<<s.player_vitals->health<<'\n';return 0;
    }
    ck(fs::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Archer crossfire";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
    s.game_mode="survival";s.difficulty=1;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.day_time=.75f;
    s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Natural_Regeneration,false);
    s.player_vitals=Player_Vitals::State{20,18,0,0,0,0,0};ck(f.save(s),"settings");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    if(mode=="seed"){
        // Land boats pin the AI bodies, and the raised victim intersects the
        // actual parabolic trajectory (not a fictitious horizontal AI shot).
        for(int x=10;x<=11;++x)for(int z=7;z<=9;++z)b.set(x,1,z,B::Stone);
        const glm::vec3 a=shooter+glm::vec3(0,.18f,0),v=glm::vec3(10.5f,y+1.18f,8.5f);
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
