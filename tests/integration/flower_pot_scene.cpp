#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Flower_Pot.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <iostream>
using B=Block_Types;
static void ck(bool v){if(!v)throw std::runtime_error("flower pot scene fixture");}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto root=std::filesystem::path(argv[1]);
    World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();
    if(argc==3){
        ck(std::string(argv[2])=="--verify");World_File f(root/"world.json");Chunk_Block_Grid b;
        ck(f.load_chunk(0,0,0,key,b));ck(b.get(8,7,8)==Flower_Pot::block);
        const auto m=b.get_meta(8,7,8);ck(Flower_Pot::decode(m)==B::Cactus);
        std::cout<<"PASS saved exact cactus pot metadata "<<unsigned(m)<<'\n';return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root));
    World_File f(root/"world.json");World_Settings s;s.name="Pot workshop";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=8.f;s.player_z=11.5f;
    ck(f.save(s));Chunk_Block_Grid b;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    for(int x=7;x<=9;++x)for(int z=10;z<=13;++z)b.set(x,7,z,B::Stone);
    for(int x=5;x<=11;++x){b.set(x,7,8,Flower_Pot::block);if(x!=8){
        const std::array types{B::Dandelion,B::Brown_Mushroom,B::Blue_Orchid,B::Dead_Bush,B::Fern,B::Cherry_Sapling};
        auto k=x<8?x-5:x-6;b.set_meta(x,7,8,Flower_Pot::encode(types[k]));}}
    ck(f.save_chunk(0,0,0,key,b));ck(f.flush_chunks(key));
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Cactus,1};
    std::ofstream stream(root/"inventory.txt");stream<<inv.serialize();stream.close();ck(bool(stream));
    std::cout<<"PASS disposable pot workshop with held cactus.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
