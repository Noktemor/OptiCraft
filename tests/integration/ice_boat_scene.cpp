#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Packed_Ice.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <iostream>
using B=Block_Types;
static void ck(bool v){if(!v)throw std::runtime_error("ice road fixture");}
int main(int argc,char**argv){
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const std::filesystem::path root=argv[1];ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root));
    World_File f(root/"world.json");World_Settings s;s.name="Ice road";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=11.5f;ck(f.save(s));
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();
    for(int cz=-8;cz<=0;++cz){
        Chunk_Block_Grid b;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z){
            for(int y=0;y<6;++y)b.set(x,y,z,B::Stone);
            b.set(x,6,z,x>=3&&x<=13?Packed_Ice::block:B::Stone);
            if(cz*32+z==-190&&x>=3&&x<=13)for(int y=7;y<=10;++y)b.set(x,y,z,B::Stone);
        }
        ck(f.save_chunk(0,0,cz,key,b));
    }
    ck(f.flush_chunks(key));
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Row_Boat,1};
    std::ofstream stream(root/"inventory.txt");stream<<inv.serialize();stream.close();ck(bool(stream));std::cout<<"PASS fresh ice road, barrier, boat item\n";
}
