#include "rendering/vulkan/entities/EntityBatchPlan.h"
#include <cassert>
#include <iostream>
using namespace OptiCraft::Vulkan;
int main(){
 float m[16]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};auto f=GpuFrustum::fromVulkanViewProjection(m);
 EntityWorldBounds in{{-.2f,-.2f,.1f},{.2f,.2f,.9f}},out{{2,0,0},{3,.5f,1}},near{{0,0,-1},{.1f,.1f,-.5f}},edge{{1,0,0},{2,1,1}};
 assert(entityVisible(f,in)&&!entityVisible(f,out)&&!entityVisible(f,near)&&entityVisible(f,edge));
 EntityPose pose{};std::copy_n(m,16,pose.model.begin());
 auto local=in;assert(entityVisible(f,animatedEntityBounds(local,pose)));
 pose.model[12]=4.f;assert(!entityVisible(f,animatedEntityBounds(local,pose)));
 pose.options[0]=1;std::copy_n(m,16,pose.bones[0].begin());pose.bones[0][12]=-4.f;
 assert(entityVisible(f,animatedEntityBounds(local,pose))); // animated limb returns to frustum
 pose.bones[0][3]=1.f;assert(entityVisible(f,animatedEntityBounds(local,pose))); // invalid affine fails open
 pose.options[0]=0;pose.model[0]=-2;auto flipped=animatedEntityBounds(local,pose);
 assert(flipped.min[0]<3.6f&&flipped.max[0]>4.4f);
 auto invalid=out;invalid.min[0]=NAN;assert(entityVisible(f,invalid));invalid=out;invalid.max[0]=1;assert(entityVisible(f,invalid));
 auto bad=f;bad.planes[5][0]=NAN;assert(entityVisible(bad,out));
 auto a=std::make_shared<EntityAsset>();a->vertices.resize(3);a->indices={0,1,2,0,1,2};a->textures.resize(1);
 a->primitives={{0,3,0,"body"},{3,3,0,"hand"},{6,3,0,"bad"},{0,3,1,"bad texture"},{0,0,0,"empty"}};
 auto b=std::make_shared<EntityAsset>(*a);b->primitives={{0,3,0,"body"}};
 std::vector<EntityDraw> d(8);d[0].asset=a;d[1].asset=b;d[2].asset=a;d[3].asset=a;d[3].hiddenMaterial="hand";d[4].asset=a;d[5].asset=a;d[5].hiddenMaterial="hand";d[6].asset=b;d[6].hiddenMaterial="body";
 for(size_t i=0;i<d.size();++i)d[i].pose.options[1]=float(i);
 std::vector<EntityWorldBounds> bounds(d.size(),in);bounds[4]=out;auto p=EntityBatchPlan::build(d,&f,bounds);
 assert(p.culled==1&&p.invalid==1&&p.runs.size()==3&&p.poses.size()==5);
 assert(p.runs[0].asset==a&&p.runs[0].firstInstance==0&&p.runs[0].instanceCount==2&&p.runs[0].primitives==std::vector<uint32_t>({0,1}));
 assert(p.runs[1].asset==b&&p.runs[1].firstInstance==2&&p.runs[1].instanceCount==1);
 assert(p.runs[2].firstInstance==3&&p.runs[2].instanceCount==2&&p.runs[2].primitives==std::vector<uint32_t>({0}));
 const float want[]{0,2,1,3,5};for(size_t i=0;i<5;++i)assert(p.poses[i].options[1]==want[i]);
 auto all=EntityBatchPlan::build(d);assert(all.culled==0&&all.poses.size()==6);
 try{EntityBatchPlan::build(d,&f,std::span(bounds).first(1));assert(false);}catch(const std::invalid_argument&){}
 std::vector<EntityDraw> herd(1000,d[0]);auto h=EntityBatchPlan::build(herd);
 assert(h.runs.size()==1&&h.runs[0].instanceCount==1000&&h.runs[0].primitives.size()==2&&h.poses.size()==1000);
 std::cout<<"Stage78/79: conservative AABB and asset/material instancing PASS\n";
}
