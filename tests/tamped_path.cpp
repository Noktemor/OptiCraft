#include "world/blocks/Block_Shapes.h"
#include <cassert>
Block_Registry::Block_Registry()=default;
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types)const{static Block_Properties p;return p;}
int main(){
    Shape_Box boxes[16]{};
    for(unsigned meta=0;meta<256;++meta){
        assert(shape_boxes(Block_Shape::TampedPath,uint8_t(meta),boxes)==1);
        assert(boxes[0].lo==glm::vec3(0.f));
        assert(boxes[0].hi==glm::vec3(1.f,15.f/16.f,1.f));
    }
    assert(shape_has_precise_hitbox(Block_Shape::TampedPath));
    static_assert(static_cast<unsigned>(Block_Shape::TampedPath)<64);
}
