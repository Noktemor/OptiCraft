#include "world/crafting/Reed_Rules.h"
#include <cassert>
int main(){
 using namespace Reed_Rules;const glm::ivec3 p{0,64,0};auto support_read=[&](glm::ivec3 q)->std::optional<B>{
   if(q==p-glm::ivec3(0,1,0))return B::Sand;
   if(q==p+glm::ivec3(1,-1,0))return B::Water;
   return B::Air;
 };
 assert(support(p,support_read)==Support::Valid);
 assert(support(p,[&](glm::ivec3 q)->std::optional<B>{return q==p-glm::ivec3(0,1,0)?B::Stone:B::Water;})==Support::Invalid);
 assert(support(p,[&](glm::ivec3 q)->std::optional<B>{return q==p-glm::ivec3(0,1,0)?std::optional<B>(B::Dirt):std::nullopt;})==Support::Unknown);
 assert(support(p,[&](glm::ivec3 q)->std::optional<B>{return q==p-glm::ivec3(0,1,0)?B::Grass:B::Air;})==Support::Invalid);
 assert(support(p,[&](glm::ivec3 q)->std::optional<B>{return q==p-glm::ivec3(0,1,0)?B::Reed:B::Air;})==Support::Valid);
 for(auto ground:{Soil_Blocks::coarse_dirt,Soil_Blocks::podzol}){
  assert(soil(ground));
  for(auto adjacent:{B::Water,B::Air}){
   auto read=[&](glm::ivec3 q)->std::optional<B>{return q==p-glm::ivec3(0,1,0)?ground:q==p+glm::ivec3(1,-1,0)?adjacent:B::Air;};
   assert(support(p,read)==(adjacent==B::Water?Support::Valid:Support::Invalid));
  }
 }
 assert(height(p,[&](glm::ivec3)->std::optional<B>{return B::Reed;})==3);
 assert(height(p,[&](glm::ivec3)->std::optional<B>{return B::Sand;})==1);
 assert(!height(p,[&](glm::ivec3)->std::optional<B>{return {};}));
}
