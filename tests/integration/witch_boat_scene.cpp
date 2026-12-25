#include "mobs/Mobs_Update.h"
#include "world/transport/Boat_Growth.h"
#include "world/transport/Row_Boats.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/player/Inventory.h"
#include "entities/items/Dropped_Item.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using Record=Wild_Mob_Save::Record;using Group=Wild_Mob_Save::Group;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr glm::vec3 initial{16.5f,705.875f,23.5f};
static constexpr std::string_view name="Moss";
static std::string read(const std::filesystem::path& p){std::ifstream in(p);ck(bool(in),"saved owner");return {std::istreambuf_iterator<char>(in),{}};}
static unsigned selected=5;
static bool humanoid(unsigned k){return k==5;}
static Record record(Group group,unsigned kind,glm::vec3 p){
    Record r;r.group=group;r.kind=kind;r.tier=2;r.position=p;r.hp=hostile_stats(Hostile_Kind(kind)).max_health;
    r.custom_name=std::string(name);r.yaw=180.f;return r;
}
static bool same_record(const Record& r,unsigned kind){
    return r.group==Group::Hostile&&r.kind==kind&&r.hp==hostile_stats(Hostile_Kind(kind)).max_health&&r.custom_name==name;
}
static std::string passenger(uint64_t id,const Record& r){
    std::ostringstream out;out<<"OC_BOAT_ANIMALS_1\n"<<id<<' ';Wild_Mob_Save::write(out,r,14);ck(bool(out),"write owner");return out.str();
}
static Record read_passenger(const std::string& bytes,uint64_t want){
    std::istringstream in(bytes);std::string header;uint64_t id=0;std::getline(in,header);
    ck(header=="OC_BOAT_ANIMALS_1"&&(in>>id)&&id==want,"exact passenger ID");
    std::string tail;std::getline(in,tail);std::istringstream row(tail);Record r;ck(Wild_Mob_Save::read(row,r,14),"full animal row");
    in>>std::ws;ck(in.eof(),"one row only");return r;
}
static unsigned wild_named(const std::string& bytes){
    Wild_Mob_Save::Store store;std::istringstream in(bytes);store.load(in);unsigned n=0;
    store.each([&](const Record& r){if(r.custom_name==name){ck(same_record(r,selected),"same hostile state");++n;}});
    return n;
}
static void native(){
    Chunk_Manager chunks(1,false);
    Hostile_Mob m(Hostile_Kind::Witch,"witch",{1,706,1},2,false);
    ck(m.load_model()&&m.boat_eligible(),"original model loaded");
    const auto standing=m.beacon_visual().model_asset();glm::vec3 alo,ahi,blo,bhi;
    ck(m.beacon_visual().get_local_bounds(alo,ahi),"standing bounds");
    ck(m.seat_in_boat(9,{1,706,1},0)&&m.beacon_visual().model_asset()!=standing,"seated robe variant");
    ck(m.beacon_visual().get_local_bounds(blo,bhi)&&std::abs(ahi.y-bhi.y-.35f)<.001f&&blo.y>=0.f&&bhi.z>.50f,"folded robe and correct seat height");
    m.take_drowning_damage(8.f);
    const float before=m.get_health();Hostile_Context ctx;ctx.player_position={1.5f,706,1};
    ctx.player_seen=true;ctx.player_targetable=true;
    unsigned started=0,done=0,throws=0;
    for(int t=0;t<33;++t){
        const auto r=m.update(.05f,chunks,ctx);
        started+=r.drink_started==Witch_Potion::Kind::Healing;done+=r.drink_finished==Witch_Potion::Kind::Healing;
        ck(!r.throw_potion&&!r.player_damage&&m.get_position()==glm::vec3(1,706,1),"heal while stationary, no attack during drink");
    }
    ck(started==1&&done==1&&m.get_health()==before+4.f,"one normal heal");
    for(int t=0;t<70;++t){
        const auto r=m.update(.05f,chunks,ctx);throws+=r.throw_potion;
        ck(!r.player_damage&&m.get_position()==glm::vec3(1,706,1),"only normal potion shot and no movement");
    }
    ck(throws>0,"casts while aboard");
    ctx.player_seen=false;
    for(int t=0;t<60;++t){auto r=m.update(.05f,chunks,ctx);ck(!r.throw_potion&&!r.player_damage,"no cast through occlusion");}
    m.leave_boat({2,706,2});ck(m.beacon_visual().model_asset()==standing&&m.body_height()==m.stats().height,"same original standing model restored");
    m.set_marsh_home({0,65,0});ck(!m.boat_eligible(),"structure owner excluded");
    auto base=record(Group::Hostile,5,{16.5f,706,23.92f});
    Mobs_Update mobs;mobs.set_hostiles_enabled(true);std::istringstream in(passenger(42,base));
    ck(mobs.load_boat_animals(&in,[](auto id,auto){return id==42;})&&mobs.boat_animal(42)&&mobs.boat_animal(42)->humanoid,"witch owner");
    ck(mobs.move_boat_animal(42,{16.5f,706,10.f},0),"moves with owner");
    std::ostringstream saved,wild;mobs.save_boat_animals(saved);mobs.save_wild(wild);
    ck(same_record(read_passenger(saved.str(),42),5)&&wild_named(wild.str())==0,"same witch no duplicate");
    Mobs_Update reopened;reopened.set_hostiles_enabled(true);std::istringstream reload(saved.str());
    ck(reopened.load_boat_animals(&reload,[](auto,auto){return true;})&&reopened.boat_animal(42),"reopen");
    ck(reopened.release_boat_animal(42,{17.5f,706,10})&&!reopened.boat_animal(42),"release");
    std::ostringstream detached,ordinary;reopened.save_boat_animals(detached);reopened.save_wild(ordinary);
    ck(detached.str()=="OC_BOAT_ANIMALS_1\n"&&wild_named(ordinary.str())==1,"one standing owner");
    std::cout<<"PASS original and folded robe, exact asset swap, normal healing and casting while aboard, occlusion, exclusive owner and marsh exclusion\n";
}
int main(int argc,char**argv)try{
    ck(argc>=2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string_view mode=argv[1];if(mode=="native"){native();return 0;}
    ck(argc==4,"mode/path/kind");selected=unsigned(std::stoi(argv[3]));const std::filesystem::path root=argv[2];
    if(mode=="verify-ride"||mode=="verify-release"){
        Row_Boats boats;std::ifstream in(root/"row_boats.txt");ck(bool(in)&&boats.read(in),"durable boat");
        const auto owner=read(root/"boat_animals.txt"),wild=read(root/"wild_mobs.txt");
        if(mode=="verify-ride"){
            ck(boats.boats().size()==1&&boats.boats()[0].animal==1&&!boats.boats()[0].resident,"one typed animal owner");
            const auto& b=boats.boats()[0];const auto r=read_passenger(owner,1);
            ck(glm::distance(b.position,initial)>1.5f&&glm::distance(r.position,(humanoid(selected)?Row_Boats::resident_seat(b):Row_Boats::animal_seat(b)))<.02f,"same seat moved");
            ck(same_record(r,selected)&&wild_named(wild)==0,"same named hostile and no wild duplicate");
            std::cout<<"PASS durable same hostile seated and moved\nBOAT "<<b.position.x<<' '<<b.position.y<<' '<<b.position.z<<"\n";return 0;
        }
        ck(boats.boats().empty()&&owner=="OC_BOAT_ANIMALS_1\n"&&wild_named(wild)==1,"one released same hostile, no passenger row");
        Inventory bag;bag.deserialize(read(root/"inventory.txt"));int items=0;
        for(size_t i=0;i<bag.get_panel_slot_count();++i){auto s=bag.get_panel_slot(i);if(s.type==B::Row_Boat)items+=s.count;}
        std::ifstream drops(root/"dropped_items.txt");Dropped_Item_Manager d;if(drops){ck(d.load(drops),"drops");for(const auto& item:d.get_items())if(item.stack.type==B::Row_Boat)items+=item.stack.count;}
        ck(items==1,"one boat returned");
        std::cout<<"PASS same named hostile disembarked and exactly one boat recovered\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Witch boat";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=706.f;s.player_z=26.5f;s.day_time=.99f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z){
            b.set(x,0,z,B::Stone);
            if(cx==0&&cz==0&&x>=12&&x<=20&&z>=6&&z<=25)b.set(x,1,z,B::Water);
            else b.set(x,1,z,B::Stone);
        }
        ck(f.save_chunk(cx,22,cz,key,b),"platform");
    }
    ck(f.flush_chunks(key),"flush");
    std::ofstream w(root/"wild_mobs.txt");w<<Wild_Mob_Save::v14_magic<<'\n';Wild_Mob_Save::write(w,record(Group::Hostile,selected,{16.95f,705.9f,23.65f}),14);ck(bool(w),"one hostile");
    std::ofstream b(root/"row_boats.txt");b<<"OPTICRAFT_ROW_BOATS 1\n1\n16.5 705.875 23.5 0\n";ck(bool(b),"legacy boat");
    std::cout<<"PASS seeded legacy boat and named hostile beside water hull\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
