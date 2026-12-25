#include "world/generation/World_Generator.h"
#include "world/crafting/Soil_Blocks.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <algorithm>
#include <map>
#include <cmath>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool v,const char* why){if(!v)throw std::runtime_error(why);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    int all=0;
    for(auto biome:{Biome_Id::Taiga,Biome_Id::Steppe,Biome_Id::Plains}){
        World_Generator g("Classic",31337,Dimension_Id::Single_Biome);
        g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(biome);
        const auto wanted=biome==Biome_Id::Taiga?Soil_Blocks::podzol:Soil_Blocks::coarse_dirt;
        std::array<Gpu_Layer_Dispatch::Layer,1024> layers{};
        int count=0,actual=0;
        for(auto c:std::array<glm::ivec2,4>{{{0,0},{-5,4},{19,-13},{-41,-31}}}){
            ck(g.export_gpu_layer_reference(c.x,c.y,layers),"layers");
            std::vector<int> ys;
            for(const auto& l:layers){
                const auto top=static_cast<B>(uint16_t(l.packed_layers));
                if(top==Soil_Blocks::podzol||top==Soil_Blocks::coarse_dirt){
                    ck(biome!=Biome_Id::Plains&&top==wanted,"only intended biome");++count;
                    const int y=int(std::floor(l.height))/32;
                    if(std::find(ys.begin(),ys.end(),y)==ys.end())ys.push_back(y);
                }
            }
            if(ys.empty())continue;
            auto prepared=g.prepare_chunk_column(c.x,c.y,ys);
            std::map<int,std::unique_ptr<Chunk>> chunks;
            for(size_t i=0;i<ys.size();++i){auto p=std::make_unique<Chunk>(c.x,ys[i],c.y,g);g.generate_prepared_chunk(prepared,i,*p);chunks.emplace(ys[i],std::move(p));}
            for(int z=0;z<32;++z)for(int x=0;x<32;++x){
                const auto& l=layers[z*32+x];if(static_cast<B>(uint16_t(l.packed_layers))!=wanted)continue;
                int y=int(std::floor(l.height));
                ck(g.surface_visual_sample(c.x*32+x,c.y*32+z,16).second==wanted,"LOD soil material");
                if(chunks.at(y/32)->get_block(x,y%32,z)==wanted)++actual;
            }
        }
        ck(biome==Biome_Id::Plains?count==0:count>0&&actual>0,"real generated soil");
        std::cout<<"biome "<<unsigned(biome)<<" chosen "<<count<<" actual "<<actual<<'\n';all+=actual;
    }
    ck(all>0,"nonempty real soil");
    std::cout<<"PASS true natural soil patches and Plains control\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
