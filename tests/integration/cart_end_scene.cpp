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
        Rail_Carts carts;ck(carts.open(root/"rail_carts_superflat.txt")&&carts.carts().size()==2,"two carts");
        const auto& c=carts.carts();
        for(size_t i=0;i<c.size();++i)std::cout<<"Cart "<<i<<" feet "<<c[i].position().y<<" Z "<<c[i].position().z<<" off "<<c[i].derailed<<'\n';
        ck(c[0].derailed&&!c[0].departing&&c[0].position().z<6.5f&&std::abs(c[0].position().y-7.08f)<.025f,"actual cliff departure");
        ck(c[1].position().z>=7.48f&&!c[1].derailed&&std::abs(c[1].position().y-15.08f)<.025f,"wall holds rail");
        for(auto& cart:c)ck(cart.cargo&&cart.cargo->slots[0].type==B::Gold_Ingot&&cart.cargo->slots[0].count==3,"cargo exact");
        std::cout<<"PASS actual open rail departure and wall stop, two original cargos.\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    World_Settings w;w.name="Open rail end";w.seed=31337;w.generation_algorithm=9;w.hydrology_revision=2;w.dimension="superflat";w.game_mode="creative";w.difficulty=0;
    w.has_player_position=true;w.player_x=8.5f;w.player_y=15.f;w.player_z=10.f;w.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(w),"world");
    World_Generator g("Classic",w.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid grid;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    for(int x0:{8,14}){
        for(int x=x0-1;x<=x0+1;++x)for(int z=7;z<=12;++z)grid.set(x,14,z,B::Stone);
        grid.set(x0,15,8,B::Mine_Rail);grid.set(x0,15,7,B::Mine_Rail);
    }
    for(int x=13;x<=15;++x)for(int y=15;y<=17;++y)grid.set(x,y,6,B::Stone);
    ck(file.save_chunk(0,0,0,g.get_storage_key(),grid)&&file.flush_chunks(g.get_storage_key()),"grid");
    Rail_Carts carts;ck(carts.spawn({8,15,8},0,true)&&carts.spawn({14,15,8},0,true),"two carts");
    for(auto& c:carts.carts())c.cargo->slots[0]={B::Gold_Ingot,3};
    std::ofstream c(root/"rail_carts_superflat.txt");carts.write(c);ck(bool(c),"carts");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
