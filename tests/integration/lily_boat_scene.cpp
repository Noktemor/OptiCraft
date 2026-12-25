#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Lily_Pad.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <iostream>
using B=Block_Types;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
static int fd(int n){return (n>=0?n:n-31)/32;}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);
    World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();
    if(argc==3){
        ck(std::string(argv[2])=="--verify","argument");World_File f(root/"world.json");
        auto read=[&](int x,int z,B expected){Chunk_Block_Grid b;const int cz=fd(z);ck(f.load_chunk(0,0,cz,key,b),"saved section");ck(b.get(x,6,z-cz*32)==expected&&b.get_meta(x,6,z-cz*32)==0,"exact saved source or plant");};
        for(int z:{4,0,-4,-8})read(8,z,B::Water);
        read(12,0,Lily_Pad::block);read(8,-2,B::Kelp);
        std::cout<<"PASS four cleared leaves saved as sources, off-route leaf and kelp unchanged.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh root");
    World_File f(root/"world.json");World_Settings s;s.name="Lily boat road";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=11.5f;ck(f.save(s),"world settings");
    for(int cz=-2;cz<=0;++cz){
        Chunk_Block_Grid b;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z){
            const int wz=cz*32+z;
            for(int y=0;y<6;++y)b.set(x,y,z,B::Stone);
            const bool canal=x>=3&&x<=13&&wz<=10&&wz>=-23;
            b.set(x,6,z,canal?B::Water:B::Stone);
            if(wz==-24&&x>=3&&x<=13)for(int y=7;y<=10;++y)b.set(x,y,z,B::Stone);
            if(x==8&&(wz==4||wz==0||wz==-4||wz==-8))b.set(x,6,z,Lily_Pad::block);
            if(x==12&&wz==0)b.set(x,6,z,Lily_Pad::block);
            if(x==8&&wz==-2)b.set(x,6,z,B::Kelp);
        }
        ck(f.save_chunk(0,0,cz,key,b),"world section");
    }
    ck(f.flush_chunks(key),"flush");
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Row_Boat,1};
    std::ofstream stream(root/"inventory.txt");stream<<inv.serialize();stream.close();ck(bool(stream),"inventory");
    std::cout<<"PASS disposable canal, four center leaves, kelp, intact off-route leaf and wall.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
