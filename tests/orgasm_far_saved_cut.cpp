#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/chunks/Orgasm_Far_Cut.h"
#include "world/chunks/Orgasm_Far_Empty_Mask.h"
#include <cassert>
#include <algorithm>
#include <iostream>
#include <random>
using namespace Chunk_Residency;
struct Grid{
    std::array<uint16_t,32768> ids{};
    uint16_t get(int x,int y,int z)const{return ids[(y*32+z)*32+x];}
    void set(int x,int y,int z,uint16_t v){ids[(y*32+z)*32+x]=v;}
    void unpack(uint16_t* out)const{std::copy(ids.begin(),ids.end(),out);}
};
static bool decode(const std::vector<uint32_t>& w,size_t base,int x,int y,int z,int vx,int vy,int vz){
    if(y<int(w[base])||y>int(w[base+1]))return false;
    const size_t start=base+2;
    uint32_t h=uint32_t(x)*0x9e3779b9u^uint32_t(y)*0x85ebca6bu^uint32_t(z)*0xc2b2ae35u;
    h^=h>>16;h*=0x7feb352du;h^=h>>15;
    uint32_t slot=h&63u;
    for(uint32_t p=0;p<64;++p,slot=(slot+1)&63u){
        size_t pos=start+slot*4;
        if(pos+3>=w.size()||!w[pos+3])return false;
        if(w[pos]==uint32_t(x)&&w[pos+1]==uint32_t(y)&&w[pos+2]==uint32_t(z)){
            auto tag=w[pos+3];if(tag==1)return true;
            uint32_t k=vz*32+vx;size_t at=start+256+(tag-2)*256+(k>>2);
            return at<w.size()&&uint32_t(vy)>=((w[at]>>((k&3)*8))&255u);
        }
    }
    return false;
}
int main(){
    Grid baseline;
    for(int y=0;y<=20;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)baseline.set(x,y,z,y==20?2:1);
    Grid actual=baseline;
    for(int y=11;y<=20;++y)for(int z=8;z<24;++z)for(int x=8;x<24;++x)actual.set(x,y,z,0);
    std::array<int,1024> h;h.fill(84);
    Visual_Record rec{-3,2,-5,1,2,3,4};
    Far_Saved_Cut cut;std::vector<Far_Saved_Face> faces;
    auto solid=[](uint16_t v,int){return v==1||v==2;};
    assert(extract_far_cut(actual,baseline,rec,h,solid,cut,faces,4096));
    size_t count=0,top=0,sides=0;
    for(int z=0;z<32;++z)for(int x=0;x<32;++x){
        bool selected=x>=8&&x<24&&z>=8&&z<24;
        assert(cut.top[z*32+x]==(selected?10:255));count+=selected;
    }
    // Each emitted face touches a real full cube on the solid side and
    // an air voxel on the outward side. Top faces have exact floor Y=11.
    for(const auto& f:faces){
        assert(f.material==1||f.material==2);
        if(f.normal==3){++top;assert(f.y==11&&f.Y==11);assert(actual.get(f.x,f.y-1,f.z)==f.material);continue;}
        ++sides;
        for(int y=f.y;y<f.Y;++y){
            int ax=f.x,az=f.z,bx=f.x,bz=f.z;
            if(f.normal==0){ax=f.x;bx=f.x-1;}
            else if(f.normal==1){ax=f.x-1;bx=f.x;}
            else if(f.normal==4){az=f.z;bz=f.z-1;}
            else if(f.normal==5){az=f.z-1;bz=f.z;}
            else assert(false);
            assert(actual.get(ax,y,az)==f.material&&actual.get(bx,y,bz)==0);
        }
    }
    assert(count==256&&top==256&&sides==128);
    Far_Saved_Cut second=cut;second.x=4;second.y=-3;second.z=-7;second.top.fill(255);second.top[31*32+31]=7;
    std::vector<const Far_Saved_Cut*> cuts{&cut,&second};
    std::vector<Far_Saved_Empty> empties{{-4,8,12}};
    size_t checks=0;
    for(bool section:{false,true}){
        const uint32_t side=5,cells=25,base=(section?5:4)+(cells+31)/32+(section?cells*2:0);
        std::vector<uint32_t> words(base,0);assert(append_far_cut_mask(words,empties,cuts,section));
        assert(words[0]==(section?farCutSections:farCutMask));
        for(int z=0;z<32;++z)for(int x=0;x<32;++x)for(int y=0;y<32;++y){
            assert(decode(words,base,cut.x,cut.y,cut.z,x,y,z)==(cut.top[z*32+x]<=y));++checks;
            assert(decode(words,base,second.x,second.y,second.z,x,y,z)==(second.top[z*32+x]<=y));++checks;
            assert(!decode(words,base,cut.x+1,cut.y,cut.z,x,y,z));++checks;
            assert(decode(words,base,-4,8,12,x,y,z));++checks;
        }
    }
    actual.set(8,15,8,3); // water in one column rejects entire 2x2
    assert(extract_far_cut(actual,baseline,rec,h,solid,cut,faces,4096));
    assert(cut.top[8*32+8]==255&&cut.top[9*32+9]==255&&cut.top[10*32+8]==10);
    assert(!extract_far_cut(actual,baseline,rec,h,solid,cut,faces,5));
    std::cout<<"cut exact "<<count<<" floor columns "<<top<<" top faces "<<sides<<" wall runs "<<checks<<" mask queries\n";
}
