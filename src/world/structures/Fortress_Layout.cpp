#include "world/structures/Fortress_Layout.h"
#include "world/structures/Dungeon_Regions.h"
#include <algorithm>
#include <cstdint>
#include <vector>
namespace {
constexpr int W=65,H=37;
constexpr uint16_t none=0xffffu;
uint32_t noise(uint32_t seed,int x,int y,int z){uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0x464f525452455353ull);h=Dungeon_Regions::mix(h^uint32_t(x));h=Dungeon_Regions::mix(h^uint32_t(y));return uint32_t(Dungeon_Regions::mix(h^uint32_t(z)));}
struct Builder{
 Fortress_Layout out;uint32_t seed;bool ruined;
 std::vector<uint16_t> cells=std::vector<uint16_t>(W*W*H,none);
 Builder(uint32_t s,bool r):seed(s),ruined(r){out.ruined=r;}
 static size_t index(int x,int y,int z){return (size_t(y)*W+z)*W+x;}
 void put(int x,int y,int z,Block_Types b){if(x>=0&&x<W&&z>=0&&z<W&&y>=0&&y<H)cells[index(x,y,z)]=uint16_t(b);}
 void fill(int x0,int y0,int z0,int x1,int y1,int z1,Block_Types b){for(int y=y0;y<=y1;++y)for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)put(x,y,z,b);}
 Block_Types stone(int x,int y,int z)const{auto n=noise(seed,x,y,z);return n%11==0?Block_Types::Mossy_Stone:(n%7==0?Block_Types::Deep_Stone:Block_Types::Stone);}
 void foundation(){for(int z=5;z<=59;++z)for(int x=5;x<=59;++x){for(int y=0;y<=4;++y)put(x,y,z,stone(x,y,z));put(x,5,z,Block_Types::Stone);}fill(8,6,8,56,32,56,Block_Types::Air);}
 void walls(){
  for(int y=6;y<=19;++y){for(int x=7;x<=57;++x){for(int z:{7,57})if(!(x>=29&&x<=35&&z==57&&y<=11))put(x,y,z,stone(x,y,z));}for(int z=7;z<=57;++z)for(int x:{7,57})put(x,y,z,stone(x,y,z));}
  for(int x=7;x<=57;++x)for(int z:{7,57})if((x-7)%4<2)for(int y=20;y<=22;++y)put(x,y,z,stone(x,y,z));
  for(int z=7;z<=57;++z)for(int x:{7,57})if((z-7)%4<2)for(int y=20;y<=22;++y)put(x,y,z,stone(x,y,z));
  // Battlement walkway. Four tower gallery doors give the continuous perimeter access.
  for(int x=9;x<=55;++x)for(int z:{9,10,54,55})put(x,18,z,Block_Types::Stone);
  for(int z=9;z<=55;++z)for(int x:{9,10,54,55})put(x,18,z,Block_Types::Stone);
 }
 void tower(int cx,int cz,int height){
  for(int y=6;y<=height;++y)for(int z=cz-5;z<=cz+5;++z)for(int x=cx-5;x<=cx+5;++x){bool wall=x==cx-5||x==cx+5||z==cz-5||z==cz+5; if(wall)put(x,y,z,stone(x,y,z));else if(y==6||y==18||y==height)put(x,y,z,Block_Types::Stone);else put(x,y,z,Block_Types::Air);}
  // A two-block high courtyard entrance into every tower.
  for(int y=7;y<=9;++y)for(int x=cx-1;x<=cx+1;++x)put(x,y,cz+(cz<32?5:-5),Block_Types::Air);
  for(int x=cx-5;x<=cx+5;++x)for(int z=cz-5;z<=cz+5;++z)if(x==cx-5||x==cx+5||z==cz-5||z==cz+5)if((x+z)%3!=0)put(x,height+1,z,stone(x,height+1,z));
  // A continuous 12-step switchback connects the courtyard to the y=18 tower gallery.
  // The first flight runs along an inner wall, then turns into a second flight.
  const int facing=cz<32?1:-1;
  for(int step=0;step<12;++step){
   const int x=cx+(step<=6?-3:-3+(step-6));
   const int z=cz+(step<=6?(3-step)*facing:-3*facing);
   const int y=7+step;
   put(x,y,z,Block_Types::Stone_Slab);
   for(int h=y+1;h<=y+3;++h)put(x,h,z,Block_Types::Air);
  }
  // The second flight reaches the roof, regardless of the seeded tower height.
  // It uses the opposite inner wall and does not overlap the first flight.
  for(int step=0;step<height-18;++step){
   const int x=cx+(step<=6?3:3-(step-6));
   const int z=cz+(step<=6?(3-step)*facing:-3*facing);
   const int y=19+step;
   put(x,y,z,Block_Types::Stone_Slab);
   for(int h=y+1;h<=y+3;++h)put(x,h,z,Block_Types::Air);
  }
  // Clear an explicit head-height volume over the tower roof. The original
  // foundation only clears through y=32, while seeded towers can reach y=32.
  for(int h=height+1;h<=std::min(H-1,height+3);++h)
   for(int z=cz-4;z<=cz+4;++z)for(int x=cx-4;x<=cx+4;++x)
    put(x,h,z,Block_Types::Air);
  // Door onto the wall's full perimeter gallery; keep the y=18 support intact.
  const int door_x=cx<32?cx-5:cx+5;
  for(int h=19;h<=21;++h)put(door_x,h,cz,Block_Types::Air);
 }
 void keep(){
  // Central keep has two storeys and a roof-level treasure vault.
  for(int y=6;y<=29;++y)for(int z=21;z<=43;++z)for(int x=21;x<=43;++x){
   bool wall=x==21||x==43||z==21||z==43;
   if(wall)put(x,y,z,stone(x,y,z));else if(y==6||y==17||y==28)put(x,y,z,Block_Types::Stone);else put(x,y,z,Block_Types::Air);
  }
  // Three-wide south entrance; upper gallery remains continuous.
  fill(30,7,43,34,10,43,Block_Types::Air);
  for(int x:{24,40})for(int z:{24,40}){for(int y=7;y<=26;++y)put(x,y,z,Block_Types::Stone);put(x,27,z,Block_Types::Torch);}
  // Accessible stair to upper gallery, with headroom carved above steps.
  for(int z=25;z<=35;++z){int y=7+(z-25);for(int x=25;x<=27;++x){put(x,y,z,Block_Types::Stone_Slab);for(int h=y+1;h<=y+3;++h)put(x,h,z,Block_Types::Air);}}
  // Second floor treasure access stair.
  for(int z=35;z>=25;--z){int y=18+(35-z);for(int x=37;x<=39;++x){put(x,y,z,Block_Types::Stone_Slab);for(int h=y+1;h<=std::min(29,y+3);++h)put(x,h,z,Block_Types::Air);}}
  // Roof-level vault: enclosed masonry shell, open entrance from the south,
  // no lock or redstone dependency. Chest remains directly reachable inside.
  for(int y=29;y<=33;++y)for(int z=27;z<=37;++z)for(int x=27;x<=37;++x){
   const bool wall=x==27||x==37||z==27||z==37;
   put(x,y,z,wall?stone(x,y,z):Block_Types::Air);
  }
  fill(27,34,27,37,34,37,Block_Types::Stone);
  fill(30,29,37,34,31,37,Block_Types::Air);
  put(32,29,35,Block_Types::Cave_Crystal);
  out.chests.push_back({32,7,32,Block_Types::Chest});
  out.chests.push_back({32,18,32,Block_Types::Chest});
  out.chests.push_back({32,29,32,Block_Types::Chest});
  out.secret_chests.push_back({32,29,32,Block_Types::Chest});
 }
 void cellar(){
  // Below courtyard surface, inside foundations; ladder shaft open to air.
  fill(11,1,23,19,4,41,Block_Types::Air);
  for(int x=11;x<=19;++x)for(int z=23;z<=41;++z)put(x,1,z,Block_Types::Stone);
  // Close the old vertical drop, then provide a four-step descent through the
  // foundations. Its approach is open from the courtyard on the south side.
  fill(16,5,30,18,5,32,Block_Types::Stone);
  for(int z=39;z<=43;++z){
   const int y=1+(z-39);
   for(int x=15;x<=16;++x){
    for(int h=1;h<y;++h)put(x,h,z,Block_Types::Stone);
    put(x,y,z,Block_Types::Stone_Slab);
    for(int h=y+1;h<=std::min(H-1,y+3);++h)put(x,h,z,Block_Types::Air);
   }
  }
  out.chests.push_back({14,2,32,Block_Types::Chest});
 }
 void decor(){
  for(int x:{15,49})for(int z:{15,49})tower(x,z,28+int(noise(seed,x,0,z)%5));
  for(int x=13;x<=51;++x)if(x<20||x>44){if(x%5==0)put(x,7,45,Block_Types::Torch);}
  if(ruined){for(int y=23;y<=34;++y)for(int z=7;z<=57;++z)for(int x=7;x<=57;++x){
   // Weather the upper masonry but never perforate the upper keep floor,
   // stair flights or the public battlement at y=18.
   const bool roof_floor=y==28&&x>=21&&x<=43&&z>=21&&z<=43;
   const bool upper_stairs=x>=37&&x<=39&&z>=25&&z<=35;
   const bool vault=x>=27&&x<=37&&z>=27&&z<=37&&y>=29;
   const bool tower_core=((x>=11&&x<=19)||(x>=45&&x<=53))&&
                         ((z>=11&&z<=19)||(z>=45&&z<=53));
   if(!roof_floor&&!upper_stairs&&!vault&&!tower_core&&noise(seed,x,y,z)%31u==0u&&
      cells[index(x,y,z)]!=none&&cells[index(x,y,z)]!=uint16_t(Block_Types::Chest))
    put(x,y,z,Block_Types::Air);
  }}
  // Stable clear approach to keep.
  fill(30,7,44,34,10,56,Block_Types::Air);
 }
 Fortress_Layout finish(){
  for(const auto& c:out.chests)put(c.x,c.y,c.z,c.type);
  constexpr int T=Fortress_Layout::tile_size,C=Fortress_Layout::tile_count;
  for(int tz=0;tz<C;++tz)for(int tx=0;tx<C;++tx){out.tile_offsets[tz*C+tx]=uint32_t(out.blocks.size());for(int y=0;y<H;++y)for(int z=tz*T;z<std::min(W,(tz+1)*T);++z)for(int x=tx*T;x<std::min(W,(tx+1)*T);++x){const auto v=cells[index(x,y,z)];if(v!=none)out.blocks.push_back({x,y,z,Block_Types(v)});}}
  out.tile_offsets.back()=uint32_t(out.blocks.size());return std::move(out);
 }
};
}
Fortress_Layout make_fortress_layout(uint32_t seed,bool ruined){Builder b(seed,ruined);b.foundation();b.walls();b.keep();b.cellar();b.decor();return b.finish();}
