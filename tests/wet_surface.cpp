
#include "rendering/weather/Wet_Surface.h"
#include <cassert>
#include <cmath>
#include <iostream>

int main(){
    Wet_Surface::Capture capture;
    Wet_Surface::Frame frame;
    int samples=0;
    bool extraRoof=false;
    auto query=[&](int x,int z,int,int)->std::optional<Rain_Visual::Floor>{
        ++samples;
        if(z==2)return std::nullopt; // unloaded/unknown
        if(x==4||(x==0&&extraRoof))return Rain_Visual::Floor{69,true};
        if(x==3)return Rain_Visual::Floor{68,false}; // liquid or partial
        return Rain_Visual::Floor{64,true};
    };
    auto tick=[&](uint64_t t,bool rain,glm::vec3 eye=glm::vec3(.5f,66.f,.5f),uint64_t world=1){
        samples=0;capture.update(true,rain,eye,world,t,query,frame);
        assert(samples<=Wet_Surface::scans_per_tick);
    };
    auto at=[&](int x,int z){return frame.tops[(x-frame.params[0])+Wet_Surface::side*(z-frame.params[1])];};
    auto height=[](int v){return (v>>8)-Wet_Surface::encoded_height_bias;};
    tick(0,false);assert(frame.params[2]==0&&samples==0);
    tick(1,false);assert(frame.params[2]==0&&samples==0);
    tick(2,true);assert(frame.params[2]>0&&frame.params[2]<32&&height(at(0,0))==64&&(at(0,0)&255)==0);
    const int first=frame.params[2];
    tick(2,true);assert(frame.params[2]==first&&samples==0);
    for(uint64_t i=3;i<=65;++i)tick(i,true);
    assert(frame.params[2]==1024&&height(at(0,0))==64&&(at(0,0)&255)==255);
    assert(height(at(4,0))==69&&at(3,0)==0&&at(0,2)==0);
    tick(66,true,{1.5f,68.5f,1.5f});
    assert(height(at(0,0))==64&&(at(0,0)&255)==255);
    extraRoof=true;
    for(uint64_t i=67;i<=111;++i)tick(i,true);
    assert(height(at(0,0))==69);
    tick(112,false);assert(frame.params[2]>1000&&frame.params[2]<1024);
    for(uint64_t i=113;i<=332;++i)tick(i,false);
    assert(frame.params[2]>=490&&frame.params[2]<=530);
    for(uint64_t i=333;i<=560;++i)tick(i,false);
    assert(frame.params[2]==0);
    // A new world resets residual moisture; a future wetting cannot reuse old roofs.
    tick(561,true);assert(frame.params[2]>0);
    tick(562,true,{0.f,66.f,0.f},2);assert(frame.params[2]==0);
    std::cout<<"PASS strictly bounded roof sampling; top match, unknown/partial dry, cache motion, roof refresh, easing in/out, world reset.\n";
}

