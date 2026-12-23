#include "rendering/vulkan/worldgen/Ridge_Spirv_Float_Contract.h"
#include <cassert>
#include <fstream>
#include <iostream>
using OptiCraft::Vulkan::RidgeSpirv::requireStrictFloat32;
int main(int argc,char** argv){
    if(argc!=2&&argc!=3)return 1;
    std::ifstream in(argv[1],std::ios::binary|std::ios::ate);
    if(!in||in.tellg()<20||in.tellg()%4)return 2;
    std::vector<uint32_t> original(size_t(in.tellg())/4);
    in.seekg(0);in.read(reinterpret_cast<char*>(original.data()),original.size()*4);
    auto patched=original;
    assert(requireStrictFloat32(patched));
    assert(patched.size()==original.size()+25);
    auto duplicate=patched;assert(!requireStrictFloat32(duplicate)&&duplicate==patched);
    auto invalid=original;invalid[5]=0;auto saved=invalid;assert(!requireStrictFloat32(invalid)&&invalid==saved);
    invalid=original;invalid.pop_back();invalid.back()=0;
    saved=invalid;assert(!requireStrictFloat32(invalid)&&invalid==saved);
    auto conflict=original;conflict.insert(conflict.begin()+5,{(2u<<16)|17u,4465u});
    saved=conflict;assert(!requireStrictFloat32(conflict)&&conflict==saved);
    size_t modeCount=0,capCount=0,extCount=0;uint32_t entry=0;
    for(size_t i=5;i<patched.size();i+=patched[i]>>16){
        auto op=patched[i]&0xffffu;
        if(op==15)entry=patched[i+2];
        if(op==16&&patched[i+2]>=4459&&patched[i+2]<=4463){assert(patched[i+1]==entry&&patched[i+3]==32);++modeCount;}
        if(op==17&&patched[i+1]>=4464&&patched[i+1]<=4468)++capCount;
        if(op==10&&patched[i+1]==1599492179u)++extCount;
    }
    assert(modeCount==3&&capCount==3&&extCount==1);
    if(argc==3){std::ofstream out(argv[2],std::ios::binary);out.write(reinterpret_cast<const char*>(patched.data()),patched.size()*4);if(!out)return 3;}
    std::cout<<"strict contract modes="<<modeCount<<" capabilities="<<capCount<<" extension="<<extCount<<" malformed/conflicting/duplicate rejected\n";
}
