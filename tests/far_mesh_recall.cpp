#include "rendering/vulkan/rendering/Far_Mesh_Recall.h"
#include "rendering/vulkan/entities/ItemImmutableVersionPool.h"
#include <cassert>
#include <iostream>
using namespace OptiCraft::Vulkan;
using namespace Chunk_Residency;
int main(){
 auto base=std::make_shared<Far_Horizon_Frame>();
 Far_Horizon_Frame a,b;a.refined=b.refined=true;a.coarseSource=b.coarseSource=base;
 a.requestedSamples=b.requestedSamples=96000;a.detailViewOctant=b.detailViewOctant=1;
 a.cells.resize(1);b.cells=a.cells;a.fineSamples={{10,1}};b.fineSamples=a.fineSamples;
 a.trees={{1,2,3,4,5}};b.trees=a.trees;a.entranceFloor={4};b.entranceFloor=a.entranceFloor;
 assert(far_mesh_recall_family(a,b)&&far_mesh_recall_equal(a,b));
 auto check=[&](auto alter){auto c=b;alter(c);assert(!far_mesh_recall_equal(a,c));};
 check([](auto& c){c.coarseSource=std::make_shared<Far_Horizon_Frame>();});
 check([](auto& c){++c.detailCenterX;});check([](auto& c){c.detailViewOctant=2;});
 check([](auto& c){c.requestedSamples=160000;});check([](auto& c){++c.cells[0].detailHeight[0];});
 check([](auto& c){++c.cells[0].detailMaterial[0];});check([](auto& c){++c.cells[0].fineOffset;});
 check([](auto& c){c.cells[0].shoreDetail=true;});check([](auto& c){++c.cells[0].firstTree;});
 check([](auto& c){++c.fineSamples[0].height;});check([](auto& c){++c.fineSamples[0].material;});
 check([](auto& c){++c.trees[0].variant;});check([](auto& c){++c.entranceFloor[0];});
 check([](auto& c){++c.entranceMaterial;});check([](auto& c){c.refinementHydrology=false;});
 auto c=b;c.reusedSamples=100;c.historyBytes=123;c.historyReusedSamples=56;assert(far_mesh_recall_equal(a,c));
 struct Version{uint64_t revision=UINT64_MAX;int value=0;};
 ItemImmutableVersionPool<Version,2> pool;
 auto one=pool.acquire([](const auto&){return true;});one->revision=1;one->value=11;pool.publish(0,one);one.reset();
 auto two=pool.acquire([](const auto&){return true;});two->revision=2;two->value=22;pool.publish(1,two);two.reset();
 assert(pool.activateRevision(1)&&pool.current()->value==11&&pool.bound(1)->value==22);
 pool.release(0);assert(pool.bindCurrent(0,1));
 auto three=pool.acquire([](const auto&){return true;});assert(three.get()!=pool.bound(0)&&three.get()!=pool.bound(1));three->revision=3;three->value=33;three.reset();
 assert(pool.activateRevision(2)&&pool.bound(0)->value==11);
 assert(!pool.activateRevision(999));pool.release(0);pool.trimIdleIf([](const auto& v){return v.revision==1||v.revision==3;});
 assert(!pool.findRevision(1)&&!pool.activateRevision(1)&&pool.current()->revision==2&&pool.bound(1)->value==22);
 std::cout<<"Recall exact input proof and immutable version fence/eviction PASS\n";
}
