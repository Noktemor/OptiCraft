#include "mobs/village/Village_Door.h"
#include "mobs/village/Village_System.h"
#include "mobs/navigation/Navigation_System.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Bed_Mechanics.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using P=glm::ivec3;namespace fs=std::filesystem;using namespace std::chrono_literals;
static void ck(bool v,const char*m){if(!v)throw std::runtime_error(m);}
static constexpr B oak=B(299),iron=B(430),gold=B(434),copper=B(438);
static constexpr P wood{4,705,8},metal{18,705,8},up{0,1,0};
static constexpr glm::vec3 player{15.5f,705,15.5f};
static const char* residents="VILLAGE_1 3\nR 1 5.5 705 8.5 0 8 705 6 1 0 0 0 0 600 20 0\nR 2 19.5 705 8.5 0 22 705 6 1 0 0 0 0 600 20 0\n";
static void verify_residents(std::string_view save){
    std::istringstream in{std::string(save)};std::string line;int seen=0;
    while(std::getline(in,line))if(line.starts_with("R ")){
        std::istringstream row(line.substr(2));uint64_t id;float x,y,z;unsigned prof;int hx,hy,hz,home;
        ck(bool(row>>id>>x>>y>>z>>prof>>hx>>hy>>hz>>home),"read resident");
        if(id==1)ck(home==1&&hx==8&&hy==705&&hz==6,"wood home");
        if(id==2)ck(home==0||(hx==8&&hy==705&&hz==7),"iron-only room is not wooden home");
        ++seen;
    }
    ck(seen==2,"two original residents");
}
static void seed_room(Chunk_Block_Grid& b,int left,B door){
    const int right=left+8;
    for(int x=left;x<=right;++x)for(int z=4;z<=12;++z){if(x==left||x==right||z==4||z==12)for(int y=1;y<=2;++y)b.set(x,y,z,B::Stone);b.set(x,3,z,B::Stone);}
    b.set(left,1,8,door);b.set(left,2,8,door);
    b.set_meta(left,1,8,Block_Meta::facing_east);b.set_meta(left,2,8,Block_Meta::facing_east|8u);
    b.set(left+4,1,6,B(420));b.set(left+4,1,7,B(420));
    b.set_meta(left+4,1,6,Block_Meta::facing_south);b.set_meta(left+4,1,7,Block_Meta::facing_south|Bed_Mechanics::kHead);
    b.set(left+3,1,10,B::Torch);
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const auto root=fs::path(argv[2]);const bool verify=mode=="verify";
    for(int id=267;id<=387;id+=8)ck(Village_Door::wooden(B(id)),"wood family");
    ck(!Village_Door::wooden(iron)&&!Village_Door::wooden(gold)&&!Village_Door::wooden(copper)&&!Village_Door::wooden(B::Stone),"metal and other excluded");
    if(!verify)ck(fs::create_directories(root),"fresh");
    World_File file(root/"world.json");World_Settings s;s.name="Village doors";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.difficulty=0;s.day_time=.25f;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Daylight,false);s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
    if(!verify)ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    if(!verify){Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);seed_room(b,4,oak);seed_room(b,18,iron);ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"rooms");}
    if(mode=="seed"){std::ofstream out(root/"villagers.txt");out<<residents;ck(bool(out),"resident seed");return 0;}
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,22,0),"resident section");
    const auto meta=[&](P p){return w.get_block_meta_world(p.x,p.y,p.z);};
    const auto opened=[&](P p){return bool(meta(p)&4u)&&bool(meta(p+up)&4u);};
    if(verify){ck(opened(wood)&&!(meta(metal)&4u)&&!(meta(metal+up)&4u),"saved actual wooden open iron closed");std::ifstream in(root/"villagers.txt");ck(bool(in),"villagers saved");verify_residents(std::string(std::istreambuf_iterator<char>(in),{}));std::cout<<"PASS paired wood open, iron locked, two resident claims persisted\n";return 0;}
    const P probe{29,705,14};
    ck(w.set_block_pair_world(probe,probe+up,oak,1,9),"probe pair");
    ck(Village_Door::set_open(w,probe+up,true)&&meta(probe)==5&&meta(probe+up)==13,"upper click opens both preserving orientation");
    ck(!Village_Door::set_open(w,probe,true),"no repeated commit");
    ck(Village_Door::set_open(w,probe,false)&&meta(probe)==1&&meta(probe+up)==9,"atomic close");
    ck(w.set_block_pair_world(probe,probe+up,oak,21,29),"powered pair");
    ck(!Village_Door::set_open(w,probe,false)&&meta(probe)==21&&meta(probe+up)==29,"power remains");
    for(auto type:{iron,gold,copper}){
        ck(w.set_block_pair_world(probe,probe+up,type,1,9),"metal pair");
        ck(!Village_Door::set_open(w,probe,true)&&meta(probe)==1&&meta(probe+up)==9,"all metal excluded");
    }
    ck(w.set_block_pair_world(probe,probe+up,oak,1,10),"mismatched orientation");
    ck(!Village_Door::set_open(w,probe,true)&&meta(probe)==1&&meta(probe+up)==10,"mismatch refused");
    ck(w.set_block_world(probe.x,probe.y+1,probe.z,B::Air),"remove half");
    ck(!Village_Door::set_open(w,probe,true)&&meta(probe)==1,"missing half refused");
    ck(!Village_Door::set_open(w,{16,3000,16},true),"out of world refused");
    Village_System v;v.deserialize(residents);Mob_Nav::System nav;
    for(int n=0;n<80;++n)v.tick(.05f,player,false,w,nav,{},[](glm::vec3,float,float){return false;});
    ck(opened(wood)&&!(meta(metal)&4u)&&!(meta(metal+up)&4u),"real AI opens only wooden");
    verify_residents(v.serialize());std::cout<<"PASS 16 wood types, three metal, power, mismatched pair, missing and actual AI homes\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
