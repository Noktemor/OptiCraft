#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/chunks/Orgasm_Far_Empty_Mask.h"
#include <cassert>
#include <iostream>
#include <random>
using namespace Chunk_Residency;
static bool decode(const std::vector<uint32_t>& w,size_t start,int x,int y,int z){
    uint32_t h=uint32_t(x)*0x9e3779b9u^uint32_t(y)*0x85ebca6bu^uint32_t(z)*0xc2b2ae35u;
    h^=h>>16;h*=0x7feb352du;h^=h>>15;
    uint32_t slot=h&63u;
    for(uint32_t i=0;i<64;++i,slot=(slot+1)&63){
        size_t at=start+slot*4;
        if(at+3>=w.size()||w[at+3]==0)return false;
        if(w[at]==uint32_t(x)&&w[at+1]==uint32_t(y)&&w[at+2]==uint32_t(z))return true;
    }
    return false;
}
int main(){
    std::mt19937 rnd(44231);
    size_t checks=0;
    for(int trial=0;trial<1000;++trial){
        std::vector<Far_Saved_Empty> e;
        for(int i=0;i<24;++i)e.push_back({int(rnd()%255)-127,6+int(rnd()%10),int(rnd()%255)-127});
        for(bool section:{false,true}){
            const uint32_t side=5,cells=25,start=(section?5:4)+(cells+31)/32+(section?cells*2:0);
            std::vector<uint32_t> w(start,0);w[0]=section?0x4f434653u:0x4f434648u;
            assert(append_far_empty_mask(w,e,section));
            assert(w[0]==(section?farEmptySections:farEmptyMask)&&w.size()==start+256);
            for(auto k:e){assert(decode(w,start,k.x,k.y,k.z));++checks;}
            for(int i=0;i<128;++i){
                const int x=int(rnd()%300)-150,y=6+int(rnd()%10),z=int(rnd()%300)-150;
                bool expected=false;for(auto k:e)expected|=k.x==x&&k.y==y&&k.z==z;
                assert(decode(w,start,x,y,z)==expected);++checks;
            }
        }
    }
    std::vector<uint32_t> w{0x4f434653u,0,0,0};assert(!append_far_empty_mask(w,{},true)&&w.size()==4&&w[0]==0x4f434653u);
    std::cout<<"EMPTY MASK exact "<<checks<<" probes, negative coords, both layouts, absent extension\n";
}
