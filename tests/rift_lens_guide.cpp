#include "world/portals/Rift_Lens_Guide.h"
#include <cassert>
#include <iostream>
#include <limits>
#include <string_view>

int main(){
 using namespace Rift_Lens_Guide;
 using V=glm::ivec3;
 using P=glm::vec3;
 const auto view=P{.5f,64.f,.5f};
 const char* keys[]{"n","ne","e","se","s","sw","w","nw"};
 const V markers[]{{0,64,-20},{10,64,-10},{20,64,0},{10,64,10},
                   {0,64,20},{-10,64,10},{-20,64,0},{-10,64,-10}};
 for(unsigned i=0;i<8;++i){
     const auto reading=read(view,markers[i]);
     assert(std::string_view(reading.key).substr(10)==keys[i]);
     assert(!reading.nearby&&reading.distance==(i%2?14:20));
 }
 assert(std::string_view(read(view,{6,64,0}).key)=="rift.lens.arrival");
 assert(std::string_view(read(view,{0,84,0}).key)=="rift.lens.above");
 assert(std::string_view(read(view,{0,44,0}).key)=="rift.lens.below");
 assert(std::string_view(read({std::numeric_limits<float>::infinity(),0,0},{0,0,0}).key)=="rift.lens.no_signal");
 std::cout<<"Rift lens guide PASS: eight bearings, rounded range and reachable surface entrance readings\n";
}
