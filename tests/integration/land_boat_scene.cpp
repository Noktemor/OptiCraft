#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/transport/Row_Boats.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <iostream>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    bool verify=argc==3&&std::string_view(argv[1])=="verify";
    const std::filesystem::path root=argv[verify?2:1];
    if(verify){
        std::ifstream in(root/"inventory.txt");ck(bool(in),"saved inventory");
        Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));
        ck(inv.get_hotbar_slot(0).type==B::Row_Boat&&inv.get_hotbar_slot(0).count==1,"only successful dry placement consumed one");
        Row_Boats boats;std::ifstream saved(root/"row_boats_superflat.txt");
        ck(bool(saved)&&boats.read(saved)&&boats.boats().size()==1,"one durable boat");
        auto p=boats.boats().front().position;std::cout<<"Boat at "<<p.x<<' '<<p.y<<' '<<p.z<<'\n';
        ck(p.x>7&&p.x<10&&p.z>7&&p.z<13&&std::abs(p.y-7.18f)<.05f,"exact stone support");
        std::cout<<"PASS one dry stone boat and one item retained after partial rejection\n";return 0;
    }
    ck(std::filesystem::create_directories(root),"fresh world");
    World_File f(root/"world.json");World_Settings s;s.name="Dry boat";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.has_player_position=true;s.player_x=16.5f;s.player_y=8.f;s.player_z=10.5f;ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();
    Chunk_Block_Grid b;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,y==6&&x>=14&&x<=18?B::Stone_Slab:B::Stone);
    ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"floor");
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Row_Boat,2};
    std::ofstream out(root/"inventory.txt");out<<inv.serialize();ck(bool(out),"inventory");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
