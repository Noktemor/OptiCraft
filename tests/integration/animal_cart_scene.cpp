#include "mobs/Mobs_Update.h"
#include "world/transport/Boat_Growth.h"
#include "world/transport/Row_Boats.h"
#include "world/transport/Rail_Carts.h"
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
static constexpr glm::vec3 initial{16.5f,706.08f,23.5f};
static constexpr std::string_view name="Moss";
static std::string read(const std::filesystem::path& p){std::ifstream in(p);ck(bool(in),"saved owner");return {std::istreambuf_iterator<char>(in),{}};}
static unsigned selected=0;
static Record record(Group group,unsigned kind,glm::vec3 p){
    if(kind==100){Record r;r.group=Group::Passive;r.kind=1;r.position=p;r.hp=6.f;r.fleece_color=5;r.custom_name=std::string(name);return r;}
    Record r;r.group=group;r.kind=kind;r.tier=2;r.position=p;r.hp=13.f;r.custom_name=std::string(name);r.yaw=180.f;
    Mob_Equipment gear;auto& chest=gear.slots[3];chest={B::Iron_Chestplate,1};chest.damage=7;chest.custom_name="Rook chest";
    gear.recoverable_armor=2;Wild_Mob_Save::capture_equipment(r,gear);
    if(kind==0)r.reinforcement_chance=6;
    return r;
}
static bool same_record(const Record& r,unsigned kind){
    if(kind==100)return r.group==Group::Passive&&r.kind==1&&r.hp==6.f&&r.fleece_color==5&&r.custom_name==name;
    Mob_Equipment gear;
    return r.group==Group::Hostile&&r.kind==kind&&r.custom_name==name&&r.hp==13.f&&
        r.reinforcement_chance==(kind==0?6:255)&&Wild_Mob_Save::restore_equipment(r,gear)&&
        gear.slots[3].damage==7&&gear.slots[3].custom_name=="Rook chest"&&gear.recoverable_armor==2;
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
    {
        Row_Boats boats;Rail_Carts carts;
        ck(carts.spawn({16,706,23},0),"cart");
        const auto first=boats.allocate_animal_token();ck(first==1&&carts.board_animal(0,first)&&!carts.board_resident(0,3)&&!carts.board(0,{0,0,-1}),"exclusive animal");
        std::stringstream bs,cs;boats.write(bs);carts.write(cs);
        Row_Boats next;Rail_Carts resumed;
        ck(next.read(bs)&&resumed.read(cs)&&next.animal_token_allocated(first)&&resumed.carts()[0].animal==first,"shared token persists");
        ck(next.allocate_animal_token()==2&&resumed.release_animal(0,first)&&resumed.erase(0),"next token never reused");
    }

    Chunk_Manager chunks(1,false);
    for(auto [kind,tier]:std::array<std::pair<unsigned,unsigned>,3>{{{0,2},{0,1},{1,2}}}){
        selected=kind;
        auto base=record(Group::Hostile,kind,{16.5f,706,23.92f});base.tier=tier;
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);std::istringstream in(passenger(42,base));
        ck(mobs.load_boat_animals(&in,[](auto id,auto){return id==42;})&&mobs.boat_animal(42).has_value(),"hostile owner");
        const auto shape=mobs.boat_animal(42);ck(shape->humanoid&&shape->radius>0&&shape->height>0,"humanoid envelope");
        ck(mobs.move_boat_animal(42,{16.5f,706,10.f},0),"move exact owner");
        std::ostringstream saved,wild;mobs.save_boat_animals(saved);mobs.save_wild(wild);
        const auto r=read_passenger(saved.str(),42);
        ck(same_record(r,kind)&&r.tier==tier&&r.position==glm::vec3(16.5f,706,10),"full state including armor and age");
        ck(wild_named(wild.str())==0,"no ordinary duplicate");
        Mobs_Update reopened;reopened.set_hostiles_enabled(true);std::istringstream reload(saved.str());
        ck(reopened.load_boat_animals(&reload,[](auto,auto){return true;})&&reopened.boat_animal(42),"reload");
        ck(reopened.release_boat_animal(42,{17.5f,706,10})&&!reopened.boat_animal(42),"release");
        std::ostringstream detached,ordinary;reopened.save_boat_animals(detached);reopened.save_wild(ordinary);
        ck(detached.str()=="OC_BOAT_ANIMALS_1\n"&&wild_named(ordinary.str())==1,"one owner after release");
        Mobs_Update orphan;orphan.set_hostiles_enabled(true);std::istringstream lost(saved.str());
        ck(orphan.load_boat_animals(&lost,[](auto,auto){return false;})&&!orphan.boat_animal(42),"orphan");
        std::ostringstream wo;orphan.save_wild(wo);ck(wild_named(wo.str())==1,"orphan recovered once");
        Mobs_Update peaceful;std::istringstream no(saved.str());ck(peaceful.load_boat_animals(&no,[](auto,auto){return true;})&&!peaceful.boat_animal(42),"peaceful removes hostile");
        Hostile_Mob m(Hostile_Kind(kind),"test",{0,706,0},tier,false);
        ck(m.load_model()&&m.boat_eligible()&&m.seat_in_boat(7,{1,706,1},0)&&!m.boat_eligible(),"real posed model");
        ck(m.body_height()<m.stats().height&&m.boat_id()==7,"seated height");
        Hostile_Context ctx;ctx.player_position={1.25f,706,1};ctx.player_seen=true;ctx.player_targetable=true;ctx.allow_daylight_burning=false;
        unsigned attacks=0;
        for(int t=0;t<60;++t){
            const auto r=m.update(.05f,chunks,ctx);
            attacks+=r.player_damage>0||r.throw_potion;
            ck(m.get_position()==glm::vec3(1,706,1),"boat owns every combat tick");
        }
        ck(attacks>0,"occupied mob can still attack visible target");
        ctx.player_seen=false;
        for(int t=0;t<40;++t){
            const auto r=m.update(.05f,chunks,ctx);
            ck(!r.player_damage&&!r.throw_potion&&m.get_position()==glm::vec3(1,706,1),"no movement or attack through occlusion");
        }
        m.leave_boat({2,706,2});ck(m.body_height()==m.stats().height&&m.boat_eligible(),"standing restored");
    }
    auto invalid=record(Group::Hostile,1,{16.5f,706,23.92f});invalid.skeleton_rest=1;
    Mobs_Update bad;bad.set_hostiles_enabled(true);std::istringstream row(passenger(8,invalid));
    ck(!bad.load_boat_animals(&row,[](auto,auto){return true;}),"resting skeleton excluded");
    std::cout<<"PASS adult/young zombies and skeletons, original posed models, equipment and identity, peaceful and orphan controls\n";
}
int main(int argc,char**argv)try{
    ck(argc>=2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string_view mode=argv[1];if(mode=="native"){native();return 0;}
    ck(argc==4,"mode/path/kind");selected=unsigned(std::stoi(argv[3]));const std::filesystem::path root=argv[2];
    if(mode=="verify-ride"||mode=="verify-release"){
        Rail_Carts carts;std::ifstream in(root/"rail_carts.txt");ck(bool(in)&&carts.read(in),"durable cart");
        Row_Boats boats;std::ifstream tokens(root/"row_boats.txt");ck(tokens&&boats.read(tokens)&&boats.animal_token_allocated(1)&&boats.boats().empty(),"shared counter saved without a boat");
        const auto owner=read(root/"boat_animals.txt"),wild=read(root/"wild_mobs.txt");
        if(mode=="verify-ride"){
            ck(carts.carts().size()==1&&carts.carts()[0].animal==1&&!carts.carts()[0].resident,"one typed animal owner");
            const auto& b=carts.carts()[0];const auto r=read_passenger(owner,1);
            ck(glm::distance(b.position(),initial)>1.5f&&glm::distance(r.position,selected==100?Rail_Carts::animal_seat(b):Rail_Carts::resident_seat(b))<.02f,"same seat moved");
            ck(same_record(r,selected)&&wild_named(wild)==0,"same named mob and no wild duplicate");
            const auto pos=b.position();const auto bearing=b.t<.5f?b.a:b.b;
            std::cout<<"PASS durable same animal seated and moved\nCART "<<pos.x<<' '<<pos.y<<' '<<pos.z<<"\nBEARING "<<bearing.x<<' '<<bearing.y<<' '<<bearing.z<<"\n";return 0;
        }
        ck(carts.carts().empty()&&owner=="OC_BOAT_ANIMALS_1\n"&&wild_named(wild)==1,"one released same mob, no passenger row");
        Inventory bag;bag.deserialize(read(root/"inventory.txt"));int items=0;
        for(size_t i=0;i<bag.get_panel_slot_count();++i){auto s=bag.get_panel_slot(i);if(s.type==B::Rail_Cart)items+=s.count;}
        std::ifstream drops(root/"dropped_items.txt");Dropped_Item_Manager d;if(drops){ck(d.load(drops),"drops");for(const auto& item:d.get_items())if(item.stack.type==B::Rail_Cart)items+=item.stack.count;}
        ck(items==1,"one cart returned");
        std::cout<<"PASS same named mob disembarked and exactly one cart recovered\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Animal cart";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode=selected==100?"survival":"creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=706.f;s.player_z=26.5f;s.day_time=.99f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z){
            b.set(x,0,z,B::Stone);
            if(cx==0&&cz==0&&x==16&&z>=6&&z<=23){
                b.set(x,1,z,B::Copper_Cell);b.set(x,2,z,B::Powered_Rail_On);b.set_meta(x,2,z,0);
            }else b.set(x,1,z,B::Stone);
        }
        ck(f.save_chunk(cx,22,cz,key,b),"platform");
    }
    ck(f.flush_chunks(key),"flush");
    std::ofstream w(root/"wild_mobs.txt");w<<Wild_Mob_Save::v14_magic<<'\n';Wild_Mob_Save::write(w,record(Group::Hostile,selected,{16.95f,706.f,23.65f}),14);ck(bool(w),"one hostile");
    std::ofstream b(root/"rail_carts.txt");b<<"OPTICRAFT_RAIL_CARTS 1\n1\n16 706 23 16 706 23 0 0\n";ck(bool(b),"legacy cart");
    std::cout<<"PASS seeded ordinary rail cart and named mob beside powered rails\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
