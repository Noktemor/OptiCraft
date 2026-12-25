#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Ladder_Mount.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <array>
namespace fs=std::filesystem;
using B=Block_Types;
using V=glm::ivec3;
static constexpr B ladder=B(411);
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
struct Mounted {V cell;uint8_t facing;bool supported;};
static constexpr std::array<Mounted,6> examples={{{{20,8,0},0,false},{{21,8,0},0,true},
    {{25,8,-1},2,false},{{26,8,-1},2,true},{{20,8,5},3,false},{{21,8,5},1,true}}};
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const fs::path root(argv[1]);World_Generator g("Classic",31337,Dimension_Id::Superflat);
    g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    if(argc==3){
        ck(std::string(argv[2])=="--verify","verify arg");World_File f(root/"world.json");
        for(const auto& e:examples){
            const int cz=e.cell.z<0?-1:0;
            Chunk_Block_Grid b;ck(f.load_chunk(0,0,cz,key,b),"load section");
            const auto local=e.cell-V(0,0,32*cz);
            ck(b.get(local.x,local.y,local.z)==(e.supported?ladder:B::Air),"ladder saved state");
            if(e.supported)ck(b.get_meta(local.x,local.y,local.z)==e.facing,"support orientation");
        }
        std::cout<<"PASS persisted three invalid removed, three correctly mounted retained.\n";return 0;
    }
    ck(!fs::exists(root)&&fs::create_directories(root),"fresh directory");
    World_File f(root/"world.json");World_Settings s;s.name="Ladder arrival scene";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=11.5f;ck(f.save(s),"settings");
    for(int cz=-1;cz<=0;++cz){
        Chunk_Block_Grid b;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<7;++y)b.set(x,y,z,B::Stone);
        for(const auto& e:examples){
            auto write=[&](V p,B type,uint8_t meta){
                if((p.z<0?-1:0)!=cz)return;
                p.z-=32*cz;b.set(p.x,p.y,p.z,type);b.set_meta(p.x,p.y,p.z,meta);
            };
            write(e.cell,ladder,e.facing);
            if(e.supported)write(e.cell+Ladder_Mount::offset(e.facing),B::Stone,0);
        }
        ck(f.save_chunk(0,0,cz,key,b),"save section");
    }
    ck(f.flush_chunks(key),"flush");std::cout<<"PASS prepared old unsupported and valid ladders on both sides of section seam.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
