#include "world/logic/Copper_Wire_Visual.h"
#include "world/blocks/Copper_Wire_Shape.h"
#include "rendering/vulkan/entities/ItemQuadIndexPlan.h"
#include <cassert>
#include <cmath>
#include <cstdio>

struct Vertex {float x,y,z,u,v,nx,ny,nz,light;};
static glm::vec3 position(const Vertex& v){return {v.x,v.y,v.z};}
int main(){
    unsigned cases=0;
    std::vector<Vertex> vertices;
    OptiCraft::Vulkan::ItemQuadIndexPlan<Vertex> compact;
    const glm::ivec3 cell(-31,13,32);
    // Все 256 индексов формы и 16 уровней сигнала, включая четыре одновременных подъёма.
    for(unsigned encoded=0;encoded<256;++encoded)for(int level=0;level<=15;++level){
        const auto meta=static_cast<uint8_t>(encoded);
        const auto state=Copper_Wire_Shape::decode(meta);
        Shape_Box boxes[16];const int count=shape_boxes(Block_Shape::Wire,meta,boxes);
        assert(count<=Copper_Wire_Visual::max_boxes);
        vertices.clear();Copper_Wire_Visual::append(vertices,cell,meta,level);
        assert(vertices.size()==size_t(level?count*6:0));
        const unsigned mount=state.mount;
        for(size_t i=0;i<vertices.size();++i){
            const auto& v=vertices[i];const auto local=position(v)-glm::vec3(cell);
            const auto& box=boxes[i/6];
            int axis=mount==0?1:mount<=2?0:2;
            bool positive=mount==0||mount==2||mount==4;
            if(mount==0 && box.hi.y-box.lo.y>0.5f){
                if(box.lo.z==0.f){axis=2;positive=true;}
                else if(box.hi.x==1.f){axis=0;positive=false;}
                else if(box.hi.z==1.f){axis=2;positive=false;}
                else {axis=0;positive=true;}
            }
            const float face=positive?box.hi[axis]+Copper_Wire_Visual::offset:box.lo[axis]-Copper_Wire_Visual::offset;
            assert(std::abs(local[axis]-face)<1e-5f);
            for(int j=0;j<3;++j)if(j!=axis)assert(local[j]>=box.lo[j]-1e-5f&&local[j]<=box.hi[j]+1e-5f);
            assert(v.light==-level);
        }
        for(size_t i=0;i<vertices.size();i+=3){
            auto a=position(vertices[i]),b=position(vertices[i+1]),c=position(vertices[i+2]);
            const auto& v=vertices[i];assert(glm::dot(glm::cross(b-a,c-a),glm::vec3(v.nx,v.ny,v.nz))>0.f);
        }
        compact.build(vertices);assert(compact.compactedQuads==vertices.size()/6);
        for(size_t i=0;i<vertices.size();++i)assert(compact.equal(vertices[i],compact.vertices[compact.indices[i]]));
        ++cases;
    }
    // Кодер должен взаимно однозначно покрывать все допустимые напольные и настенные формы.
    for(unsigned rises=0;rises<16;++rises)for(unsigned arms=0;arms<16;++arms){
        const auto packed=Copper_Wire_Shape::encode_floor(arms,rises);
        const auto state=Copper_Wire_Shape::decode(packed);
        assert(state.mount==0);
        assert(state.rises==rises);
        assert(state.arms==(arms|rises));
    }
    for(unsigned mount=1;mount<=4;++mount)for(unsigned arms=0;arms<16;++arms)for(bool bridge:{false,true}){
        const auto packed=Copper_Wire_Shape::encode_wall(mount,arms,bridge);
        const auto state=Copper_Wire_Shape::decode(packed);
        assert(state.mount==mount&&state.arms==arms&&state.floor_bridge==bridge);
    }
    vertices.clear();Copper_Wire_Visual::append(vertices,cell,0,-1);
    Copper_Wire_Visual::append(vertices,cell,0,16);assert(vertices.empty());
    printf("wire material: %u shape/level cases, winding and indexed item batch OK\n",cases);
}
