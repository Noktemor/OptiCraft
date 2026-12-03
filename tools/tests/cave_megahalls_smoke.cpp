// FP32 deep cavern layout: giant rooms, deterministic replay and cross-region joins.
// Deliberately operates on the production stamp producer, not a simplified model.
#include "world/generation/Cave_Network.h"
#include "world/generation/Cave_Stamps_FP32.h"
#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

static bool same(const Gpu_Cave_Dispatch::Stamp& a,const Gpu_Cave_Dispatch::Stamp& b){
    return std::memcmp(&a,&b,sizeof(a))==0;
}
static bool generated_by(const Gpu_Cave_Dispatch::Stamp& s,float x,float z,float r,float y){
    return s.x==x && s.z==z && s.rxz==r && s.y==y;
}
int main(){
    std::size_t inspected=0,giant=0,mega=0,joins=0,repeat=0,negative=0;
    size_t seamPairs=0;
    bool borderOverlap=false;
    for(uint32_t seed: {1u,42u,4202026u,12345u}){
        Cave_Network net(seed,[](int,int){return 92;},63);
        Gpu_Noise_Tables tables{};
        assert(net.export_gpu_noise_tables(tables));
        std::vector<Gpu_Cave_Dispatch::Stamp> leftEdge,rightEdge;
        for(auto [rx,rz]: std::vector<std::pair<int,int>>{{0,0},{256,0},{-256,0},{-256,-256}}){
            auto height=[](int,int){return 92;};
            Worldgen_FP32::CaveStamps a(tables,height,rx,rz,256);
            Worldgen_FP32::CaveStamps b(tables,height,rx,rz,256);
            a.generate(seed); b.generate(seed);
            assert(a.stamps.size()==b.stamps.size());
            assert(a.stamps.size()<Gpu_Cave_Dispatch::max_stamps);
            for(size_t i=0;i<a.stamps.size();++i)assert(same(a.stamps[i],b.stamps[i]));
            repeat++;
            if(rz==0 && rx==0)leftEdge=a.stamps;
            if(rz==0 && rx==256)rightEdge=a.stamps;
            if(rx<0||rz<0)++negative;
            for(const auto& s:a.stamps){
                ++inspected;
                if(s.type!=Gpu_Cave_Dispatch::Sealed || s.rxz<80.f || s.ry<26.f)continue;
                ++giant;
                if(s.rxz>=100.f)++mega;
                assert(s.y-s.ry>=Cave_Network::kSealedMinY);
                assert(s.y+s.ry<=Cave_Network::kSealedMaxY);
                // Generated giant always has both its carved deep neck and
                // its ordinary-network connector at precisely the same X/Z.
                bool deep=false,shallow=false;
                for(const auto& q:a.stamps){
                    deep|=generated_by(q,s.x,s.z,12.f,-72.f)&&q.type==Gpu_Cave_Dispatch::Sealed;
                    shallow|=generated_by(q,s.x,s.z,10.f,-56.f)&&q.type==Gpu_Cave_Dispatch::Network;
                }
                // Off-region giant lobes can cross this tile while their narrow
                // access neck is completely outside it. Assert the connector
                // only when its center is inside this region's footprint.
                if(s.x>=float(rx) && s.x<float(rx+256) &&
                   s.z>=float(rz) && s.z<float(rz+256)){
                    assert(deep && shallow);
                    ++joins;
                }
                if(rx==0 && s.x+s.rxz>=255.f && s.x-s.rxz<=256.f &&
                   s.z+s.rxz>=0.f && s.z-s.rxz<=255.f)borderOverlap=true;
            }
        }
        for(const auto& s:leftEdge){
            const float reach=s.rxz*(s.type>=2u?1.10f:1.f);
            if(s.x+reach<256.f || s.x-reach>255.f ||
               s.z+reach<0.f || s.z-reach>255.f)continue;
            bool matched=false;
            for(const auto& t:rightEdge)if(same(s,t)){matched=true;break;}
            assert(matched);
            ++seamPairs;
        }
    }
    assert(seamPairs>0);
    assert(giant>=2 && mega>=1 && joins>0);
    assert(repeat==16 && negative==8);
    std::cout<<"Cave megahalls: "<<inspected<<" stamps, "<<giant
             <<" giant main halls, "<<mega<<" >=200-block spans, "
             <<joins<<" vertical connector pairs, "<<repeat
             <<" deterministic regions ("<<negative<<" negative), seam candidate="
             <<borderOverlap<<", seam stamps="<<seamPairs<<" PASS\n";
}
