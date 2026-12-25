#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <iostream>
#include "world/crafting/Mushroom_Blocks.h"
using B=Block_Types;
static void ck(bool v){if(!v)throw std::runtime_error("mushroom scene fixture");}
int main(int argc,char**argv){
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const std::filesystem::path root=argv[1];
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root));
    World_File f(root/"world.json"); World_Settings s;
    s.name="Mushroom garden";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;
    s.player_x=8.5f;s.player_y=7.f;s.player_z=12.5f;
    ck(f.save(s));
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);
    g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();
    Chunk_Block_Grid b;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    b.set(8,7,8,Mushroom_Growth::mycelium);b.set(8,8,8,B::Mushroom);
    ck(f.save_chunk(0,0,0,key,b));ck(f.flush_chunks(key));
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Bone_Meal,2};
    std::ofstream stream(root/"inventory.txt"); stream<<inv.serialize();stream.close();ck(bool(stream));
    std::cout<<"PASS saved mushroom garden and two Bone Meal\n";
}
