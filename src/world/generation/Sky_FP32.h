#pragma once
#include "world/generation/Climate_FP32.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-fast-math", "fp-contract=off")
#endif
namespace Worldgen_FP32 {
using uint=uint32_t;using glm::min;using glm::max;using glm::umulExtended;
class Sky {
 using uvec2=glm::uvec2;using ivec2=glm::ivec2;
 Climate& climate_;int low_,high_;
 float skyField(int field,float x,float z,int octaves,float frequency){
  float amp=1.f,sum=0.f,weight=0.f;
  for(int i=0;i<octaves;++i){float px=x*frequency,pz=z*frequency;sum+=climate_.noise2d(field,px,pz)*amp;weight+=amp;frequency*=2.f;amp*=.5f;}return sum/weight;
 }
 float skyHeight(int x,int z){Climate::Raw raw{};for(int f:{2,3,5,6,7})raw.value[f]=climate_.sampleField(f,float(x),float(z));return climate_.heightAt(raw,low_,high_);}
public:
 Sky(Climate& climate,int low,int high):climate_(climate),low_(low),high_(high){}
#define precise
#include "shared/Sky_FP32.inl"
#undef precise
};
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
