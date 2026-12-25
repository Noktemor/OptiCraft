#include "entities/items/Dropped_Item.h"
#include "entities/hostile/Hostile_Mob.h"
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
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr float y=705.f;
static constexpr glm::vec3 source_pos{8.5f,y,8.5f},animal_pos{14.5f,y,8.5f},other_pos{17.5f,y,8.5f},player{22.5f,y,8.5f};
struct Species{W::Group group;unsigned kind;float height,hp;const char* name;};
static const Species species[]{
    {W::Group::Pig,0,Config::pig_height,10,"pig"},
    {W::Group::Passive,unsigned(Passive_Kind::Cow),1.4f,10,"cow"},
    {W::Group::Passive,unsigned(Passive_Kind::Sheep),1.3f,8,"sheep"},
    {W::Group::Passive,unsigned(Passive_Kind::Chicken),.55f,4,"chicken"},
    {W::Group::Horse,0,Config::horse_height,10,"horse"}
};
static W::Record record(W::Group group,unsigned kind,glm::vec3 pos,float hp,const char* name){
    W::Record r;r.group=group;r.kind=kind;r.tier=group==W::Group::Hostile?2:0;r.position=pos;r.hp=hp;r.custom_name=name;
    ck(W::valid(r),"valid actor record");return r;
}
static std::map<std::string,float> health(const Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());W::Store store;store.load(in);
    std::map<std::string,float> hp;store.each([&](const auto&r){hp[r.custom_name]=r.hp;});return hp;
}
static void native(Chunk_Manager& w){
    for(auto& c:species)for(int mode=0;mode<3;++mode){
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        std::ostringstream out;out<<W::magic<<'\n';
        W::write(out,record(W::Group::Hostile,unsigned(K::Skeleton),source_pos,16,"Shooter"));
        W::write(out,record(c.group,c.kind,animal_pos,c.hp,"Animal"));
        W::write(out,record(W::Group::Hostile,unsigned(K::Zombie),other_pos,20,"Behind"));
        std::istringstream in(out.str());mobs.load_wild(in);
        Mob_Player_View view;view.position=player;view.overworld=false;view.survival=true;view.alive=false;view.natural_spawning=false;view.spawn_radius=32;
        for(int n=0;n<6;++n)mobs.update_tick(0,view,w,drops);
        const auto source=mobs.trace_archer_arrow(source_pos+glm::vec3(-2,.8f,0),{1,0,0},3.5f,0);
        ck(source.target&&source.domain==Archer_Target_Domain::Hostile,"actual skeleton exact owner");
        const auto direction=glm::vec3(1,0,0);
        const auto origin=animal_pos+glm::vec3(-2.8f,c.height*.55f,0);
        const auto animal=mobs.trace_archer_arrow(origin,direction,9.f,source.target);
        ck(animal.target&&animal.domain==Archer_Target_Domain::Animal&&animal.distance<4,"animal intercepts before next hostile");
        Dropped_Item_Manager flight;
        ck(flight.spawn_thrown({B::Arrow,1},origin,{24,0,0},true,4,false,false,Rime_Archer::Arrow_Mark::None,Arrow_Recovery::Normal,Ember_Arrow::Shot::None,false,source.target),"actual mob projectile");
        std::optional<Thrown_Hit> hit;
        for(int n=0;n<30&&!hit;++n){flight.update(.025f,w,player,1.8f,nullptr,{},[&](glm::vec3 o,glm::vec3 d,float r,uint64_t id){return mobs.trace_archer_arrow(o,d,r,id);});
            auto h=flight.take_thrown_hits();if(!h.empty()){ck(h.size()==1,"one collision");hit=h.front();}}
        ck(hit&&hit->entity&&!hit->hostile&&hit->archer_domain==Archer_Target_Domain::Animal&&hit->archer_target==animal.target,"tagged exact animal collision");
        ck(!mobs.damage_archer_animal(UINT64_MAX,4,origin,drops,w,true),"stale identity rejected");
        const float raw=mode==0?1.f:100.f;
        ck(mobs.damage_archer_animal(hit->archer_target,raw,hit->segment_start,drops,w,mode!=2),"exact damage admission");
        const auto hp=health(mobs);ck(hp.at("Shooter")==16&&hp.at("Behind")==20,"no injury to neighboring hosts");
        if(mode==0){ck(hp.at("Animal")==c.hp-1,"only target loses HP");ck(drops.get_items().empty(),"nonlethal no loot");}
        else{
            ck(!hp.contains("Animal"),"dead actor not saved");
            if(mode==2)ck(drops.get_items().empty(),"doMobLoot false");
            for(const auto& item:drops.get_items())ck(item.experience==0,"no player XP");
            const size_t n=drops.get_items().size();ck(!mobs.damage_archer_animal(hit->archer_target,100,origin,drops,w,true)&&drops.get_items().size()==n,"no duplicate payout");
        }
        std::cout<<"PASS "<<c.name<<" mode "<<mode<<": exact tagged collision, health and loot ownership.\n";
    }
    // The two identity allocators are distinct. Equal numeric IDs must not
    // be interpreted as self-collision when the target belongs to fauna.
    Dropped_Item_Manager flight;constexpr uint64_t id=42;
    ck(flight.spawn_thrown({B::Arrow,1},source_pos+glm::vec3(0,1,0),{24,0,0},true,4,false,false,Rime_Archer::Arrow_Mark::None,Arrow_Recovery::Normal,Ember_Arrow::Shot::None,false,id),"synthetic numerical collision");
    flight.update(.025f,w,player,1.8f,nullptr,{},[](auto,auto,float reach,uint64_t owner){return Archer_Arrow_Hit{reach*.5f,owner,Archer_Target_Domain::Animal};});
    auto hits=flight.take_thrown_hits();ck(hits.size()==1&&hits[0].archer_domain==Archer_Target_Domain::Animal&&hits[0].archer_target==id,"passive equal numeric ID accepted");
    std::cout<<"PASS separate identity domains.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3,"mode path");ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=fs::path(argv[2]);const std::string mode=argv[1];
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="verify"){
        World_Settings s;ck(f.load(s)&&s.player_vitals,"vitals");
        std::ifstream in(root/"boat_animals.txt");std::string line;ck(bool(std::getline(in,line))&&line=="OC_BOAT_ANIMALS_1","passenger owners");
        std::map<std::string,float> hp;
        while(std::getline(in,line)){std::istringstream row(line);uint64_t id;W::Record r;ck(bool(row>>id)&&W::read(row,r,14),"exact row");hp[r.custom_name]=r.hp;}
        ck(hp.contains("Shooter")&&hp.at("Shooter")==16&&hp.contains("Cow")&&hp.at("Cow")==6&&s.player_vitals->health==20,"actual intercepted shot");
        std::cout<<"PASS actual cow 10->6 HP, skeleton16, player20; exact saved owners.\n";return 0;
    }
    ck(fs::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Archer animal";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
    s.game_mode="survival";s.difficulty=1;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.day_time=.75f;
    s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Natural_Regeneration,false);
    s.player_vitals=Player_Vitals::State{20,18,0,0,0,0,0};ck(f.save(s),"settings");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    if(mode=="seed"){
        for(int x=10;x<=11;++x)for(int z=7;z<=9;++z)b.set(x,1,z,B::Stone);
        const glm::vec3 a=source_pos+glm::vec3(0,.18f,0),v{10.5f,y+1.18f,8.5f};
        std::ofstream boats(root/"row_boats.txt");boats<<"OPTICRAFT_ROW_BOATS 3\n2 3\n"<<a.x<<' '<<a.y<<' '<<a.z<<" 0 0 1\n"<<v.x<<' '<<v.y<<' '<<v.z<<" 0 0 2\n";ck(bool(boats),"two stable dry boats");
        std::ofstream actors(root/"boat_animals.txt");actors<<"OC_BOAT_ANIMALS_1\n1 ";
        W::write(actors,record(W::Group::Hostile,unsigned(K::Skeleton),Row_Boats::resident_seat(a,0),16,"Shooter"),14);
        actors<<"2 ";W::write(actors,record(W::Group::Passive,unsigned(Passive_Kind::Cow),Row_Boats::animal_seat(v,0),10,"Cow"),14);
        ck(bool(actors),"seated actor owners");
    }
    ck(f.save_chunk(0,22,0,key,b)&&f.flush_chunks(key),"floor");
    if(mode=="seed")return 0;
    ck(mode=="native","native");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0),"resident");native(w);return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
