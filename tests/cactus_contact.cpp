#include "entities/effects/Environment_Damage.h"
#include <cassert>
int main(){
 using namespace Environment_Damage;using B=Block_Types;using V=glm::vec3;
 auto read=[](int x,int y,int z)->std::optional<B>{if(x==0&&y==0&&z==0)return B::Cactus;if(x==9)return {};return B::Air;};
 assert(cactus_box(V(1.001f,0,.2f),V(1.6f,1.8f,.8f),read)==1);
 assert(cactus_box(V(.2f,1.001f,.2f),V(.8f,2.8f,.8f),read)==1);
 assert(cactus_box(V(1.01f,0,.2f),V(1.6f,1.8f,.8f),read)==0);
 assert(cactus_box(V(-.6f,0,.2f),V(-.001f,1.8f,.8f),read)==1);
 assert(cactus_box(V(9,0,0),V(9.5f,1,1),read)==0);
 assert(cactus_box(V(0),V(0),read)==0);
 assert(heat(B::Cactus)==0);
 assert(contact_box(V(.2f),V(.8f),false,read)==0);
}
