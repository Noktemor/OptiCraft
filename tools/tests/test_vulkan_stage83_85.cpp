#include "world/generation/Gpu_Owned_Column_Batch.h"
#include "rendering/vulkan/entities/ItemQuadIndexPlan.h"
#include <cassert>
#include <iostream>
class World_Generator {
public:
    Gpu_Owned_Worldgen_Input make(int y)const{
        Gpu_Owned_Worldgen_Input in;in.identity_={this,1,2,3,4,"test"};in.x_=7;in.y_=y;in.z_=-3;
        for(auto& c:in.columns_){c.surface_height=50;c.biome=4;c.padding=Gpu_Base_Region::enabled;}
        in.region_.reset(1,32,1);for(size_t i=0;i<Gpu_Base_Region::columns;++i)in.region_.profile(i,false,0,0,0,2,3);
        in.region_.cave(0,123,unsigned(y)&3u);assert(in.overlay_.prepare_certified_snapshot(0,{}));return in;
    }
    void change(Gpu_Owned_Worldgen_Input& in,int kind){switch(kind){case 0:++in.identity_.epoch;break;case 1:++in.region_.data[0];break;case 2:++in.columns_[7].biome;break;case 3:in.region_.data.pop_back();break;case 4:++in.z_;break;}}
};
struct V{float x,y,z,u,v,nx,ny,nz,light;};
int main(){
    World_Generator g;std::vector<Gpu_Owned_Worldgen_Input> inputs{g.make(3),g.make(-2),g.make(1)};
    auto b=Gpu_Owned_Column_Batch::build(inputs);assert(b&&b->ys==std::vector<int>({3,-2,1}));
    assert(b->region.data.size()==Gpu_Base_Region::words(3));
    for(size_t i=0;i<inputs.size();++i){assert(b->overlays[i].level==i);assert(std::equal(inputs[i].region().data.begin()+Gpu_Base_Region::cave_offset,inputs[i].region().data.end(),b->region.data.begin()+Gpu_Base_Region::cave_offset+i*Gpu_Base_Region::cave_words));}
    for(int k=0;k<5;++k){auto copy=inputs;g.change(copy[1],k);assert(!Gpu_Owned_Column_Batch::build(copy));}
    auto copy=inputs;copy.push_back(inputs[0]);assert(!Gpu_Owned_Column_Batch::build(copy));
    std::vector<Gpu_Certified_Base> cs{{7,2,7,1,-3},{7,0,7,3,-3}};
    auto routed=Gpu_Owned_Column_Certificates::route(*b,cs);assert(routed&&routed->levels[0]&&!routed->levels[1]&&routed->levels[2]);
    for(int k=0;k<5;++k){auto bad=cs;switch(k){case 0:bad[1].ticket=0;break;case 1:bad[1].ticket=8;break;case 2:bad[1]=bad[0];break;case 3:bad[1].y=99;break;case 4:bad[1].level=9;break;}assert(!Gpu_Owned_Column_Certificates::route(*b,bad));}
    using Plan=OptiCraft::Vulkan::ItemQuadIndexPlan<V>;Plan p;std::vector<V> v;
    for(int i=0;i<6000;++i){V a{float(i),0,0,0,0,0,1,0,.5f},c=a,d=a,e=a;c.x+=1;d.z+=1;e.y+=1;v.insert(v.end(),{a,c,d,a,d,e});}
    p.build(v);assert(p.compactedQuads==6000&&p.vertices.size()==24000&&p.indices.size()==36000&&p.savesBytes());
    for(size_t i=0;i<v.size();++i)assert(Plan::equal(v[i],p.vertices[p.indices[i]]));
    v[3].light=.25f;p.build(v);assert(p.compactedQuads==5999);for(size_t i=0;i<v.size();++i)assert(Plan::equal(v[i],p.vertices[p.indices[i]]));
    p.build(std::span<const V>(v.data(),3));assert(!p.savesBytes()&&p.compactedQuads==0);
    p.build({});assert(p.vertices.empty()&&p.indices.empty());
    std::cout<<"Stage83-85: batch identity, cave slice order, sparse certificates, 36000 exact vertex reconstructions PASS\n";
}
