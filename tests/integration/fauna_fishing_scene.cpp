#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Aquatic_Mob.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==4||argc==5)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1],hand=argv[2];const std::filesystem::path p(argv[3]);ck(hand=="main"||hand=="off","hand");
    World_Generator g("Classic",31337,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();World_File file(p/"world.json");World_Settings s;
    if(mode=="verify"){
        ck(argc==5,"pull origin supplied");const float reel_z=std::stof(argv[4]);
        std::ifstream in(p/"wild_mobs.txt");ck(bool(in),"wild mob save");W::Store store;store.load(in);bool found=false;
        store.each([&](const auto& r){if(r.custom_name=="Fishing rabbit"){
            ck(r.hp==Aquatic::get(Aquatic::Kind::Rabbit).hp,"unharmed rabbit");
            ck(r.position.z>reel_z+.2f,"rabbit approached player after reeling");found=true;
            std::cout<<"Rabbit z "<<reel_z<<" -> "<<r.position.z<<"\n";
        }});
        ck(found,"named actor retained");std::ifstream inv(p/"inventory.txt");ck(bool(inv),"inventory");Inventory bag;bag.set_mode(Game_Mode::Survival);
        bag.deserialize(std::string(std::istreambuf_iterator<char>(inv),{}));
        const auto rod=hand=="off"?bag.offhand():bag.get_selected_stack();
        ck(rod.type==B::Fishing_Rod&&rod.damage==5&&rod.count==1,"five durability exactly");
        std::cout<<"PASS actual living reel, saved approach, unchanged HP, five durability in "<<hand<<" hand.\n";return 0;
    }
    ck(mode=="seed"&&!std::filesystem::exists(p)&&std::filesystem::create_directories(p),"new fixture");
    s.name="Living fishing";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=705.f;s.player_z=16.5f;s.day_time=.25;
    ck(file.save(s),"settings");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    // One-cell-wide aisle keeps the rabbit in the cast path without preventing a longitudinal pull.
    for(int z=12;z<=19;++z)for(int y=1;y<=2;++y){b.set(15,y,z,B::Stone);b.set(17,y,z,B::Stone);}
    b.set(16,1,12,B::Stone);b.set(16,2,12,B::Stone);ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"platform");
    W::Record rabbit;rabbit.group=W::Group::Fauna;rabbit.kind=unsigned(Aquatic::Kind::Rabbit);rabbit.hp=Aquatic::get(Aquatic::Kind::Rabbit).hp;rabbit.position={16.5f,705,13.9f};rabbit.custom_name="Fishing rabbit";
    std::ofstream mobs(p/"wild_mobs.txt");mobs<<W::magic<<'\n';W::write(mobs,rabbit);ck(bool(mobs),"seed rabbit");
    Inventory bag;bag.set_mode(Game_Mode::Survival);*bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Fishing_Rod,1};if(hand=="off")bag.swap_offhand();
    std::ofstream inv(p/"inventory.txt");inv<<bag.serialize();ck(bool(inv),"rod");
    std::cout<<"PASS seeded real rabbit and fishing rod in "<<hand<<" hand.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
