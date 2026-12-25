#include "entities/items/Dropped_Item.h"
#include "mobs/Mobs_Update.h"
#include "mobs/village/Village_System.h"
#include "mobs/navigation/Navigation_System.h"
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
#include <stdexcept>
#include <thread>

using B=Block_Types;using K=Hostile_Kind;namespace W=Wild_Mob_Save;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr float y=705.f;
static constexpr glm::vec3 shooter{8.5f,y,8.5f},player{22.5f,y,8.5f};
static std::string read(const fs::path& p){std::ifstream in(p);ck(bool(in),"saved file");return {std::istreambuf_iterator<char>(in),{}};}
static void resident_line(std::ostream& out,uint64_t id,glm::vec3 pos,float hp){
    out<<"R "<<id<<' '<<pos.x<<' '<<pos.y<<' '<<pos.z<<" 3 0 0 0 0 0 0 0 0 600 "<<hp<<" 0 \"\"\n";
}
static void guardian_line(std::ostream& out,uint64_t id,glm::vec3 pos,float hp){
    out<<"G "<<id<<' '<<pos.x<<' '<<pos.y<<' '<<pos.z<<' '<<pos.x<<' '<<pos.y<<' '<<pos.z<<' '<<hp<<" \"\"\n";
}
static float guardian_hp(const Village_System& v,uint64_t id){
    std::istringstream in(v.serialize());std::string line;
    while(std::getline(in,line)){std::istringstream r(line);char tag;uint64_t n;glm::vec3 p,q;float hp;
        if(r>>tag>>n&&tag=='G'&&n==id&&r>>p.x>>p.y>>p.z>>q.x>>q.y>>q.z>>hp)return hp;}
    return 0.f;
}
static bool guardian_hostile(const Village_System& v){
    std::vector<Minimap::Marker> marks;v.minimap_positions(marks);
    for(const auto&m:marks)if(m.name=="Golem"&&m.kind==Minimap::Kind::Hostile)return true;
    return false;
}
static void native(Chunk_Manager& w){
    std::ostringstream rows;rows<<"VILLAGE_1 100\n";resident_line(rows,41,{12.5f,y,8.5f},20);guardian_line(rows,42,{16.5f,y,8.5f},100);resident_line(rows,43,{13.5f,y,13.5f},20);
    rows<<"T 41 0 0 0 0 0 0 0 4\nF 41 7\n";
    Village_System v;v.deserialize(rows.str());
    const auto* r=v.boat_resident(41);ck(r&&r->stock.trades==4&&r->food_points==7,"owner and stock");
    const auto shot=v.trace_archer_arrow({10.5f,y+.9f,8.5f},{1,0,0},12);
    ck(shot.target&&shot.domain==Archer_Target_Domain::Village,"real nearest resident");
    const auto guardian=v.trace_archer_arrow({18.5f,y+1.f,8.5f},{-1,0,0},3);
    ck(guardian.target&&guardian.target!=shot.target&&guardian.domain==Archer_Target_Domain::Village,"guardian exact identity");
    // Full flight uses the same tag when the numeric source ID happens to equal a visual ID.
    Dropped_Item_Manager flight;ck(flight.spawn_thrown({B::Arrow,1},{10.5f,y+.9f,8.5f},{24,0,0},true,4,false,false,Rime_Archer::Arrow_Mark::None,Arrow_Recovery::Normal,Ember_Arrow::Shot::None,false,shot.target),"actual NPC arrow");
    std::optional<Thrown_Hit> hit;
    for(int n=0;n<30&&!hit;++n){flight.update(.025f,w,player,1.8f,nullptr,{},[&](glm::vec3 o,glm::vec3 d,float cap,uint64_t){return v.trace_archer_arrow(o,d,cap);});
        auto out=flight.take_thrown_hits();if(!out.empty()){ck(out.size()==1,"one hit");hit=out.front();}}
    ck(hit&&hit->entity&&!hit->hostile&&hit->archer_domain==Archer_Target_Domain::Village&&hit->archer_target==shot.target,"tagged physical resident intercept");
    ck(!v.damage_archer_target(UINT64_MAX,4,shooter),"stale identity");
    ck(v.damage_archer_target(shot.target,4,shooter)&&r->health==16&&r->reputation.score()==0&&r->stock.trades==4&&r->food_points==7,"real damage, no blame or stock loss");
    ck(!v.damage_archer_target(shot.target,4,shooter),"resident cooldown");
    ck(v.damage_archer_target(guardian.target,4,shooter)&&guardian_hp(v,42)==96&&!guardian_hostile(v),"guardian damage, no player hostility");
    ck(!v.damage_archer_target(guardian.target,4,shooter),"guardian cooldown");
    Mob_Nav::System nav;for(int tick=0;tick<12;++tick)v.tick(.1f,player,true,w,nav,{},[](auto,float,float){return false;});
    ck(v.damage_archer_target(guardian.target,4,shooter)&&guardian_hp(v,42)==92&&!guardian_hostile(v),"guardian cooldown expires");
    ck(v.damage_archer_target(shot.target,100,shooter)&&!r->alive()&&v.boat_resident(43)->reputation.score()==0&&!guardian_hostile(v),"death no false witness or hostility");
    ck(!v.damage_archer_target(shot.target,4,shooter),"no repeated death");
    // Existing automatic arrow interaction and a credited player arrow remain distinct.
    Village_System auto_v;auto_v.deserialize(rows.str());std::string feedback;
    ck(auto_v.aim({10.5f,y+.9f,8.5f},{1,0,0},3)>=0&&auto_v.interact(false,true,shooter,{},true,feedback,4,{},nullptr,{},false,&w,false),"uncredited resident arrow");
    ck(auto_v.boat_resident(41)->reputation.score()==0&&!guardian_hostile(auto_v),"automatic arrow never blames player");
    ck(auto_v.aim({18.5f,y+1,8.5f},{-1,0,0},3)>=0&&auto_v.interact(false,true,shooter,{},true,feedback,4,{},nullptr,{},false,&w,false)&&!guardian_hostile(auto_v),"automated guardian arrow");
    ck(auto_v.aim({18.5f,y+1,8.5f},{-1,0,0},3)>=0&&auto_v.interact(false,true,shooter,{},true,feedback,4,{},nullptr,{},false,&w,true)&&guardian_hostile(auto_v),"credited player attack still angers guardians");
    std::cout<<"PASS physical resident and guardian arrow, ID domains, cooldown expiry, death/witness, neutral NPC/dispenser and credited player retaliation.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3,"mode path");ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=fs::path(argv[2]);const std::string mode=argv[1];
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode.starts_with("verify")){
        World_Settings s;ck(f.load(s)&&s.player_vitals&&s.player_vitals->health==20,"player untouched");
        Village_System v;v.deserialize(read(root/"villagers.txt"));
        if(mode=="verify-resident"){
            auto* r=v.boat_resident(41);ck(r&&r->health==16&&r->reputation.score()==0&&r->stock.trades==4&&r->food_points==7,"same resident health/stock/reputation");
            std::cout<<"PASS actual resident20->16, player20; saved owner unchanged.\n";
        }else{ck(mode=="verify-guardian"&&guardian_hp(v,42)==96,"actual guardian100->96");std::cout<<"PASS actual guardian100->96, player20.\n";}
        return 0;
    }
    ck(fs::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Archer village";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
    s.game_mode="survival";s.difficulty=1;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.day_time=.75f;
    s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Natural_Regeneration,false);
    s.player_vitals=Player_Vitals::State{20,18,0,0,0,0,0};ck(f.save(s),"settings");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    if(mode.starts_with("seed")){
        const auto a=shooter+glm::vec3(0,.18f,0);
        std::ofstream boats(root/"row_boats.txt");std::ofstream village(root/"villagers.txt");village<<"VILLAGE_1 100\n";
        if(mode=="seed-resident"){
            for(int x=10;x<=11;++x)for(int z=7;z<=9;++z)b.set(x,1,z,B::Stone);
            const glm::vec3 p{10.5f,y+1.18f,8.5f};boats<<"OPTICRAFT_ROW_BOATS 3\n2 2\n"<<a.x<<' '<<a.y<<' '<<a.z<<" 0 0 1\n"<<p.x<<' '<<p.y<<' '<<p.z<<" 0 41 0\n";
            resident_line(village,41,Row_Boats::resident_seat(p,0),20);village<<"T 41 0 0 0 0 0 0 0 4\nF 41 7\n";
        }else{
            ck(mode=="seed-guardian","guardian mode");
            // Raised platform holds the tall guardian within the ballistic arc.
            // Gap prevents it reaching the seated archer before the first shot.
            for(int x=10;x<=12;++x)for(int z=5;z<=11;++z)b.set(x,0,z,B::Air);
            for(int x=13;x<=15;++x)for(int z=7;z<=9;++z)b.set(x,1,z,B::Stone);
            boats<<"OPTICRAFT_ROW_BOATS 3\n1 2\n"<<a.x<<' '<<a.y<<' '<<a.z<<" 0 0 1\n";
            guardian_line(village,42,{14.5f,y+1,8.5f},100);
        }
        ck(bool(village)&&bool(boats),"village and boat seeds");
        std::ofstream actors(root/"boat_animals.txt");actors<<"OC_BOAT_ANIMALS_1\n1 ";W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(K::Skeleton);r.tier=2;r.position=Row_Boats::resident_seat(a,0);r.hp=16;r.custom_name="Shooter";W::write(actors,r,14);ck(bool(actors),"actual seated shooter");
    }
    ck(f.save_chunk(0,22,0,key,b)&&f.flush_chunks(key),"floor");
    if(mode.starts_with("seed"))return 0;
    ck(mode=="native","native");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0),"resident");native(w);return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
