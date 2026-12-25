#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/crafting/Double_Flower.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <array>
using B=Block_Types;
using V=glm::ivec3;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
struct Cell{V p;B before,after;};
using namespace Double_Flower;
static constexpr std::array<Cell,12> cells={{{{20,31,8},sunflower,B::Air},{{20,32,8},other(sunflower),B::Air},
    {{21,32,8},other(peony),B::Air},{{22,31,8},rose_bush,B::Air},
    {{23,31,8},sunflower,sunflower},{{23,32,8},other(sunflower),other(sunflower)},
    {{24,32,8},peony,B::Air},{{24,33,8},other(peony),B::Air},
    {{25,32,8},peony,peony},{{25,33,8},other(peony),other(peony)},
    {{26,31,8},rose_bush,rose_bush},{{26,32,8},other(rose_bush),other(rose_bush)}}};
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);World_Generator g("Classic",31337,Dimension_Id::Superflat);
    g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    if(argc==3){
        ck(std::string(argv[2])=="--verify","verify arg");World_File f(root/"world.json");Chunk_Block_Grid lo,hi;
        ck(f.load_chunk(0,0,0,key,lo)&&f.load_chunk(0,1,0,key,hi),"saved sections");
        for(auto c:cells)ck((c.p.y<32?lo:hi).get(c.p.x,c.p.y%32,c.p.z)==c.after,"exact recovered flower cells");
        std::cout<<"PASS exact restored seam flowers.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Double flower seam";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=30.f;s.player_z=11.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    for(int cy=0;cy<2;++cy){
        Chunk_Block_Grid b;
        if(cy==0){
            for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,29,z,B::Stone);
            b.set(22,30,8,B::Grass);b.set(23,30,8,B::Grass);b.set(26,30,8,B::Grass);
            b.set(25,31,8,B::Grass);
        }
        for(auto c:cells)if(c.p.y/32==cy)b.set(c.p.x,c.p.y%32,c.p.z,c.before);
        ck(f.save_chunk(0,cy,0,key,b),"save section");
    }
    ck(f.flush_chunks(key),"flush");std::cout<<"PASS disposable invalid and valid flowers crossing vertical seam.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
