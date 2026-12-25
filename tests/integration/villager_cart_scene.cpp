#include "mobs/village/Village_System.h"
#include "world/transport/Row_Boats.h"
#include "world/transport/Rail_Carts.h"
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
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr glm::vec3 initial{16.5f,706.08f,23.5f};
static constexpr const char* residents="VILLAGE_1 3\nR 1 16.95 706 23.65 3 0 0 0 0 0 0 0 0 600 17 0\nT 1 0 0 0 0 0 0 0 4\nF 1 7\nR 2 26.5 706 26.5 0 0 0 0 0 0 0 0 0 0 20 0\n";
static std::string read(const std::filesystem::path& p){std::ifstream in(p);ck(bool(in),"saved owner");return {std::istreambuf_iterator<char>(in),{}};}
static void native(){
    for(const auto* name:{"archer","cleric","cook","duskbound","farmer","hunter","librarian","smith","surveyor","unemployed"}){
        Mob foot,seat;const std::string path="assets/mobs/villager_"+std::string(name);
        ck(foot.load(path+".glb")&&seat.load(path+"_seated.glb"),"both real assets");
        glm::vec3 lo,hi,a,b;ck(foot.get_local_bounds(lo,hi)&&seat.get_local_bounds(a,b),"real geometry bounds");
        ck(b.y<hi.y-.4f&&b.y<=1.65f&&b.z-a.z>.62f,"seated geometry lowered legs extend");
    }
    Village_System v;v.deserialize(residents);
    auto* r=v.boat_resident(1);ck(r&&v.resident_count()==2&&r->health==17&&!r->aboard(),"real resident record");
    const auto foot=r->mob.model_asset();const auto visual=r->mob.interaction_id();
    ck(v.seat_resident(2,{26.5f,706,26.5f},0)&&v.boat_resident(2)->mob.get_scale()<.6f&&v.release_boat_resident(2,{26.5f,706,26.5f}),"young resident same scaled seat and release");
    ck(!v.seat_resident(1,{100,705,100},0),"stale ID not teleported");
    ck(v.seat_resident(1,{16.5f,706,23.92f},0),"seat same resident");
    r=v.boat_resident(1);ck(r->aboard()&&r->mob.interaction_id()==visual&&r->mob.model_asset()!=foot&&r->health==17&&r->stock.trades==4&&r->food_points==7,"identity, state and model");
    ck(v.seat_resident(1,{16.5f,706,10.5f},0),"move seated same entity");
    const auto after=v.serialize();Village_System reopened;reopened.deserialize(after);
    ck(reopened.seat_resident(1,{16.5f,706,10.5f},0)&&reopened.resident_count()==2,"reload does not duplicate");
    ck(reopened.release_boat_resident(1,{17.5f,706,10.5f}),"release same owner");
    r=reopened.boat_resident(1);ck(!r->aboard()&&r->mob.get_position()==glm::vec3(17.5f,706,10.5f)&&r->health==17&&r->food_points==7,"saved state restored");
    ck(!reopened.release_boat_resident(1,{17.5f,706,11.5f}),"no double release");
    auto free=[](glm::ivec3){return std::optional<Row_Boats::Cell>{Row_Boats::Cell{B::Air}};};
    auto roof=[](glm::ivec3 q){return std::optional<Row_Boats::Cell>{Row_Boats::Cell{q.y==707?B::Stone:B::Air,0,q.y==707}};};
    auto unknown=[](glm::ivec3 q)->std::optional<Row_Boats::Cell>{if(q.z==11)return {};return Row_Boats::Cell{B::Air};};
    ck(Row_Boats::resident_clear({16.5f,706,10.5f},0,1,free)&&!Row_Boats::resident_clear({16.5f,706,10.5f},0,1,roof)&&
       !Row_Boats::resident_clear({16.5f,706,10.5f},3.14159f,1,unknown),"occupied and missing volume rejected");
    std::cout<<"PASS ten seated original meshes, same stable owner and visual ID, durable state, stale/young scaled/blocked/unknown and release\n";
}
int main(int argc,char**argv)try{
    ck(argc>=2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string_view mode=argv[1];if(mode=="native"){native();return 0;}
    ck(argc==3,"mode/path");const std::filesystem::path root=argv[2];
    if(mode=="verify-ride"||mode=="verify-release"){
        Rail_Carts carts;std::ifstream in(root/"rail_carts.txt");ck(bool(in)&&carts.read(in),"durable cart");
        Village_System v;v.deserialize(read(root/"villagers.txt"));auto* r=v.boat_resident(1);
        ck(r&&v.resident_count()>=2&&r->health==17&&r->stock.trades==4&&r->food_points==7,"same resident state");
        if(mode=="verify-ride"){
            ck(carts.carts().size()==1&&carts.carts()[0].resident==1,"one cart owns same resident");
            const auto& cart=carts.carts()[0];ck(glm::distance(cart.position(),initial)>1.5f,"cart moved resident");
            ck(glm::distance(Rail_Carts::resident_seat(cart),r->mob.get_position())<.02f,"durable exact cart seat");
            ck(v.seat_resident(1,Rail_Carts::resident_seat(cart),Rail_Carts::resident_heading(cart.heading))&&v.boat_resident(1)->aboard(),"restorable owner");
            const auto bearing=cart.t<.5f?cart.a:cart.b;
            std::cout<<"PASS durable same resident seated and moved\nCART "<<cart.position().x<<' '<<cart.position().y<<' '<<cart.position().z<<"\nBEARING "<<bearing.x<<' '<<bearing.y<<' '<<bearing.z<<"\n";return 0;
        }
        ck(carts.carts().empty(),"cart recovered");
        Inventory bag;bag.deserialize(read(root/"inventory.txt"));int items=0;
        for(size_t i=0;i<bag.get_panel_slot_count();++i){auto stack=bag.get_panel_slot(i);if(stack.type==B::Rail_Cart)items+=stack.count;}
        std::ifstream drops(root/"dropped_items.txt");Dropped_Item_Manager d;if(drops){ck(d.load(drops),"drops");for(const auto& item:d.get_items())if(item.stack.type==B::Rail_Cart)items+=item.stack.count;}
        ck(items==1&&r->alive()&&!r->aboard(),"one cart and original resident survives");
        std::cout<<"PASS same resident ejected and exactly one cart recovered\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Resident rail cart";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=706.f;s.player_z=26.5f;s.day_time=.5f;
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
    std::ofstream v(root/"villagers.txt");v<<residents;ck(bool(v),"residents");
    std::ofstream b(root/"rail_carts.txt");b<<"OPTICRAFT_RAIL_CARTS 1\n1\n16 706 23 16 706 23 0 0\n";ck(bool(b),"legacy empty rail cart");
    std::cout<<"PASS seeded legacy ordinary cart, powered rail cells and resident\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
