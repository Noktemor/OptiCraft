#include "world/generation/Addressable_Caves.h"
#include "world/generation/Gpu_Ridge_Levels.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {
using Word=std::array<uint32_t,6>;
auto test_height(int x,int z) {
    return 64+int(23.f*std::sin(float(x)*.02f)+17.f*std::cos(float(z)*.04f)+float((x^z)&7));
}
auto tile(int x,int z,uint32_t seed) {
    std::vector<Gpu_Cave_Dispatch::Stamp> r;
    Addressable_Caves::append(r,{x,z,32},seed,test_height);
    return r;
}
std::vector<Word> selection(const std::vector<Gpu_Cave_Dispatch::Stamp>& input,int lx,int lz,int hx,int hz) {
    std::vector<Word> r;
    for(const auto& p:input){
        if(std::floor(p.x-p.rxz)>hx||std::floor(p.z-p.rxz)>hz||
           std::ceil(p.x+p.rxz)<lx||std::ceil(p.z+p.rxz)<lz)continue;
        r.push_back({std::bit_cast<uint32_t>(p.x),std::bit_cast<uint32_t>(p.y),
            std::bit_cast<uint32_t>(p.z),std::bit_cast<uint32_t>(p.rxz),std::bit_cast<uint32_t>(p.ry),p.type});
    }
    // Neither stamp ordering nor observer-specific duplicate suppression is
    // used to make the common geometry appear equal.
    return r;
}
}
int main() {
    static_assert(Gpu_Ridge_Levels::shader_contract_version(9)==8);
    static_assert(Gpu_Ridge_Levels::shader_contract_version(8)==8);
    static_assert(Gpu_Ridge_Levels::shader_contract_version(6)==6);
    static_assert(Gpu_Ridge_Levels::shader_contract_version(4)==4);
    constexpr std::array offsets{-7856,-272,-257,-121,-64,-32,-1,0,29,31,60,63,129,4064,6898,32737,-32766};
    size_t total=0, cases=0;
    for(auto seed:{12345u,31337u,0xfedcba98u,84887u,19u})for(int x:offsets)for(int z:offsets){
        const auto a=tile(x,z,seed);
        for(auto ds:{std::array{13,0},std::array{0,15},std::array{-8,-17}}){
            const auto b=tile(x+ds[0],z+ds[1],seed);
            const int lx=std::max(x,x+ds[0]),hx=std::min(x+31,x+ds[0]+31);
            const int lz=std::max(z,z+ds[1]),hz=std::min(z+31,z+ds[1]+31);
            const auto one=selection(a,lx,lz,hx,hz),two=selection(b,lx,lz,hx,hz);
            assert(one==two);total+=one.size();++cases;
        }
    }
    assert(total>20000);
    std::cout<<cases<<" overlapping signed windows, "<<total<<" exact shared stamps\n";
}
