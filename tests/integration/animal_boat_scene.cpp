#include "mobs/Mobs_Update.h"
#include "world/transport/Boat_Growth.h"
#include "world/transport/Row_Boats.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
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
static Record record(Group group,unsigned kind,glm::vec3 p){
    Record r;r.group=group;r.kind=kind;r.position=p;r.hp=group==Group::Pig?7.f:kind==1?6.f:kind==2?3.f:8.f;
    r.custom_name=std::string(name);r.yaw=180.f;if(group==Group::Passive&&kind==1)r.fleece_color=5;
    return r;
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
    store.each([&](const Record& r){if(r.custom_name==name){ck(r.group==Group::Passive&&r.kind==1&&r.fleece_color==5&&r.hp==6,"same named colored sheep");++n;}});
    return n;
}
static void native(){
    for(auto [group,k]:std::array<std::pair<Group,unsigned>,4>{{{Group::Pig,0},{Group::Passive,0},{Group::Passive,1},{Group::Passive,2}}}){
        const auto base=record(group,k,{16.5f,706,23.92f});
        Mobs_Update mobs;std::istringstream in(passenger(42,base));
        ck(mobs.load_boat_animals(&in,[](auto id,auto){return id==42;})&&mobs.boat_animal(42).has_value(),"four real passive owners");
        ck(mobs.move_boat_animal(42,{16.5f,706,10.f},0),"same owner moved");
        std::ostringstream saved,wild;mobs.save_boat_animals(saved);mobs.save_wild(wild);
        const auto r=read_passenger(saved.str(),42);
        ck(r.group==base.group&&r.kind==base.kind&&r.hp==base.hp&&r.custom_name==base.custom_name&&r.fleece_color==base.fleece_color&&r.position==glm::vec3(16.5f,706,10),"full original state");
        std::istringstream wild_rows(wild.str());Wild_Mob_Save::Store no_dup;no_dup.load(wild_rows);ck(no_dup.count()==0,"ordinary snapshot excludes passenger");
        Mobs_Update reopened;std::istringstream reload(saved.str());ck(reopened.load_boat_animals(&reload,[](auto,auto){return true;})&&reopened.boat_animal(42),"reload same token");
        ck(reopened.release_boat_animal(42,{17.5f,706,10})&&!reopened.release_boat_animal(42,{0,0,0})&&!reopened.boat_animal(42),"one release");
        std::ostringstream detached,ordinary;reopened.save_boat_animals(detached);reopened.save_wild(ordinary);ck(detached.str()=="OC_BOAT_ANIMALS_1\n","empty separate snapshot");
        std::istringstream normal(ordinary.str());Wild_Mob_Save::Store released;released.load(normal);ck(released.count()==1,"exactly one ordinary owner");
    }
    auto r=record(Group::Passive,1,{16.5f,706,23.92f});const auto bytes=passenger(1,r);
    auto baby=r;baby.breeding.grow_left=600;
    Mobs_Update young;std::istringstream young_in(passenger(2,baby));
    ck(young.load_boat_animals(&young_in,[](auto,auto){return true;})&&young.boat_animal(2),"young animal accepted");
    std::ostringstream young_out;young.save_boat_animals(young_out);ck(read_passenger(young_out.str(),2).breeding.grow_left==600,"baby timer preserved");
    unsigned calls=0;auto free=[&](glm::ivec3){++calls;return true;};
    ck(Boat_Growth::expand({0.5f,10.1f,0.5f},.3f,1.2f,.5f,.51f,free)&&calls==0,"same volume no extra probes");
    auto roof=[](glm::ivec3 p){return p.y!=11;};
    ck(!Boat_Growth::expand({.5f,10.1f,.5f},.3f,1.2f,.5f,1.f,roof),"new roof cell blocks growth");
    ck(Boat_Growth::expand({.5f,10.1f,.5f},.3f,1.2f,.5f,1.f,free),"growth resumes with clear space");

    Mobs_Update orphan;std::istringstream lost(bytes);ck(orphan.load_boat_animals(&lost,[](auto,auto){return false;})&&!orphan.boat_animal(1),"orphan recovered ordinary");
    std::ostringstream wo;orphan.save_wild(wo);ck(wild_named(wo.str())==1,"orphan not erased");
    Mobs_Update invalid;std::istringstream dup(bytes+bytes.substr(bytes.find('\n')+1));
    ck(!invalid.load_boat_animals(&dup,[](auto,auto){return true;})&&!invalid.boat_animals_ready(),"duplicate rejected before publication");
    std::ostringstream empty;invalid.save_wild(empty);ck(wild_named(empty.str())==0,"no partial duplicate");
    std::cout<<"PASS four real animal kinds, exact named/fleece/HP codec, disjoint ordinary save, duplicate and orphan controls\n";
}
int main(int argc,char**argv)try{
    ck(argc>=2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string_view mode=argv[1];if(mode=="native"){native();return 0;}
    ck(argc==3,"mode/path");const std::filesystem::path root=argv[2];
    if(mode=="verify-ride"||mode=="verify-release"){
        Row_Boats boats;std::ifstream in(root/"row_boats.txt");ck(bool(in)&&boats.read(in),"durable boat");
        const auto owner=read(root/"boat_animals.txt"),wild=read(root/"wild_mobs.txt");
        if(mode=="verify-ride"){
            ck(boats.boats().size()==1&&boats.boats()[0].animal==1&&!boats.boats()[0].resident,"one typed animal owner");
            const auto& b=boats.boats()[0];const auto r=read_passenger(owner,1);
            ck(glm::distance(b.position,initial)>1.5f&&glm::distance(r.position,Row_Boats::animal_seat(b))<.02f,"same seat moved");
            ck(r.group==Group::Passive&&r.kind==1&&r.hp==6&&r.fleece_color==5&&r.custom_name==name&&wild_named(wild)==0,"same named sheep and no wild duplicate");
            std::cout<<"PASS durable same sheep seated and moved\nBOAT "<<b.position.x<<' '<<b.position.y<<' '<<b.position.z<<"\n";return 0;
        }
        ck(boats.boats().empty()&&owner=="OC_BOAT_ANIMALS_1\n"&&wild_named(wild)==1,"one released same sheep, no passenger row");
        Inventory bag;bag.deserialize(read(root/"inventory.txt"));int items=0;
        for(size_t i=0;i<bag.get_panel_slot_count();++i){auto s=bag.get_panel_slot(i);if(s.type==B::Row_Boat)items+=s.count;}
        std::ifstream drops(root/"dropped_items.txt");Dropped_Item_Manager d;if(drops){ck(d.load(drops),"drops");for(const auto& item:d.get_items())if(item.stack.type==B::Row_Boat)items+=item.stack.count;}
        ck(items==1,"one boat returned");
        std::cout<<"PASS same named colored sheep disembarked and exactly one boat recovered\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Animal boat";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=706.f;s.player_z=26.5f;s.day_time=.5f;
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
    std::ofstream w(root/"wild_mobs.txt");w<<Wild_Mob_Save::v14_magic<<'\n';Wild_Mob_Save::write(w,record(Group::Passive,1,{16.95f,705.9f,23.65f}),14);ck(bool(w),"one sheep");
    std::ofstream b(root/"row_boats.txt");b<<"OPTICRAFT_ROW_BOATS 1\n1\n16.5 705.875 23.5 0\n";ck(bool(b),"legacy boat");
    std::cout<<"PASS seeded legacy boat and named colored sheep beside water hull\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
