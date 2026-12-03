#include "rendering/vulkan/streaming/OwnedWorldStartup.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include <cassert>
#include <random>
#include <iostream>
using OptiCraft::Vulkan::ownedWorldRequested;
static_assert(ownedWorldRequested(nullptr,nullptr));
static_assert(ownedWorldRequested("",nullptr));
static_assert(ownedWorldRequested("1","force"));
static_assert(!ownedWorldRequested("0",nullptr));
static_assert(!ownedWorldRequested("off",nullptr));
static_assert(!ownedWorldRequested("1","off"));
static_assert(!ownedWorldRequested(nullptr,"0"));
int main(){
    std::mt19937 rng(133);size_t checked=0,oldWords=0,newWords=0;
    auto block=[](uint32_t v,uint32_t id){return (v<<16)|id;};
    auto meta=[](uint32_t v,uint32_t m){return 0x80000000u|(v<<16)|m;};
    const std::array<uint32_t,5> alphabet{block(0,0),block(0,1),block(0,2),meta(0,0),meta(0,7)};
    for(unsigned code=0;code<15625;++code){
        unsigned k=code;std::vector<uint32_t> ops;for(int i=0;i<6;++i){ops.push_back(alphabet[k%5]);k/=5;}
        Gpu_Overlay_Work reduced;assert(reduced.prepare_certified_snapshot(0,ops));
        for(uint32_t base=0;base<4;++base){
            uint32_t a=base,b=0,m=0,aa=a,bb=b,mm=m;
            Generation_Overlay_Packet::apply(ops,a,b,m);
            Generation_Overlay_Packet::apply(reduced.packet.commands,aa,bb,mm);
            assert(a==aa&&b==bb&&m==mm);++checked;
        }
    }
    for(unsigned scene=0;scene<64;++scene){
        std::vector<uint32_t> ops;
        for(unsigned i=0;i<60000;++i){uint32_t v=rng()%(scene%2?32768:2048);ops.push_back(i%3?block(v,rng()%16):meta(v,rng()%256));}
        Gpu_Overlay_Work reduced;assert(reduced.prepare_certified_snapshot(0,ops));assert(reduced.valid_certified_snapshot_input());
        Generation_Overlay_Packet original;assert(original.compile(ops));
        std::array<uint32_t,16384> a{},b{};std::array<uint32_t,8192> m{},n{};
        for(auto& x:a)x=(rng()%16)|((rng()%16)<<16);b=a;
        for(auto t:original.tasks)original.apply(std::span(original.commands).subspan(t.begin,t.end-t.begin),a[2*t.group],a[2*t.group+1],m[t.group]);
        for(auto t:reduced.packet.tasks)reduced.packet.apply(std::span(reduced.packet.commands).subspan(t.begin,t.end-t.begin),b[2*t.group],b[2*t.group+1],n[t.group]);
        assert(a==b&&m==n);assert(reduced.packet.commands.size()<=ops.size());
        oldWords+=ops.size();newWords+=reduced.packet.commands.size();checked+=32768;
    }
    Gpu_Overlay_Work work;assert(!work.prepare_certified_snapshot(0,std::array<uint32_t,1>{0xffffu}));
    std::cout<<"Stage133: "<<checked<<" final voxel comparisons; "<<oldWords<<" -> "<<newWords<<" commands; defaults PASS\n";
}
