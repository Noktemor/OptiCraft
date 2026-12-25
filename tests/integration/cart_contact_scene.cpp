#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/transport/Rail_Carts.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];World_File file(root/"world.json");
    if(mode=="verify"){
        Rail_Carts carts;ck(carts.open(root/"rail_carts_superflat.txt")&&carts.carts().size()==4,"four carts");
        const auto& c=carts.carts();
        for(size_t i=0;i<c.size();++i){std::cout<<"Cart "<<i<<" Z "<<c[i].position().z<<" off "<<c[i].derailed<<'\n';ck(c[i].cargo&&c[i].cargo->slots[0].custom_name=="Cargo "+std::to_string(i)&&c[i].cargo->slots[0].count==3,"exact cargo");}
        ck(c[1].position().z<7.15f,"rail cart contacted and moved forward");ck(c[3].derailed&&c[3].position().z<7.44f,"offrail contacted and moved forward");
        for(unsigned i:{0u,2u})ck(glm::distance(c[i].position(),c[i+1].position())>=.849f,"no hull overlap");
        std::cout<<"PASS actual rail and offrail momentum transfer, four original cargos.\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    World_Settings w;w.name="Cart contact";w.seed=31337;w.generation_algorithm=9;w.hydrology_revision=2;w.dimension="superflat";w.game_mode="creative";w.difficulty=0;
    w.has_player_position=true;w.player_x=8.5f;w.player_y=7.f;w.player_z=10.f;w.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(w),"world");
    World_Generator g("Classic",w.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid grid;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    for(int z=3;z<=12;++z)grid.set(8,7,z,B::Mine_Rail);
    ck(file.save_chunk(0,0,0,g.get_storage_key(),grid)&&file.flush_chunks(g.get_storage_key()),"grid");
    Rail_Carts carts;for(int x:{8,14})for(int z:{8,7})ck(carts.spawn({x,7,z},0,true),"cargo cart");
    for(size_t i=0;i<carts.carts().size();++i){auto& cargo=carts.carts()[i].cargo->slots[0];cargo={B::Gold_Ingot,3};cargo.custom_name="Cargo "+std::to_string(i);}
    std::ofstream c(root/"rail_carts_superflat.txt");carts.write(c);ck(bool(c),"carts");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
