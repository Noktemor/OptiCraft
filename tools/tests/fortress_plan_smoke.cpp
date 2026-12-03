#include "world/structures/Fortress_Layout.h"
#include "world/structures/Fortress_Regions.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>
int main(){
 for(uint32_t seed=0;seed<128;++seed){
  for(bool ruined:{false,true}){
   auto a=make_fortress_layout(seed,ruined);
   auto b=make_fortress_layout(seed,ruined);
   assert(a.blocks.size()==b.blocks.size() && !a.blocks.empty());
   assert(a.chests.size()==4 && a.secret_chests.size()==1);
   assert(a.tile_offsets.front()==0 && a.tile_offsets.back()==a.blocks.size());
   for(size_t i=1;i<a.tile_offsets.size();++i)assert(a.tile_offsets[i]>=a.tile_offsets[i-1]);
   for(size_t i=0;i<a.blocks.size();++i){auto x=a.blocks[i],y=b.blocks[i];assert(x.x==y.x&&x.y==y.y&&x.z==y.z&&x.type==y.type);assert(x.x>=0&&x.x<65&&x.y>=0&&x.y<37&&x.z>=0&&x.z<65);}
   for(auto c:a.chests){bool found=false;for(auto v:a.blocks)if(v.x==c.x&&v.y==c.y&&v.z==c.z&&v.type==Block_Types::Chest){found=true;break;}assert(found);}
  }
 }
 for(int rx=-20;rx<=20;++rx)for(int rz=-20;rz<=20;++rz){auto c=Fortress_Regions::centre(42,rx,rz);assert(Fortress_Regions::floor_div(c.first,Fortress_Regions::cell_size)==rx);assert(Fortress_Regions::floor_div(c.second,Fortress_Regions::cell_size)==rz);}
 std::cout<<"fortress layouts 256 + regions 1681 PASS\n";
}
