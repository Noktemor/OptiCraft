#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <iostream>
#include <fstream>
#include <stdexcept>
using B=Block_Types;
static constexpr B ladder=B(411);
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Ladder texture workshop";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=11.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<7;++y)c.set(x,y,z,B::Stone);
    for(int x=6;x<=10;++x)for(int y=7;y<=11;++y)c.set(x,y,7,B::Stone);
    for(int y=7;y<=11;++y){c.set(8,y,8,ladder);c.set(9,y,8,ladder);}
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={ladder,16};
    std::ofstream out(root/"inventory.txt");out<<inv.serialize();out.close();ck(bool(out),"inventory");
    std::cout<<"PASS visual ladder workshop.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
