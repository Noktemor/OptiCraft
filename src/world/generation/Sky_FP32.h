#pragma once
#include "world/generation/Climate_FP32.h"
#include <array>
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
 // Optional, short-lived memo: only callers generating a whole column use it.
 // The complete anchor key never depends on the first voxel visited in a cell.
public:
 struct Anchor_Cache {
    struct Entry {
        int cx=0,cz=0,height=0,low=0,high=0;
        uint32_t hash_x=0,hash_y=0;
        const Climate* climate=nullptr;
        bool ground=false;
    };
    std::array<Entry,16> entries{};
 };
private:
 Anchor_Cache* anchors_;
 int memoAnchorHeight(int cx,int cz,uvec2 h,bool ground){
    if(!anchors_ || !ground)return skyAnchorHeight(cx,cz,h,ground);
    const auto i=(uint32_t(cx)*0x9e3779b9u ^ uint32_t(cz)*0x85ebca6bu);
    auto& e=anchors_->entries[(i^(i>>16))&15u];
    if(e.climate==&climate_ && e.low==low_ && e.high==high_ && e.cx==cx && e.cz==cz &&
       e.hash_x==h.x && e.hash_y==h.y && e.ground==ground)return e.height;
    const int y=skyAnchorHeight(cx,cz,h,ground);
    e={cx,cz,y,low_,high_,h.x,h.y,&climate_,ground};
    return y;
 }
public:
 Sky(Climate& climate,int low,int high,Anchor_Cache* anchors=nullptr)
    :climate_(climate),low_(low),high_(high),anchors_(anchors){}
#define precise
#define SKY_INOUT(type) type&
#define SKY_ANCHOR_HEIGHT memoAnchorHeight
#include "shared/Sky_FP32.inl"
#undef SKY_INOUT
#undef precise
};
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
