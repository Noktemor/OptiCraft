#include "world/chunks/Orgasm_Far_Tree.h"
#include <set>
#include <random>
#include <iostream>
#include <cassert>
using P=std::array<int,3>;using F=Chunk_Residency::Far_Tree_Face;
using Key=std::array<int,4>;
void verify(const std::vector<P>& leaves,int step){
    auto min=leaves[0],max=min;
    for(auto& p:leaves)for(int a=0;a<3;++a){min[a]=std::min(min[a],p[a]);max[a]=std::max(max[a],p[a]);}
    std::set<P> voxels;
    for(auto p:leaves){
      for(int a=0;a<3;++a)p[a]=min[a]+(p[a]-min[a])/step*step;
      for(int z=p[2];z<std::min(p[2]+step,max[2]+1);++z)
      for(int y=p[1];y<std::min(p[1]+step,max[1]+1);++y)
      for(int x=p[0];x<std::min(p[0]+step,max[0]+1);++x)voxels.insert({x,y,z});
    }
    std::set<Key> expected,actual;
    for(auto p:voxels)for(int a=0;a<3;++a)for(int sign:{-1,1}){
      auto q=p;q[a]+=sign;if(voxels.count(q))continue;
      q=p;q[a]+=sign>0;
      expected.insert({q[0],q[1],q[2],sign*(a+1)});
    }
    auto faces=Chunk_Residency::far_tree_crown_shell(leaves,step,10000);
    for(auto f:faces){
      int a=std::abs(f.direction)-1,u=(a+1)%3,v=(a+2)%3;
      assert(f.lo[a]==f.hi[a]&&f.lo[u]<f.hi[u]&&f.lo[v]<f.hi[v]);
      P p=f.lo;
      for(p[u]=f.lo[u];p[u]<f.hi[u];++p[u])for(p[v]=f.lo[v];p[v]<f.hi[v];++p[v])
       assert(actual.insert({p[0],p[1],p[2],f.direction}).second);
    }
    assert(actual==expected);
    if(faces.size()>64)assert(Chunk_Residency::far_tree_crown_shell(leaves,step,64).empty());
}
int main(){
 std::mt19937 r(4321);
 for(int i=0;i<500;++i){
  std::vector<P> leaves;
  for(int j=0;j<30+int(r()%200);++j)leaves.push_back({int(r()%21)-10,int(r()%17)-4,int(r()%21)-10});
  for(int step:{2,3})verify(leaves,step);
 }
 assert(Chunk_Residency::far_tree_shape_distance(24,4,true)==4);
 assert(Chunk_Residency::far_tree_shape_distance(24,4,false)==24);
 assert(Chunk_Residency::far_tree_shape_distance(4,24,true)==24);
 assert(Chunk_Residency::far_tree_crown_shell({},2).empty());
 std::cout<<"1000 greedy occupancy shells exact, cap and recenter PASS\n";
}
