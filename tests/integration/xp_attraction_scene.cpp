#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include "entities/items/Experience_Attraction.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <chrono>
#include <stdexcept>
#include <cmath>
using B=Block_Types;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Dropped_Item orb(int xp,V p,const char* name){
    Dropped_Item i;i.stack={B::Experience_Orb,1};i.stack.custom_name=name;i.experience=xp;i.position=p;return i;
}
static const Dropped_Item* find(const Dropped_Item_Manager& d,const char* name){
    for(const auto&i:d.get_items())if(i.stack.custom_name==name&&!i.collecting)return &i;return nullptr;
}
static void verify(const Dropped_Item_Manager& d,const Inventory& bag){
    std::cout<<"Player XP "<<bag.total_xp()<<'\n';ck(bag.total_xp()==5,"only two nearby XP orbs");
    ck(!find(d,"Near west")&&!find(d,"Near north"),"collected once");
    const auto* wall=find(d,"Behind wall");const auto* far=find(d,"Far");const auto* ordinary=find(d,"Ordinary");
    ck(wall&&wall->experience==6&&wall->position.x>=19.f&&wall->position.x<20.5f,"wall prevents collection");
    ck(far&&far->experience==4&&std::abs(far->position.x-26.5f)<.05f,"outside radius stays");
    ck(ordinary&&ordinary->stack.count==7&&std::abs(ordinary->position.x-10.5f)<.05f,"ordinary drop not magnetized");
    std::cout<<"Wall orb x="<<wall->position.x<<", far x="<<far->position.x<<", ordinary x="<<ordinary->position.x<<'\n';
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];World_File file(root/"world.json");
    Inventory bag;bag.set_mode(Game_Mode::Survival);
    if(mode=="verify"){
        std::ifstream in(root/"inventory.txt");ck(bool(in),"saved inventory");std::string data{std::istreambuf_iterator<char>(in),{}};bag.deserialize(data);
        std::ifstream saved(root/"dropped_items_superflat.txt");Dropped_Item_Manager d;ck(saved&&d.load(saved),"saved drops");verify(d,bag);
        std::cout<<"PASS actual XP pickup and non-targeted controls persisted.\n";return 0;
    }
    ck(std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Experience attraction";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=16.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    for(int y=7;y<=10;++y)for(int z=13;z<=19;++z)grid.set(18,y,z,B::Stone);
    ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key),"floor and wall");
    std::stringstream seed;seed<<"OC_DROPS 1 5\n";
    for(const auto&i:{orb(2,{10.5f,7,16.5f},"Near west"),orb(3,{16.5f,7,10.5f},"Near north"),orb(6,{20.5f,7,16.5f},"Behind wall"),orb(4,{26.5f,7,16.5f},"Far")})ck(Dropped_Item_Codec::write(seed,i),"seed orb");
    Dropped_Item normal;normal.stack={B::Stone,7};normal.stack.custom_name="Ordinary";normal.position={10.5f,7,18.5f};ck(Dropped_Item_Codec::write(seed,normal),"ordinary");
    if(mode=="seed"){
        std::ofstream out(root/"dropped_items_superflat.txt");out<<seed.str();ck(bool(out),"drop owners");
        std::ofstream inventory(root/"inventory.txt");inventory<<bag.serialize();ck(bool(inventory),"inventory");return 0;
    }
    V v{};ck(!Experience_Attraction::pull({0,0,0},{8,0,0},.05f,v)&&v==V(0),"outside radius");
    ck(Experience_Attraction::pull({0,0,0},{6,0,0},.05f,v)&&v.x>0&&v.y==0,"bounded pull");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(file,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    const V player{16.5f,7,16.5f};
    for(int control:{0,1}){
        std::istringstream input(seed.str());Dropped_Item_Manager d;ck(d.load(input),"load control");
        Inventory creative;creative.set_mode(Game_Mode::Creative);
        for(int i=0;i<80;++i)d.update(.05f,w,player,1.8f,control?&creative:nullptr);
        ck(creative.total_xp()==0&&find(d,"Near west")&&std::abs(find(d,"Near west")->position.x-10.5f)<.05f,"creative or absent player no attraction");
    }
    std::istringstream input(seed.str());Dropped_Item_Manager d;ck(d.load(input),"load real owner");
    for(int i=0;i<180;++i)d.update(.05f,w,player,1.8f,&bag);
    verify(d,bag);
    std::stringstream saved;d.save(saved);Dropped_Item_Manager reopen;ck(reopen.load(saved),"reopened drops");Inventory restored;restored.deserialize(bag.serialize());verify(reopen,restored);
    std::cout<<"PASS native radius, physical collision, creative/null controls, exact XP and saved owners.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
