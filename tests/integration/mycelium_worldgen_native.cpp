#include "world/generation/World_Generator.h"
#include "world/crafting/Mushroom_Blocks.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <algorithm>
#include <cmath>
#include <array>
#include <map>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool v,const char* why){if(!v)throw std::runtime_error(why);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const auto soil=Mushroom_Growth::mycelium;
    World_Generator g("Classic",31337,Dimension_Id::Single_Biome);
    g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(Biome_Id::Mushroom_Fields);
    std::array<Gpu_Layer_Dispatch::Layer,1024> layers{};
    int soil_samples=0,water_samples=0,exact=0,flora=0,plains_controls=0;
    // Negative, positive, and origin coordinates. Choose actual generated columns
    // rather than an artificial height map.
    for(const auto c:std::array<glm::ivec2,6>{{{0,0},{-5,4},{19,-13},{-41,-31},{51,63},{-37,83}}}){
        ck(g.export_gpu_layer_reference(c.x,c.y,layers),"actual layer reference");
        std::vector<int> ys;
        for(const auto& l:layers){
            ck(l.biome==uint32_t(Biome_Id::Mushroom_Fields),"forced biome");
            const auto top=static_cast<B>(l.packed_layers&65535u);
            if(l.height>=62.f){
                ck(top==soil,"land surface");
                ++soil_samples;
                int y=int(std::floor(l.height))/32;
                if(std::find(ys.begin(),ys.end(),y)==ys.end())ys.push_back(y);
            }else{
                ck(top!=soil,"underwater retains sediment");
                ++water_samples;
            }
        }
        if(ys.empty())continue;
        auto prepared=g.prepare_chunk_column(c.x,c.y,ys);
        std::map<int,std::unique_ptr<Chunk>> chunks;
        for(size_t i=0;i<ys.size();++i){auto p=std::make_unique<Chunk>(c.x,ys[i],c.y,g);g.generate_prepared_chunk(prepared,i,*p);p->finish_generation(false,true);chunks.emplace(ys[i],std::move(p));}
        for(int z=0;z<32;++z)for(int x=0;x<32;++x){
            const auto& l=layers[z*32+x];if(l.height<62.f)continue;
            const int y=int(std::floor(l.height)),cy=y/32;
            const auto sample=g.surface_visual_sample(c.x*32+x,c.y*32+z,16);
            ck(sample.second==soil,"far material uses same soil");
            auto& chunk=*chunks.at(cy);
            if(chunk.get_block(x,y%32,z)==soil){
                ++exact;
                if(y%32!=31&&Mushroom_Growth::small(chunk.get_block(x,y%32+1,z)))++flora;
            }
        }
    }
    World_Generator control("Classic",31337,Dimension_Id::Single_Biome);
    control.set_generation_algorithm(9);control.set_hydrology_revision(2);control.set_biome(Biome_Id::Plains);
    ck(control.export_gpu_layer_reference(0,0,layers),"control reference");
    for(const auto& l:layers){ck((l.packed_layers&65535u)!=uint32_t(soil),"other biome unchanged");++plains_controls;}
    std::cout<<"COUNTS land="<<soil_samples<<" underwater="<<water_samples<<" actual voxels="<<exact
             <<" small mushrooms on soil="<<flora<<" plains controls="<<plains_controls<<std::endl;
    ck(soil_samples>0&&exact>0&&flora>0&&plains_controls==1024,"production growth terrain and flora");
    std::cout<<"PASS actual generation and natural mushrooms\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
