#include "world/generation/Ridge_Height_Proof.h"
#include <cassert>
#include <iostream>
using namespace Worldgen_Ridge;
int value(int x,int z){return (x*13+z*9)%123;}
Height_Result make(int rx,int rz,uint64_t epoch=7){
    Height_Ticket t{epoch,1,{},rx*256-256,rz*256-256,4,193,193,-256,511};
    Height_Result r{t,std::vector<int32_t>(193*193)};
    for(int z=0;z<t.height;++z)for(int x=0;x<t.width;++x)r.heights[z*t.width+x]=value(t.x+x*4,t.z+z*4);
    return r;
}
int main(){
    const auto sample=[](int x,int z,int step,std::span<double> out){
        for(size_t i=0;i<out.size();++i)out[i]=value(x+int(i)*step,z);return true;};
    std::array<std::shared_ptr<const Height_Result>,4> p{std::make_shared<Height_Result>(make(-3,2))};
    auto r=make(-2,2);Height_Proof_Stats s{};
    assert(verifyHeightCandidate(r,p,sample,s)&&s.reused==129*193&&s.recomputed==64*193);
    std::cout<<"adjacent reuse="<<s.reused<<" computed="<<s.recomputed<<'\n';
    auto err=r;err.heights[0]++;s={};assert(!verifyHeightCandidate(err,p,sample,s));
    err=r;err.heights[192]++;s={};assert(!verifyHeightCandidate(err,p,sample,s));
    s={};r.request.worldEpoch++;assert(verifyHeightCandidate(r,p,sample,s)&&s.reused==0&&s.recomputed==193*193);
    r=make(-2,2);p[1]=std::make_shared<Height_Result>(make(-1,2));s={};
    assert(verifyHeightCandidate(r,p,sample,s)&&s.reused==193*193&&s.recomputed==0);
    p[1]=std::make_shared<Height_Result>(make(-2,3));s={};
    assert(verifyHeightCandidate(r,p,sample,s)&&s.reused==193*193-64*64&&s.recomputed==64*64);
    std::cout<<"overlapping sources union exact, bad data rejected and epoch mismatch recomputed\n";
}
