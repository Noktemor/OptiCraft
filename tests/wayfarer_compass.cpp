#include "world/navigation/Wayfarer_Compass.h"
#include <cassert>
#include <limits>
using namespace Wayfarer_Compass;
int main(){
    assert(frame(true,0,-100,1,0)==0);
    assert(frame(true,100,0,1,0)==4);
    assert(frame(true,0,100,1,0)==8);
    assert(frame(true,-100,0,1,0)==12);
    assert(frame(true,0,-100,0,-1)==4);
    assert(frame(true,0,-100,-1,0)==8);
    assert(frame(true,0,-100,0,1)==12);
    assert(frame(true,-10,-100,1,0)==0);
    assert(frame(true,-25,-100,1,0)==15);
    assert(frame(true,25,-100,1,0)==1);
    assert(frame(false,25,-100,1,0)==idle_frame);
    assert(frame(true,0,0,1,0)==idle_frame);
    assert(frame(true,.49,0,1,0)==idle_frame);
    assert(frame(true,.5,0,1,0)==4);
    assert(frame(true,0,-100,0,0)==idle_frame);
    assert(frame(true,std::numeric_limits<double>::infinity(),10,1,0)==idle_frame);
    // Four cardinal wall faces, all eight item rotations and all 16
    // planar bearings. Rotating the frame cannot change the visible needle.
    constexpr double normals[4][2]={{0,1},{1,0},{0,-1},{-1,0}};
    for(const auto& n:normals)for(int bearing=0;bearing<16;++bearing){
        const double theta=bearing*2.0*std::numbers::pi/16;
        const double dx=100*(n[1]*std::sin(theta)-n[0]*std::cos(theta));
        const double dz=100*(-n[0]*std::sin(theta)-n[1]*std::cos(theta));
        for(uint8_t angle=0;angle<8;++angle){
            const int f=mounted_frame(true,dx,dz,n[0],n[1],angle);
            assert((f+16-2*angle)%16==bearing);
            assert(mounted_frame(false,dx,dz,n[0],n[1],angle)==idle_frame);
            assert(mounted_frame(true,0,0,n[0],n[1],angle)==idle_frame);
        }
    }
    for(int i=0;i<=frame_count;++i)assert(atlas_frames[i]&&*atlas_frames[i]);
}
