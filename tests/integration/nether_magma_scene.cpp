#include "world/generation/World_Generator.h"
#include "world/generation/Nether_Magma.h"
#include "world/chunks/Chunk.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <optional>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Natural magma";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="nether";s.game_mode="creative";
    World_Generator g("Classic",s.seed,Dimension_Id::Nether);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    std::optional<glm::ivec3> chosen;
    for(int z=-8;z<=8&&!chosen;++z)for(int x=-8;x<=8&&!chosen;++x)for(int y=1;y<=1&&!chosen;++y){
        std::vector<glm::ivec3> sites;
        Nether_Magma::emit(s.seed,x*32,y*32,z*32,[&](int i,int j,int k){return g.get_block(i,j,k);},
          [&](int i,int j,int k){if(g.get_block(i,j+1,k)==B::Air&&g.get_block(i,j+2,k)==B::Air)sites.emplace_back(i,j,k);});
        if(sites.empty())continue;
        Chunk c(x,y,z,g);auto prep=g.prepare_chunk_column(x,z,{y});g.generate_prepared_chunk(prep,0,c);c.finish_generation(false,true);
        for(auto p:sites){if(c.get_block(p.x-x*32,p.y-y*32,p.z-z*32)==Magma_Block::block){chosen=p;break;}}
    }
    ck(chosen.has_value(),"real exposed generated magma");
    s.has_player_position=true;s.player_x=chosen->x+.5f;s.player_y=chosen->y+1.f;s.player_z=chosen->z+.5f;
    World_File file(root/"world.json");ck(file.save(s),"world settings only");
    std::ofstream marker(root/"probe.txt");marker<<chosen->x<<' '<<chosen->y<<' '<<chosen->z<<'\n';ck(bool(marker),"probe");
    std::cout<<"PASS fresh Nether seed without saved chunks; natural magma probe "<<chosen->x<<' '<<chosen->y<<' '<<chosen->z<<'\n';
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
