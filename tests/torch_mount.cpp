#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Torch_Flame.h"
#include <cassert>
#include <iostream>

Block_Registry::Block_Registry()=default;
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types)const{static Block_Properties p;return p;}

int main() {
    using namespace Torch_Mount;
    using B=Block_Types;
    for(bool copper:{false,true})for(unsigned meta=0;meta<(copper?6u:5u);++meta){
        const auto mount=support(uint8_t(meta),copper);
        const auto shape=copper?Block_Shape::CopperTorchPost:Block_Shape::TorchPost;
        Shape_Box boxes[16];
        const int n=shape_boxes(shape,uint8_t(meta),boxes);
        assert(n==(mount.y==0?6:2));
        const int axis=mount.x?0:mount.y?1:2;
        assert(mount[axis]>0?boxes[0].hi[axis]==1.f:boxes[0].lo[axis]==0.f);
        for(int i=0;i<n;++i)for(int j=0;j<3;++j){
            assert(boxes[i].lo[j]>=0.f&&boxes[i].hi[j]<=1.f&&boxes[i].lo[j]<boxes[i].hi[j]);
            assert(int(boxes[i].lo[j]*64)*1.f==boxes[i].lo[j]*64);
            assert(int(boxes[i].hi[j]*64)*1.f==boxes[i].hi[j]*64);
        }
        for(int i=1;i<n;++i){
            if(mount.y<=0)assert(boxes[i-1].hi.y==boxes[i].lo.y);
            else assert(boxes[i-1].lo.y==boxes[i].hi.y);
            for(int j:{0,2})
                assert(boxes[i-1].hi[j]>boxes[i].lo[j]&&boxes[i-1].lo[j]<boxes[i].hi[j]);
        }
        const auto fire=tip(uint8_t(meta),copper);
        assert(fire.x==(boxes[n-1].lo.x+boxes[n-1].hi.x)*.5f);
        assert(fire.z==(boxes[n-1].lo.z+boxes[n-1].hi.z)*.5f);
        assert(fire.y==boxes[n-1].hi.y);
        if(!copper)assert(placed(mount)==int(meta));
    }
    assert(support(0,false)==glm::ivec3(0,-1,0)); // old ordinary floor torches
    assert(support(3,true)==glm::ivec3(0,-1,0));
    assert(placed({0,1,0})<0&&placed({1,0,1})<0&&placed({0,0,0})<0);
    assert(Torch_Flame::active(B::Torch)&&Torch_Flame::active(B::Signal_Clamp));
    assert(!Torch_Flame::active(B::Signal_Clamp_Off)&&!Torch_Flame::active(B::Lava));
    std::cout<<"11 mount orientations: joint geometry, legacy metadata and flame anchor PASS\n";
}
