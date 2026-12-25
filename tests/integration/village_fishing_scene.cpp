#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "mobs/village/Village_System.h"
#include "entities/animals/Passive_Animal.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <sstream>
using B=Block_Types;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==4||argc==5)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1],hand=argv[2];const std::filesystem::path p(argv[3]);ck(hand=="main"||hand=="off","hand");
    World_Generator g("Classic",31337,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();World_File file(p/"world.json");World_Settings s;
    if(mode=="verify"){
        ck(argc==5,"pull origin supplied");const float reel_z=std::stof(argv[4]);
        std::ifstream in(p/"villagers.txt");ck(bool(in),"village save");std::string line;bool found=false;
        while(std::getline(in,line))if(line.starts_with(hand=="main"?"R ":"G ")){
            std::istringstream row(line);std::string type;uint64_t id;glm::vec3 pos;float hp=0;row>>type>>id>>pos.x>>pos.y>>pos.z;
            if(id!=1)continue;
            if(type=="R"){float temp;for(int i=0;i<10;++i)row>>temp;row>>hp;}
            else{glm::vec3 home;row>>home.x>>home.y>>home.z>>hp;}
            ck(bool(row)&&hp==(hand=="main"?20.f:100.f),"unharmed resident");
            const float player_z=hand=="main"?18.5f:16.5f;
            ck(std::abs(pos.z-player_z)+.15f<std::abs(reel_z-player_z),"distance to player reduced after reel");found=true;std::cout<<type<<" z "<<reel_z<<" -> "<<pos.z<<"\n";
        }
        ck(found,"named actor retained");std::ifstream inv(p/"inventory.txt");ck(bool(inv),"inventory");Inventory bag;bag.set_mode(Game_Mode::Survival);
        bag.deserialize(std::string(std::istreambuf_iterator<char>(inv),{}));
        const auto rod=hand=="off"?bag.offhand():bag.get_selected_stack();
        ck(rod.type==B::Fishing_Rod&&rod.damage==5&&rod.count==1,"five durability exactly");
        std::cout<<"PASS actual living reel, saved approach, unchanged HP, five durability in "<<hand<<" hand.\n";return 0;
    }
    ck(mode=="seed"&&!std::filesystem::exists(p)&&std::filesystem::create_directories(p),"new fixture");
    s.name="Living fishing";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=hand=="main"?16.5f:16.f;s.player_y=705.f;s.player_z=hand=="main"?18.5f:16.5f;s.day_time=.25;
    ck(file.save(s),"settings");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    const int left=hand=="main"?15:14;
    for(int z=12;z<=22;++z)for(int y=1;y<=3;++y){b.set(left,y,z,B::Stone);b.set(17,y,z,B::Stone);}
    for(int x=left+1;x<17;++x)for(int y=1;y<=3;++y)b.set(x,y,12,B::Stone);
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"platform");
    std::ofstream mobs(p/"villagers.txt");
    if(hand=="main")mobs<<"VILLAGE_1 2\nR 1 16.5 705 13.9 1 0 0 0 0 0 0 0 0 600 20 0\n";
    else mobs<<"VILLAGE_1 2\nG 1 16 705 13.9 16 705 13.9 100 \"\" 1\n";
    ck(bool(mobs),"seed village resident");
    Inventory bag;bag.set_mode(Game_Mode::Survival);*bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Fishing_Rod,1};if(hand=="off")bag.swap_offhand();
    std::ofstream inv(p/"inventory.txt");inv<<bag.serialize();ck(bool(inv),"rod");
    std::cout<<"PASS seeded real villager/golem and fishing rod in "<<hand<<" hand.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
