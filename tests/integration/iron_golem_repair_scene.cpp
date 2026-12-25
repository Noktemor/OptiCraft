#include "mobs/village/Village_System.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <map>
#include <stdexcept>
using B=Block_Types;using R=Village_System::Iron_Repair_Result;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
struct Saved {float hp;unsigned code;std::string effects;};
static std::map<unsigned,Saved> read(std::istream& in){
    std::map<unsigned,Saved> out;std::string line;std::getline(in,line);ck(line.starts_with("VILLAGE_1 "),"village format");
    while(std::getline(in,line)){
        std::istringstream r(line);std::string tag;unsigned id;float v;Saved s{};
        if(!(r>>tag>>id)||tag!="G")continue;
        for(int i=0;i<6;++i)ck(bool(r>>v),"position/home tuple");
        ck(bool(r>>s.hp>>std::quoted(s.effects)),"health/effects");
        r>>std::ws;if(!r.eof())ck(bool(r>>s.code),"construction suffix");out.emplace(id,s);
    }
    return out;
}
static std::map<unsigned,Saved> snapshot(const Village_System& v){std::istringstream in(v.serialize());return read(in);}
static void aim(Village_System& v,float x){
    for(float h:{1.4f,1.1f,.7f})if(v.aim({x,8+h,10.75f},{0,0,-1},4)>=0)return;
    throw std::runtime_error("actual guardian ray");
}
static void native(){
    const std::string record="VILLAGE_1 100\nG 41 8.5 8 8.5 8.5 8 8.5 40 \"\" 1\nG 42 14.5 8 8.5 14.5 8 8.5 95 \"\"\nG 43 20.5 8 8.5 20.5 8 8.5 100 \"\" 1\nG 44 26.5 8 8.5 26.5 8 8.5 2 \"\" 2\n";
    Village_System v;v.deserialize(record);const auto before=snapshot(v);ck(before.size()==4,"four actors");
    Inventory bag;bag.set_mode(Game_Mode::Survival);auto* hand=bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    *hand={B::Iron_Ingot,3};ck(v.repair_iron_golem(bag)==R::No_Target&&hand->count==3,"no aim");
    aim(v,8.5);*hand={B::Gold_Ingot,3};ck(v.repair_iron_golem(bag)==R::No_Target&&hand->count==3,"wrong item");
    *hand={B::Iron_Ingot,3};ck(v.repair_iron_golem(bag)==R::Repaired&&hand->count==2&&snapshot(v).at(41).hp==65,"25-point repair");
    aim(v,14.5);ck(v.repair_iron_golem(bag)==R::Repaired&&hand->count==1&&snapshot(v).at(42).hp==100,"clamp and one ingot");
    aim(v,20.5);ck(v.repair_iron_golem(bag)==R::Handled&&hand->count==1,"full no debit");
    aim(v,26.5);ck(v.repair_iron_golem(bag)==R::No_Target&&hand->count==1&&snapshot(v).at(44).hp==2,"snow not iron");
    bag.set_mode(Game_Mode::Creative);*hand={B::Iron_Ingot,1};aim(v,8.5);
    ck(v.repair_iron_golem(bag)==R::Repaired&&hand->count==1&&snapshot(v).at(41).hp==90,"creative no debit");
    const auto after=snapshot(v);
    for(auto [id,r]:before)ck(after.at(id).code==r.code&&after.at(id).effects==r.effects,"identity/effects preserved");
    Village_System resumed;resumed.deserialize(v.serialize());ck(snapshot(resumed).at(41).hp==90&&snapshot(resumed).at(42).hp==100,"reload health");
    std::cout<<"PASS iron player-built/natural, full, snow, no aim, wrong item, Creative and exact reload.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    if(mode=="seed"){
        native();ck(std::filesystem::create_directories(root),"fresh world");
        World_Settings s;s.name="Iron guardian repair";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=10.5f;s.player_y=705;s.player_z=14.f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
        World_File f(root/"world.json");ck(f.save(s),"world");World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
        Chunk_Block_Grid floor;for(int x=0;x<32;++x)for(int z=0;z<32;++z)floor.set(x,0,z,B::Stone);
        for(int cx:{10,17,24}){
            for(int x=cx-2;x<=cx+2;++x)for(int h=1;h<=3;++h)floor.set(x,h,8,B::Stone);
            for(int z=9;z<=12;++z)for(int h=1;h<=3;++h){floor.set(cx-2,h,z,B::Stone);floor.set(cx+2,h,z,B::Stone);}
            for(int x=cx-1;x<=cx+1;++x)floor.set(x,1,12,B::Stone);
        }
        ck(f.save_chunk(0,22,0,key,floor)&&f.flush_chunks(key),"floor");
        std::ofstream owners(root/"villagers.txt");owners<<"VILLAGE_1 100\n";
        for(auto v:{std::array<int,3>{41,10,40},{42,17,95},{43,24,100}})
            owners<<"G "<<v[0]<<" "<<v[1]+.5f<<" 705 10.5 "<<v[1]+.5f<<" 705 10.5 "<<v[2]<<" \"\" 1\n";
        ck(bool(owners),"iron actors");
        Inventory bag;bag.set_mode(Game_Mode::Survival);*bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Iron_Ingot,3};
        std::ofstream inv(root/"inventory.txt");inv<<bag.serialize();ck(bool(inv),"inventory");
    }else{
        std::ifstream owners(root/"villagers.txt");const auto r=read(owners);
        ck(r.size()==3&&r.at(41).hp==65&&r.at(42).hp==95&&r.at(43).hp==100,"three actual saved HP");
        std::ifstream inv(root/"inventory.txt");Inventory bag;bag.set_mode(Game_Mode::Survival);bag.deserialize(std::string((std::istreambuf_iterator<char>(inv)),{}));
        ck(bag.get_selected_stack().type==B::Iron_Ingot&&bag.get_selected_stack().count==2,"one ingot exactly");
        std::cout<<"PASS actual guardian HP and exact debit persisted.\n";
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
