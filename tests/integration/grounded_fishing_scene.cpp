#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/animals/Passive_Animal.h"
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
        std::ifstream inv(p/"inventory.txt");ck(bool(inv),"inventory");Inventory bag;bag.set_mode(Game_Mode::Survival);
        bag.deserialize(std::string(std::istreambuf_iterator<char>(inv),{}));
        const auto rod=hand=="off"?bag.offhand():bag.get_selected_stack();
        ck(rod.type==B::Fishing_Rod&&rod.damage==2&&rod.count==1,"two durability exactly");
        for(size_t i=0;i<Inventory::k_panel_slot_count;++i){auto* item=bag.get_panel_slot_mutable(i);if(item&&item->type!=B::Air&&item->count)ck(item->type==B::Fishing_Rod&&hand=="main","no loot");}
        ck(bag.total_xp()==0,"no XP");
        std::cout<<"PASS wall reel consumes two durability, no loot, correct "<<hand<<" hand.\n";return 0;
    }
    ck(mode=="seed"&&!std::filesystem::exists(p)&&std::filesystem::create_directories(p),"new fixture");
    s.name="Grounded fishing";s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=705.f;s.player_z=16.5f;s.day_time=.25;
    ck(file.save(s),"settings");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    for(int x=14;x<=18;++x)for(int y=1;y<=4;++y)b.set(x,y,12,B::Stone);
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"platform and wall");
    Inventory bag;bag.set_mode(Game_Mode::Survival);*bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Fishing_Rod,1};if(hand=="off")bag.swap_offhand();
    std::ofstream inv(p/"inventory.txt");inv<<bag.serialize();ck(bool(inv),"rod");
    std::cout<<"PASS seeded wall and fishing rod in "<<hand<<" hand.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
