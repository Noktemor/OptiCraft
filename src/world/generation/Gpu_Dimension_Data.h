#pragma once
#include "world/generation/Gpu_Noise_Export.h"
#include "world/generation/Gpu_Fp32_Material.h"
#include "world/generation/Gpu_Climate_Data.h"
#include "world/dimensions/Dimension.h"
#include <bit>
// Immutable FP32 seed tables and flat layer definitions. No CPU geometry.
struct Gpu_Dimension_Data {
 std::vector<uint32_t> words=std::vector<uint32_t>(32);
 void scalar(float v){words.push_back(std::bit_cast<uint32_t>(v));}
 bool build(const OpenSimplexEnv* env,const OpenSimplexGradients* terrain,const OpenSimplexGradients* caves,const Gpu_Climate_Tables& climate,const Dimension_Info& dimension){
  words.assign(32,0);words[0]=uint32_t(dimension.flat_layers.size());words[1]=uint32_t(dimension.flat_base_y);
  for(int f=0;f<2;++f){Gpu_Noise_Tables noise;if(!export_noise_tables(env,f==0?terrain:caves,noise))return false;
   std::array<Gpu_Fp32_Material::Gradient,2048> gradients;std::vector<Gpu_Fp32_Material::Node> nodes;if(!Gpu_Fp32_Material::encode(noise,gradients,nodes))return false;
   size_t h=8+f*8;words[h]=uint32_t(words.size());for(auto v:noise.permutation)words.push_back(uint32_t(v));
   words[h+1]=uint32_t(words.size());for(auto v:gradients){scalar(v.x);scalar(v.y);scalar(v.z);scalar(0);}
   words[h+2]=uint32_t(words.size());for(const auto& n:nodes){scalar(n.dx);scalar(n.dy);scalar(n.dz);scalar(0);for(auto v:n.offsets)words.push_back(uint32_t(v));for(auto v:n.next)words.push_back(uint32_t(v));}
   words[h+3]=uint32_t(words.size());for(int v:noise.starts)words.push_back(uint32_t(v));
  }
  words[3]=uint32_t(words.size());for(auto v:climate.permutation)words.push_back(uint32_t(v));
  words[4]=uint32_t(words.size());for(auto v:climate.gradient){scalar(v.x);scalar(v.y);scalar(0);scalar(0);}
  words[5]=uint32_t(words.size());for(auto v:climate.lattice){scalar(v.dx);scalar(v.dy);scalar(0);scalar(0);words.push_back(uint32_t(v.x));words.push_back(uint32_t(v.y));words.push_back(0);words.push_back(0);}
  words[2]=uint32_t(words.size());for(auto layer:dimension.flat_layers){words.push_back(uint32_t(layer.block));words.push_back(uint32_t(layer.thickness));}return true;
 }
};
