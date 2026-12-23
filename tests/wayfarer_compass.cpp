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
}
