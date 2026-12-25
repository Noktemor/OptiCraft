#include "world/generation/World_Generator.h"
#include "world/crafting/Mushroom_Shape.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
int main(int argc,char**argv)try{
    if(argc!=2||!Atlas_Registry::get_instance().load_all("assets/atlases",false))throw std::runtime_error("arguments or assets");
    const std::filesystem::path root=argv[1];
    if(std::filesystem::exists(root)||!std::filesystem::create_directories(root))throw std::runtime_error("fresh world");
    World_Generator g("Classic",31337,Dimension_Id::Overworld);
    g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    int wx=0,wz=0,y=0;bool found=false;
    // Horizon renderer is Overworld-only. Locate an actual naturally classified
    // fungal biome rather than modifying the runtime or forcing a test route.
    for(int z=-16384;z<=16384&&!found;z+=64)for(int x=-16384;x<=16384&&!found;x+=64){
        if(g.surface_biome_id(x,z)!=Biome_Id::Mushroom_Fields)continue;
        int nearby=0;for(int dz:{-32,0,32})for(int dx:{-32,0,32})
            nearby+=g.surface_biome_id(x+dx,z+dz)==Biome_Id::Mushroom_Fields;
        if(nearby<5)continue;
        for(int dz=-48;dz<=48&&!found;dz+=8)for(int dx=-48;dx<=48&&!found;dx+=8)
            if(auto p=g.surface_visual_tree(x+dx,z+dz,8);p&&Mushroom_Growth::far_kind((*p)[3])){
                wx=(*p)[0]+4;wz=(*p)[2]+20;y=g.get_height(wx,wz);found=y>=63;
            }
    }
    if(!found)throw std::runtime_error("no land viewpoint");
    World_Settings s;s.name="Mushroom fields";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="overworld";s.game_mode="spectator";
    s.has_player_position=true;s.player_x=wx+.5f;s.player_y=float(y+26);s.player_z=wz+.5f;
    World_File file(root/"world.json");if(!file.save(s))throw std::runtime_error("settings");
    std::cout<<"PASS disposable scenic world at "<<wx<<' '<<y+26<<' '<<wz<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
