#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/chunks/Chunk.h"
#include "world/crafting/Double_Flower.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using V=glm::ivec3;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets and biome");
    const std::filesystem::path root(argv[1]);ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    const bool fern=std::string_view(argv[2])=="fern";
    const auto biome=fern?Biome_Id::Taiga:Biome_Id::Plains;
    const auto wanted=fern?Double_Flower::large_fern:Double_Flower::long_grass;
    World_Generator g("Classic",31337,Dimension_Id::Single_Biome);g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(biome);
    std::optional<V> target;
    for(int z=-4;z<=4&&!target;++z)for(int x=-4;x<=4&&!target;++x)for(int y=1;y<=5&&!target;++y){
        std::vector<uint32_t> ops;Generation_Overlay o(x,y,z,ops);g.place_double_grass_in_chunk(o);
        for(auto w:ops){
            if(B(uint16_t(w))!=wanted)continue;
            const V p=V(x,y,z)*32+V((w>>16)&31,(w>>26)&31,(w>>21)&31);
            const int ground=g.get_height(p.x,p.z+6);
            if(ground!=p.y-1||g.get_block(p.x,ground+1,p.z+6)!=B::Air||
               g.get_block(p.x,ground+2,p.z+6)!=B::Air)continue;
            bool open=true;
            for(int dz=1;dz<6;++dz)if(g.get_height(p.x,p.z+dz)>ground){open=false;break;}
            if(!open)continue;
            if(p.y%32==31)continue;
            Chunk c(x,y,z,g);auto prep=g.prepare_chunk_column(x,z,{y});
            g.generate_prepared_chunk(prep,0,c);c.finish_generation(false,true);
            const auto l=p-V(x,y,z)*32;
            if(c.get_block(l.x,l.y,l.z)==wanted&&c.get_block(l.x,l.y+1,l.z)==Double_Flower::other(wanted)){
                target=p;break;
            }
        }
    }
    ck(target.has_value(),"naturally materialized plant with camera");
    const auto p=*target;
    World_Settings s;s.name=fern?"Natural fern test":"Natural long grass test";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="single_biome";s.biome=biome_name(biome);s.game_mode="spectator";s.has_player_position=true;
    s.player_x=p.x+.5f;s.player_y=float(g.get_height(p.x,p.z+6)+1);s.player_z=p.z+6.5f;
    s.day_time=.25f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    std::ofstream expected(root/"expected.txt");expected<<p.x<<' '<<p.y<<' '<<p.z<<' '<<(fern?"large_fern":"long_grass")<<'\n';
    std::cout<<"PASS natural materialized "<<(fern?"fern":"long grass")<<" at "<<p.x<<','<<p.y<<','<<p.z<<"; no fixture chunks written\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
