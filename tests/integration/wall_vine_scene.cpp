#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Wall_Vine.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    fs::path root(argv[1]);World_Generator g("Classic",31337,Dimension_Id::Superflat);
    g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();
    if(argc==3){
        World_File f(root/"world.json");
        auto at=[&](V p){
            const int cy=p.y/32,cz=p.z<0?-1:0;
            Chunk_Block_Grid b;ck(f.load_chunk(0,cy,cz,key,b),"load saved section");
            return b.get(p.x,p.y-32*cy,p.z-32*cz);
        };
        for(auto p:{V(20,8,0),V(20,9,0),V(20,10,0),V(22,31,5)})ck(at(p)==B::Air,"invalid hanging vine removed");
        for(auto p:{V(21,8,0),V(23,31,5),V(23,32,5)})ck(at(p)==Wall_Vine::block,"valid independent or upper support retained");
        std::cout<<"PASS exact saved wall/vertical support after detach.\n";return 0;
    }
    ck(!fs::exists(root)&&fs::create_directories(root),"fresh directory");
    World_File f(root/"world.json");World_Settings s;
    s.name="Wall Vine scene";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    s.game_mode="survival";s.has_player_position=true;s.player_x=20.5f;s.player_y=7.f;s.player_z=5.5f;ck(f.save(s),"settings");
    for(int cy=0;cy<=1;++cy)for(int cz=-1;cz<=0;++cz){
        Chunk_Block_Grid b;
        if(cy==0)for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<7;++y)b.set(x,y,z,B::Stone);
        auto write=[&](V p,B type){
            if(p.y/32!=cy||(p.z<0?-1:0)!=cz)return;
            b.set(p.x,p.y-cy*32,p.z-cz*32,type);b.set_meta(p.x,p.y-cy*32,p.z-cz*32,0);
        };
        for(int y=8;y<=10;++y)write({20,y,0},Wall_Vine::block);
        write({20,10,-1},B::Jungle_Log);
        write({21,8,0},Wall_Vine::block);write({21,8,-1},B::Stone);
        write({22,31,5},Wall_Vine::block); // invalid above and wall
        write({23,31,5},Wall_Vine::block);write({23,32,5},Wall_Vine::block);
        write({23,32,4},B::Jungle_Log);
        ck(f.save_chunk(0,cy,cz,key,b),"save section");
    }
    ck(f.flush_chunks(key),"flush");std::cout<<"PASS prepared wall and vertical seam fixture.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
