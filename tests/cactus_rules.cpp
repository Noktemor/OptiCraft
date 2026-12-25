#include "world/crafting/Cactus_Rules.h"
#include <cassert>
int main(){
 using namespace Cactus_Rules;const glm::ivec3 p{0,64,0},up{0,1,0},side{1,0,0};
 auto solid=[](B b){return b==B::Stone||b==B::Cactus;};
 auto test=[&](B soil,std::optional<B> adjacent){
   return support(p,[&](glm::ivec3 q)->std::optional<B>{if(q==p-up)return soil;if(q==p+side)return adjacent;return B::Air;},solid);
 };
 for(auto b:{B::Sand,B::Red_Sand,B::Cactus})assert(test(b,B::Air)==Support::Valid);
 assert(test(B::Dirt,B::Air)==Support::Invalid);
 assert(test(B::Sand,B::Stone)==Support::Invalid);
 assert(test(B::Sand,B::Cactus)==Support::Invalid);
 assert(test(B::Sand,B::Lava)==Support::Invalid);
 assert(test(B::Sand,std::nullopt)==Support::Unknown);
 assert(Reed_Rules::height(p,[](glm::ivec3)->std::optional<B>{return B::Cactus;},B::Cactus)==3);
}
