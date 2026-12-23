#include "rendering/vulkan/rendering/Far_Terrace_Cover.h"
#include <cassert>
#include <iostream>
int main(){
    assert(!far_terrace_ground_cover(true,false,false,1,1));
    assert(!far_terrace_ground_cover(true,false,false,2,1));
    assert(far_terrace_ground_cover(true,false,false,4,2));
    assert(far_terrace_ground_cover(true,false,false,8,4));
    assert(far_terrace_ground_cover(true,false,false,16,8));
    assert(far_terrace_ground_cover(true,false,false,32,16));
    assert(!far_terrace_ground_cover(true,false,false,8,8));
    assert(!far_terrace_ground_cover(true,false,false,128,25));
    assert(!far_terrace_ground_cover(false,false,false,8,2));
    assert(!far_terrace_ground_cover(true,true,false,8,2));
    assert(!far_terrace_ground_cover(true,false,true,8,2));
    assert(!far_terrace_ground_cover(true,false,false,8,0));
    std::cout<<"PASS macro slope cover, near/steep/water/cave exclusions\n";
}
