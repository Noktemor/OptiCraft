#include "world/structures/Dry_Cistern.h"
#include "world/structures/Temple_Layout.h"
#include "world/blocks/Door_Profile.h"
#include <cassert>
#include <queue>
#include <set>
#include <tuple>
#include <map>
#include <iostream>
namespace D=Dry_Cistern;
using B=Block_Types;
using Cell=std::tuple<int,int,int>;
int main(){
for(unsigned seed:{0u,1u,95u,4001u}){
 auto l=make_temple_layout(seed,false,Temple_Kind::DryCistern);
 auto l2=make_temple_layout(seed,false,Temple_Kind::DryCistern);
 assert(l.tile_offsets==l2.tile_offsets&&l.blocks.size()==l2.blocks.size());
 std::map<Cell,std::pair<B,uint8_t>> grid;
 for(unsigned t=0;t<16;++t)for(unsigned i=l.tile_offsets[t];i<l.tile_offsets[t+1];++i){
  const auto& b=l.blocks[i];const auto& b2=l2.blocks[i];
  assert(std::tie(b.x,b.y,b.z,b.type,b.meta)==std::tie(b2.x,b2.y,b2.z,b2.type,b2.meta));
  assert(b.x>=D::min_x&&b.x<=D::max_x&&b.z>=D::min_z&&b.z<=D::max_z&&b.y>=D::min_y&&b.y<=D::max_y);
  assert((b.x/16)+(b.z/16)*4==int(t)&&grid.emplace(Cell{b.x,b.y,b.z},std::pair{b.type,b.meta}).second);
 }
 const auto at=[&](int x,int y,int z){
  auto it=grid.find({x,y,z});return it==grid.end()?std::pair{B::Stone,uint8_t(0)}:it->second;
 };
 assert(l.chests.size()==2&&l.secret_chests.size()==1);
 auto [gx,gy,gz]=D::door;
 auto [lx,ly,lz]=D::lever;
 auto down=at(gx,gy,gz),up=at(gx,gy+1,gz);
 assert(down.first==D::metal_door&&up.first==D::metal_door&&Door_Profile::matching_half(down.second,up.second));
 assert(at(lx,ly,lz).first==B::Lever&&at(lx,ly,lz).second==0&&at(lx,ly-1,lz).first!=B::Air);
 for(bool open:{false,true}){
  const auto air=[&](int x,int y,int z){
   auto b=at(x,y,z).first;return b==B::Air||b==B::Torch||(open&&b==D::metal_door);
  };
  constexpr int dirs[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
  std::set<Cell> seen;std::queue<Cell> queue;
  const auto visit=[&](int x,int y,int z){
   if(air(x,y,z)&&air(x,y+1,z)&&!air(x,y-1,z)&&seen.emplace(x,y,z).second)queue.emplace(x,y,z);
  };
  visit(D::entrance.x,D::entrance.y,D::entrance.z);
  while(!queue.empty()){
   auto [x,y,z]=queue.front();queue.pop();
   for(const auto& d:dirs)for(int rise=-1;rise<=1;++rise){
    if((rise<=0||air(x,y+2,z))&&(rise>=0||air(x+d[0],y+1,z+d[1])))
     visit(x+d[0],y+rise,z+d[1]);
   }
  }
  assert(seen.contains({D::lower_landing.x,D::lower_landing.y,D::lower_landing.z}));
  assert(seen.contains({lx,ly,lz+1}));
  for(const auto& chest:l.chests){
   assert(air(chest.x,chest.y+1,chest.z));
   bool near=false;for(const auto& d:dirs)near|=seen.contains({chest.x+d[0],chest.y,chest.z+d[1]});
   assert(near==(open||chest.y==D::supplies.y));
  }
 }
}
std::cout<<"PASS Dry Cistern: deterministic tiles, slope envelope, paired gate, closed vault isolated/open vault reachable\n";
}
