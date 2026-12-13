#include "rendering/GL_Readback_Contract.h"
#include <array>
#include <iostream>
using namespace GL_Readback_Contract;
int main(){
    int total=0, passed=0;
    auto check=[&](bool ok,const char* label){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
    check(classify(true,false)==Fence::Ready,"signalled fence permits read");
    check(classify(false,true)==Fence::Busy,"timeout retains batch");
    check(classify(false,false)==Fence::Replace,"wait failure replaces fence without retiring batch");
    check(matches(7,11,22,7,11,22),"matching generation accepted");
    check(!matches(7,11,23,7,11,22),"reused handle and version reject old ticket");
    check(!matches(8,11,22,7,11,22),"different handle rejected");
    check(!matches(7,12,22,7,11,22),"different version rejected");
    check(!matches(7,11,0,7,11,0),"unset ticket rejected");
    std::array<uint32_t,4> data{8,17,32,64}, stage{}, published{1,2,3,4};
    const auto old=published;
    unsigned failures=0, unmapped=0, applied=0;
    auto apply=[&](Read result){if(result==Read::Valid){published=stage;++applied;}return result;};
    auto map=[&](){return data.data();};
    auto missing=[]()->const uint32_t*{return nullptr;};
    auto ok=[&](){++unmapped;return true;};
    auto corrupt=[&](){++unmapped;return false;};
    check(apply(read(stage,failures,missing,ok))==Read::Retry&&failures==1&&unmapped==0&&published==old,"first failed map retains batch and active metadata");
    check(apply(read(stage,failures,missing,ok))==Read::Retry&&failures==2&&unmapped==0,"second failed map retains batch");
    check(apply(read(stage,failures,missing,ok))==Read::Rebuild&&failures==3&&applied==0,"persistent map failure requests rebuild without publication");
    failures=0;
    check(apply(read(stage,failures,map,corrupt))==Read::Rebuild&&unmapped==1&&published==old&&applied==0,"unmap corruption discards copied counters");
    check(apply(read(stage,failures,missing,ok))==Read::Retry&&failures==1,"transient map failure");
    check(apply(read(stage,failures,map,ok))==Read::Valid&&failures==0&&published==data&&applied==1,"successful map and unmap publishes once and resets failures");
    bool generations=true;for(uint64_t i=1;i<=100000;++i)generations &= matches(1,5,i,1,5,i)&&!matches(1,5,i+1,1,5,i);
    check(generations,"100000 reused-handle ticket cases");
    std::cout<<passed<<'/'<<total<<" checks passed\n"; return passed==total?0:1;
}
