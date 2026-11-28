#include "world/generation/World_Generator.h"
#include "world/generation/Layers_FP32.h"
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
int main(){
 size_t checked=0;
 for(uint32_t seed:{1u,42u,4202026u}){
  World_Generator generator("",seed,Dimension_Id::Overworld);generator.set_generation_algorithm(4);
  auto tables=std::make_unique<Gpu_Climate_Tables>();if(!generator.export_gpu_climate_tables(*tables))return 1;
  auto climate=std::make_unique<Worldgen_FP32::Climate>(*tables);Worldgen_FP32::Layers layers(seed,false,0);
  for(auto coord:{std::pair{0,0},std::pair{-17,9},std::pair{1000,-1000}}){
   std::array<Gpu_Climate_Dispatch::Terrain,1024> actual;
   std::array<Gpu_Layer_Dispatch::Layer,1024> actualLayers;
   if(!generator.export_gpu_climate_reference(coord.first,coord.second,actual)||!generator.export_gpu_layer_reference(coord.first,coord.second,actualLayers))return 2;
   auto sample=[&](int x,int z){Worldgen_FP32::Climate::Raw r{};for(int f=0;f<8;++f)r.value[f]=climate->sampleField(f,float(x),float(z));return r;};
   for(int z=0;z<32;++z)for(int x=0;x<32;++x){
    int wx=coord.first*32+x,wz=coord.second*32+z;
    auto expected=climate->reconstruct(sample(wx,wz),sample(wx+1,wz),sample(wx,wz+1),Config::world_min_y,Config::world_max_y);
    auto layer=layers.evaluate(expected,wx,wz);int i=z*32+x;
    if(std::memcmp(&expected,&actual[i],sizeof(expected)))throw std::runtime_error("Production climate mismatch");
    if(std::memcmp(&layer,&actualLayers[i],sizeof(layer)))throw std::runtime_error("Production layer mismatch");
    if(generator.get_height(wx,wz)!=int(std::floor(expected.height)))throw std::runtime_error("Production height mismatch");
    ++checked;
   }
  }
 }
 std::cout<<checked<<" production CPU columns exactly match shared FP32 terrain/layer contract\n";
}
