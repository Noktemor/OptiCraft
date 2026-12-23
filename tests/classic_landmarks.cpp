#include "world/structures/Temple_Layout.h"
#include "world/structures/Temple_Loot.h"
#include "world/logic/Cauldron_Logic.h"
#include <algorithm>
#include <vector>
#include "world/structures/Temple_Regions.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <set>
#include <tuple>

using B=Block_Types;
static int count_item(const Block_Entity& e,B kind){
 int n=0;for(const auto& s:e.slots)if(s.type==kind)n+=s.count;return n;
}
static void test_treasure(){
 auto empty=[](){Block_Entity e;e.type=Block_Entity_Type::Chest;e.slots.resize(Block_Entity_Slots::chest);return e;};
 auto snapshot=[](const Block_Entity& e){
  std::vector<std::pair<B,int>> v;for(const auto& s:e.slots)v.emplace_back(s.type,s.count);return v;
 };
 auto roll=[&](Temple_Chest_Info c,int x=-31){auto e=empty();Temple_Loot::fill_detected(e,31337,x,72,33,c);return e;};
 for(auto [style,item]:{std::pair{Temple_Kind::JungleShrine,B::Melon_Seeds},std::pair{Temple_Kind::MarshHut,B::Fishing_Rod},
                        std::pair{Temple_Kind::SnowShelter,B::Baked_Potato},std::pair{Temple_Kind::ForestLodge,B::Pumpkin_Seeds}}){
  const auto layout=make_temple_layout(31337,false,style);
  assert(!temple_chest_lookup(layout,0,0,0));
  for(const auto& marker:layout.chests){
   const auto c=temple_chest_lookup(layout,marker.x,marker.y,marker.z);
   assert(c && c->kind==style);
   auto e=roll(*c);auto again=roll(*c);assert(snapshot(e)==snapshot(again));
   std::set<B> unique;
   for(const auto& slot:e.slots)if(!slot.is_empty()){
    assert(slot.count>=1&&slot.count<=9&&unique.insert(slot.type).second);
   }
   if(c->hidden && style==Temple_Kind::ForestLodge){
    assert(unique.size()==4 && count_item(e,B::Iron_Ingot)>=2);
    assert(count_item(e,B::Pumpkin_Seeds)==0 && count_item(e,B::Golden_Apple)==0);
   }else if(c->hidden){
    assert(style==Temple_Kind::JungleShrine && count_item(e,B::Golden_Apple)==1);
    assert(count_item(e,B::Melon_Seeds)==0);
    assert(unique.size()==5||unique.size()==6);
   }else{
    assert(unique.size()==(style==Temple_Kind::MarshHut?7u:style==Temple_Kind::ForestLodge?6u:4u));
    if(style==Temple_Kind::ForestLodge){
     assert(count_item(e,B::Wooden_Bowl)==1&&count_item(e,B::Mushroom)>0);
    }
    assert(count_item(e,item)>0 && count_item(e,B::Golden_Apple)==0);
    if(style==Temple_Kind::MarshHut){
     assert(count_item(e,B::Alchemy_Base)==1 && count_item(e,B::Cinder_Salt)==1);
     assert(count_item(e,B::Raw_Fish)==1 && count_item(e,B::Potion_Breath)==0);
    }
   }
   const auto before=snapshot(e);
   Temple_Loot::fill_detected(e,31337,12,72,33,*c);
   assert(before==snapshot(e));
  }
 }
 auto legacy=roll({Temple_Kind::Legacy,true});
 assert(legacy.slots[14].type==B::Sun_Stone && legacy.slots[14].count==4);
 assert(legacy.slots[21].type==B::Gold_Ingot && legacy.slots[21].count==5);
 assert(legacy.slots[1].type==B::Iron_Ingot && legacy.slots[1].count==2);
 assert(legacy.slots[8].type==B::Arrow && legacy.slots[8].count==1);
 assert(legacy.slots[15].type==B::Torch && legacy.slots[15].count==2);
 assert(std::count_if(legacy.slots.begin(),legacy.slots.end(),[](const auto& s){return !s.is_empty();})==5);
 auto wrong=empty();wrong.type=Block_Entity_Type::Furnace;
 Temple_Loot::fill_detected(wrong,31337,-31,72,33,{Temple_Kind::MarshHut,false});
 assert(count_item(wrong,B::Fishing_Rod)==0);
 std::cout<<"PASS themed deterministic loot, hidden relics, legacy snapshot and non-overwrite\n";
}
int main(){
 test_treasure();
 int added=0,legacy=0;
 for(int z=-64;z<=64;++z)for(int x=-64;x<=64;++x){
  const bool old=Temple_Regions::candidate(31337,x,z),extra=Temple_Regions::extra_candidate(31337,x,z);
  assert(!(old&&extra));
  const auto a=Temple_Regions::site(31337,x,z,80,65),b=Temple_Regions::site(31337,x,z,80,65,true);
  assert(bool(a)==old && bool(b)==extra);
  if(extra){++added;assert(!Temple_Regions::site(31337,x,z,65,65,true));}
  if(old)++legacy;
 }
 assert(added>4000 && legacy>4000);
 for(auto [kind,material]: {std::pair{Temple_Kind::JungleShrine,B::Mossy_Stone},
  std::pair{Temple_Kind::MarshHut,B::Mangrove_Log},std::pair{Temple_Kind::SnowShelter,B::Snow_Block},
  std::pair{Temple_Kind::ForestLodge,B::Oak_Log}}){
  const auto a=make_temple_layout(31337,false,kind),b=make_temple_layout(31337,false,kind);
  assert(!a.blocks.empty() && !a.chests.empty() && a.hazards.empty());
  assert(a.blocks.size()==b.blocks.size() && a.tile_offsets==b.tile_offsets && a.tile_offsets.back()==a.blocks.size());
  bool themed=false;std::set<std::tuple<int,int,int,B>> placed;std::set<std::tuple<int,int,int>> points;
  for(int tile=0;tile<16;++tile)for(auto i=a.tile_offsets[tile];i<a.tile_offsets[tile+1];++i){
   const auto& x=a.blocks[i];const auto& y=b.blocks[i];
   assert(std::tie(x.x,x.y,x.z,x.type,x.meta)==std::tie(y.x,y.y,y.z,y.type,y.meta));
   assert(x.x>=0&&x.x<49&&x.y>=0&&x.y<19&&x.z>=0&&x.z<49);
   assert((x.z/16)*4+x.x/16==tile);
   assert(points.emplace(x.x,x.y,x.z).second);
   placed.emplace(x.x,x.y,x.z,x.type);themed|=x.type==material;
  }
  for(const auto& c:a.chests){
    assert(placed.count({c.x,c.y,c.z,B::Chest})==1);
    assert(placed.count({c.x,c.y+1,c.z,B::Air})==1);
  }
  assert(themed);
  const auto test_type=[&](B type,int x,int y,int z,uint8_t meta){
   return std::any_of(a.blocks.begin(),a.blocks.end(),[&](const auto& v){
    return v.type==type&&v.x==x&&v.y==y&&v.z==z&&v.meta==meta;
   });
  };
  if(kind==Temple_Kind::MarshHut){
   assert(test_type(B::Alchemy_Station,22,9,24,0));
   assert(test_type(Cauldron_Logic::block,21,9,24,Cauldron_Logic::water_full));
   for(int z:{24,25,26,27,28})assert(test_type(B::Air,24,9,z,0));
  }else if(kind==Temple_Kind::ForestLodge){
   assert(a.chests.size()==3 && a.secret_chests.size()==1);
   assert(test_type(B::Anvil,26,1,26,0) && test_type(B::Crafting_Table,26,1,25,0));
   for(int z=22;z<=25;++z)for(int x:{23,24}){
    const int y=26-z;
    assert(test_type(B::Spruce_Stairs,x,y,z,Block_Meta::facing_north));
    assert(test_type(B::Cobblestone,x,y-1,z,0));
    assert(test_type(B::Air,x,y+1,z,0)&&test_type(B::Air,x,y+2,z,0));
   }
   assert(test_type(B::Air,23,1,26,0)&&test_type(B::Air,23,2,26,0));
  }else assert(std::none_of(a.blocks.begin(),a.blocks.end(),[](const auto& v){return v.meta!=0;}));
 }
 const auto a=make_temple_layout(31337,false),b=make_temple_layout(31337,true);
 assert(a.chests.size()==3&&b.chests.size()==3&&a.hazards.size()==9&&b.hazards.size()==9);
 std::cout<<"PASS four styles, deterministic region sampling, clear loot containers, legacy isolation\n";
}
