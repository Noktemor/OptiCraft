#include "world/chunks/Orgasm_Far_Voxel.h"
#include <bit>
#include <iostream>
#include <tuple>
#include <random>
using namespace Chunk_Residency;
struct Wall{int dir,a,b;uint32_t low;bool operator==(const Wall&)const=default;};
int main(){
 size_t cases=0,faces=0,oldQueries=0,newQueries=0;
 for(auto [cx,cz]:{std::pair{0,0},{-17,-79},{211,-301},{-199,144}}){
  auto height=[](int x,int z){return 45+int((uint32_t(x)*0x8d26b1u^uint32_t(z)*0x123abcdu)%190);};
  auto material=[](int x,int z){return uint16_t(1+((uint32_t(x)*197u+uint32_t(z)*53u)%7));};
  auto detail=[&](int x,int z,int){return std::pair{height(x,z),material(x,z)};};
  auto coarse=build_far_horizon(cx,cz,height,material,63,7,{},detail);
  auto refined=refine_far_surface(coarse,cx-3,cz+2,detail);
  for(const auto& f:{coarse,refined}){
   if(!f||f->coveredColumns!=250000)return 1;
   constexpr int side=far_horizon_side;
   const int ox=f->centerX-side/2,oz=f->centerZ-side/2;
   std::vector<int> owners(side*side,-1);
   for(size_t k=0;k<f->cells.size();++k){auto& c=f->cells[k];for(int z=c.z;z<c.z+c.d;++z)for(int x=c.x;x<c.x+c.w;++x){auto& dest=owners[(z-oz)*side+x-ox];if(dest!=-1)return 2;dest=k;}}
   auto owner=[&](int x,int z){x-=ox;z-=oz;return x<0||z<0||x>=side||z>=side?-1:owners[z*side+x];};
   Far_Voxel_Patch_Cache cache;cache.build(*f);
   std::vector<Wall> a,b;a.reserve(64);b.reserve(64);
   for(size_t k=0;k<f->cells.size();++k){
    auto grid=cache.grid(k);const int n=far_voxel_subdivisions(*f,f->cells[k]);
    for(int j=0;j<n;++j)for(int i=0;i<n;++i){
     a.clear();b.clear();
     auto alook=[&](int x,int z,Far_Voxel_Patch& p){++oldQueries;return cache.at(*f,owner,x,z,p);};
     auto blook=[&](int x,int z,Far_Voxel_Patch& p){++newQueries;return cache.at(*f,owner,x,z,p);};
     far_voxel_walls_lookup(grid[j*n+i],alook,[&](int d,int a0,int b0,float l){a.push_back({d,a0,b0,std::bit_cast<uint32_t>(l)});});
     far_voxel_grid_walls(grid,n,i,j,blook,[&](int d,int a0,int b0,float l){b.push_back({d,a0,b0,std::bit_cast<uint32_t>(l)});});
     if(a!=b){std::cerr<<"mismatch "<<cx<<" "<<cz<<" "<<k<<" "<<i<<" "<<j<<"\n";return 3;}
     ++cases;faces+=a.size();
    }
   }
  }
 }
 std::cout<<"cases "<<cases<<" exact ordered walls "<<faces<<" global lookups "<<oldQueries<<" -> "<<newQueries<<"\n";
}
