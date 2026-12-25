#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "physics/Falling_Blocks.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
using B=Block_Types;
static constexpr B mats[]={B::Sand,B::Red_Sand,B::Gravel,B::Echo_Sand};
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==3||argc==4)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root(argv[1]);const bool mass=std::string(argv[2])=="mass";
    World_Generator g("Classic",31337,Dimension_Id::Nether);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    World_File file(root/"world.json");
    auto column=[&](int x,int z){return mass?x>=9&&x<=23&&z>=9&&z<=23&&!(x>=15&&x<=17&&z>=15&&z<=17):x==10&&z==10;};
    auto material=[&](int x,int y,int z){return mats[(x+y+z)%4];};
    const int height=mass?6:1;
    Chunk_Block_Grid b;
    if(argc==4){
        ck(std::string(argv[3])=="--verify"&&file.load_chunk(0,0,0,key,b),"saved section");
        size_t found=0;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=17;y<32;++y){
            const auto expected=(x==0||x==31||z==0||z==31||y==31)?B::Stone:column(x,z)&&y<17+height?material(x,y+5,z):B::Air;
            ck(b.get(x,y,z)==expected,"exact final block positions and materials");
            if(Falling_Blocks::granular(expected))++found;
        }
        ck(found==(mass?1296:1),"conserved granular count");
        std::cout<<"PASS persisted "<<found<<" blocks at the same five-step fall distance.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Gravity Nether";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="nether";s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=17.f;s.player_z=16.5f;
    ck(file.save(s),"settings");
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){
        for(int y=0;y<=16;++y)b.set(x,y,z,B::Stone);
        for(int y=17;y<32;++y)if(x==0||x==31||z==0||z==31||y==31)b.set(x,y,z,B::Stone);
        if(column(x,z))for(int y=22;y<22+height;++y)b.set(x,y,z,material(x,y,z));
    }
    ck(file.save_chunk(0,0,0,key,b)&&file.flush_chunks(key),"saved chunk");
    std::cout<<"PASS created fixed Nether sand curtain, "<<(mass?1296:1)<<" blocks.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
