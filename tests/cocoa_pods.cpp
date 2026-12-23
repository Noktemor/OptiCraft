#include "world/crafting/Cocoa_Pods.h"
#include "world/blocks/Block_Shapes.h"
#include <cassert>
Block_Registry::Block_Registry()=default;
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types)const{static Block_Properties p;return p;}
int main(){
 using namespace Cocoa_Pods;
 const glm::ivec3 log{-32,6,33};
 for(unsigned d=0;d<4;++d){
    assert(direction(directions[d])==int(d));
    float height=0.f;
    for(int stage=0;stage<=mature_age;++stage){
       auto type=block(stage,d);
       assert(pod(type)&&age(type)==stage&&facing(type)==d&&support(log+directions[d],type)==log);
       assert(beans(type)==(stage==mature_age?3:1));
       Shape_Box boxes[16];
       const auto shape=static_cast<Block_Shape>(int(Block_Shape::CocoaFirst)+stage*4+d);
       assert(shape_boxes(shape,0,boxes)==1);
       const float next=boxes[0].hi.y-boxes[0].lo.y;
       assert(next>height);height=next;
       const auto& b=boxes[0];
       assert((d==0&&b.hi.z==1.f)||(d==1&&b.lo.x==0.f)||(d==2&&b.lo.z==0.f)||(d==3&&b.hi.x==1.f));
    }
 }
 assert(direction({0,1,0})==-1&&direction({0,-1,0})==-1&&beans(B::Jungle_Log)==0);
}
