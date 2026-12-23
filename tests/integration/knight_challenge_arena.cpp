#include "rendering/atlas/Atlas_Registry.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace fs=std::filesystem;
using B=Block_Types;
constexpr int size=32;
int div32(int n){return n>=0?n/32:(n-31)/32;}
void ck(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
int main(int argc,char** argv)try{
 ck(argc==2,"arena <new_directory>");
 auto dir=fs::path(argv[1]);ck(fs::create_directories(dir),"new directory only");
 ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
 World_Settings st;st.name="Stage122 natural plains QA";st.dimension="overworld";st.generation_folder="Classic";
 st.generation_algorithm=9;st.seed=12345;st.game_mode="survival";st.has_player_position=true;st.day_time=.32f;
 World_Generator gen("Classic",st.seed,Dimension_Id::Overworld);gen.set_generation_algorithm(9);
 // Fixed reproducible site: normal seed-12345 Overworld terrain.
 // Only the isolated underground room (negative control) and table are authored.
 constexpr int sx=48,sy=67,sz=-64;
 const int cx=div32(sx),cy=div32(sy),cz=div32(sz),room_y=sy-31;
 int ground=0,tablebase=0;unsigned edited=0;
 World_File wf(dir/"world.json");
 for(int z=cz-2;z<=cz+2;++z)for(int x=cx-2;x<=cx+2;++x){
  std::array<int,5> ys{cy-2,cy-1,cy,cy+1,cy+2};
  const auto composed=gen.prepare_chunk_column(x,z,{ys.begin(),ys.end()});
  for(size_t i=0;i<ys.size();++i){
   const int y=ys[i];Chunk c(x,y,z,gen);gen.generate_prepared_chunk(composed,i,c);c.finish_generation(false,true);
   auto grid=c.get_blocks(); // author only a QA table and subterranean room, no outdoor arena edits
   auto set=[&](int xx,int yy,int zz,B b){
    if(div32(xx)!=x||div32(yy)!=y||div32(zz)!=z)return;
    grid.set(xx-x*size,yy-y*size,zz-z*size,b);++edited;
   };
   auto get=[&](int xx,int yy,int zz)->int{
    if(div32(xx)!=x||div32(yy)!=y||div32(zz)!=z)return -1;
    return int(grid.get(xx-x*size,yy-y*size,zz-z*size));
   };
   if(int b=get(sx,sy,sz+3);b>=0)ground=b;
   if(int b=get(sx,sy,sz-2);b>=0)tablebase=b;
   set(sx,sy+1,sz-2,B::Crafting_Table);
   // Fully enclosed 3x3x2 test chamber, embedded in stone. The outer
   // walls remain higher than any dry same-level candidate.
   for(int dz=-11;dz<=11;++dz)for(int dx=-11;dx<=11;++dx)
   for(int yy=room_y-2;yy<=room_y+8;++yy)
     set(sx+dx,yy,sz+dz,(std::abs(dx)<=1&&std::abs(dz)<=1&&yy>=room_y&&yy<room_y+2)?B::Air:B::Stone);
   ck(wf.save_chunk(x,y,z,gen.get_storage_key(),grid),"chunk save");
  }
 }
 ck(get_block_props(B(ground)).is_solid&&get_block_props(B(tablebase)).is_solid,"natural floor validated");
 st.player_x=sx+.5f;st.player_y=sy+1.f;st.player_z=sz+.5f;
 ck(wf.save(st)&&wf.flush_chunks(gen.get_storage_key()),"fixture save");
 std::ofstream m(dir/"site.json");m<<"{\"x\":"<<sx<<",\"y\":"<<sy<<",\"z\":"<<sz<<",\"room_y\":"<<room_y<<",\"floor\":"<<ground<<",\"seed\":"<<st.seed<<"}\n";
 std::cout<<"Normal fresh V9 plains, 125 saved sections, natural ground ID "<<ground<<" at "<<sx<<' '<<sy<<' '<<sz<<", authored basement/test-table cells "<<edited<<std::endl;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
