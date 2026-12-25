#include "mobs/village/Village_System.h"
#include "world/transport/Row_Boats.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const std::string_view mode=argv[1];const std::filesystem::path root=argv[2];
    if(mode=="verify-young"||mode=="verify-adult"){
        std::ifstream rows(root/"villagers.txt");ck(bool(rows),"resident save");
        Village_System village;village.deserialize(std::string{std::istreambuf_iterator<char>(rows),{}});
        std::ifstream boats_in(root/"row_boats.txt");Row_Boats boats;
        ck(boats_in&&boats.read(boats_in)&&boats.boats().size()==1&&boats.boats()[0].resident==1,"same durable boat");
        const auto* r=village.boat_resident(1);ck(r&&village.resident_count()==1&&r->health==20&&
           glm::distance(r->mob.get_position(),Row_Boats::resident_seat(boats.boats()[0]))<.02f,"exact same resident on seat");
        const bool adult=mode=="verify-adult";
        ck(r->adult()==adult,"age gated by actual roof");
        if(adult)ck(r->mob.get_scale()>.99f,"adult scale");else ck(r->age>179.8f&&r->mob.get_scale()<.6f,"growth waiting at threshold");
        std::cout<<"PASS durable "<<(adult?"adult":"young")<<" resident age "<<r->age<<" on same boat\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Boat growth roof";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=706.f;s.player_z=26.5f;s.day_time=.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z){
            b.set(x,0,z,B::Stone);
            if(cx==0&&cz==0&&x>=12&&x<=20&&z>=6&&z<=25)b.set(x,1,z,B::Water);
            else b.set(x,1,z,B::Stone);
        }
        if(cx==0&&cz==0)b.set(16,3,14,B::Stone);
        ck(f.save_chunk(cx,22,cz,key,b),"platform and roof");
    }
    ck(f.flush_chunks(key),"flush");
    std::ofstream v(root/"villagers.txt");v<<"VILLAGE_1 2\nR 1 16.95 705.9 14.65 0 0 0 0 0 0 0 0 0 179.8 20 0\n";ck(bool(v),"child");
    std::ofstream b(root/"row_boats.txt");b<<"OPTICRAFT_ROW_BOATS 1\n1\n16.5 705.875 14.5 0\n";ck(bool(b),"empty boat");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
