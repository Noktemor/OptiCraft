// Verify the real layouts' final chest cells agree with their loot plans.
#include "world/structures/Dungeon_Layout.h"
#include "world/structures/Mine_Layout.h"
#include "world/structures/Temple_Layout.h"
#include "world/structures/Ocean_Layout.h"
#include "world/structures/Fortress_Layout.h"
#include "world/structures/Dungeon_Loot.h"
#include "world/structures/Mine_Loot.h"
#include "world/structures/Temple_Loot.h"
#include "world/structures/Ocean_Loot.h"
#include "world/structures/Fortress_Loot.h"
#include <map>
#include <set>
#include <array>
#include <iostream>
using Key=std::array<int,3>;
template<class Layout,class Fill> bool check(const Layout& l,Fill fill,uint32_t seed){
 std::map<Key,Block_Types> last;
 for(const auto& b:l.blocks)last[{b.x,b.y,b.z}]=b.type;
 std::set<Key> actual,planned;
 for(const auto& [p,t]:last)if(t==Block_Types::Chest)actual.insert(p);
 for(const auto& b:l.chests)planned.insert({b.x,b.y,b.z});
 if(actual!=planned||planned.empty())return false;
 for(const auto& p:planned){
  auto e=Block_Entity::make(Block_Entity_Type::Chest);fill(e,seed,p[0],p[1],p[2]);
  bool loot=false;for(const auto& stack:e.slots)loot|=!stack.is_empty();if(!loot)return false;
 }
 return true;
}
int main(){int good=0,total=0;auto run=[&](auto l,auto fill,uint32_t s){++total;good+=check(l,fill,s);};
 for(uint32_t s=0;s<16;++s){
  run(make_dungeon_layout(s),Dungeon_Loot::fill,s);run(make_mine_layout(s),Mine_Loot::fill,s);
  for(bool ruin:{false,true}){run(make_temple_layout(s,ruin),Temple_Loot::fill,s);run(make_ocean_layout(s,ruin),Ocean_Loot::fill,s);run(make_fortress_layout(s,ruin),Fortress_Loot::fill,s);}
 }
 std::cout<<"REAL LAYOUT AND LOOT "<<good<<'/'<<total<<'\n';return good!=total;
}
