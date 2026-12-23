#include "rendering/vulkan/rendering/Far_Cell_Owner_Map.h"
#include "world/chunks/Orgasm_Far_Horizon.h"
#include <iostream>
#include <random>
#include <chrono>
using namespace OptiCraft::Vulkan;
using namespace Chunk_Residency;
using Clock=std::chrono::steady_clock;
int main(){
 for(size_t cells:{1u,4096u,65534u,65535u,65536u,250000u}){
  Far_Cell_Owner_Map m(100,cells);assert(m.compact()==(cells<=65535));for(int i=0;i<100;++i)assert(m[i]==-1);
  m.fill(4,5,int32_t(cells-1));for(int i=4;i<9;++i)assert(m[i]==int32_t(cells-1));
  m.fill(6,1,-1);assert(m[6]==-1);m.clear();assert(!m.size()&&!m.bytes());
 }
 auto detail=[](int x,int z,int){return std::pair{70+(x^z)%9,uint16_t(1)};};
 auto f=build_far_horizon(-32,16,[](int,int){return 70;},[](int,int){return uint16_t(1);},63,7,{},detail);assert(f);
 Far_Cell_Owner_Map compact(250000,f->cells.size()),wide(250000,f->cells.size(),false);
 for(size_t k=0;k<f->cells.size();++k){auto&c=f->cells[k];for(int z=0;z<c.d;++z){
  size_t at=size_t(c.z+z-f->centerZ+250)*500+(c.x-f->centerX+250);compact.fill(at,c.w,k);wide.fill(at,c.w,k);}
 }
 for(size_t i=0;i<250000;++i)assert(compact[i]==wide[i]&&compact[i]>=0);
 auto refined=refine_far_surface(f,-8,16,detail);assert(refined);
 auto oldMap=prepare_far_cell_owner(*f,500,true);assert(oldMap);
 auto nextMap=prepare_far_cell_owner(*refined,500,true,f.get(),oldMap);assert(nextMap==oldMap&&far_owner_layout_equal(*f,*refined));
 auto direct=prepare_far_cell_owner(*refined,500,true);assert(direct!=oldMap);
 for(size_t i=0;i<250000;++i)assert((*nextMap)[i]==(*direct)[i]&&(*direct)[i]==compact[i]);
 auto shuffled=*f;std::swap(shuffled.cells[0],shuffled.cells[1]);
 assert(!far_owner_layout_equal(*f,shuffled));
 auto reordered=prepare_far_cell_owner(shuffled,500,true,f.get(),oldMap);assert(reordered!=oldMap);
 auto reversed=prepare_far_cell_owner(shuffled,500,true);
 for(size_t i=0;i<250000;++i)assert((*reordered)[i]==(*reversed)[i]);
 auto mismatch=*f;++mismatch.centerX;assert(!far_owner_layout_equal(*f,mismatch));
 mismatch=*f;++mismatch.cells[0].w;assert(!far_owner_layout_equal(*f,mismatch));
 auto wideAgain=prepare_far_cell_owner(*refined,500,false,f.get(),oldMap);assert(wideAgain!=oldMap&&!wideAgain->compact());
 std::stop_source stop;stop.request_stop();
 assert(!prepare_far_cell_owner(*refined,500,true,f.get(),oldMap,stop.get_token()));
 assert(!prepare_far_cell_owner(*refined,500,true,static_cast<const Far_Horizon_Frame*>(nullptr),{},stop.get_token()));
 auto retained=oldMap;oldMap.reset();
 assert(nextMap==retained&&(*nextMap)[0]==compact[0]);
 for(int mode:{0,1,1,0,0,1,1,0}){
  size_t sum=0;auto t=Clock::now();
  for(int i=0;i<200;++i){
   auto m=mode?prepare_far_cell_owner(*refined,500,true,f.get(),retained):prepare_far_cell_owner(*refined,500,true);
   sum+=(*m)[i*113];
  }
  std::cout<<"PREPARE "<<mode<<" ms "<<std::chrono::duration<double,std::milli>(Clock::now()-t).count()<<" sum "<<sum<<" bytes "<<nextMap->bytes()<<std::endl;
 }
 std::cout<<"LAYOUT exact same ordered map, cancellation, reordered, wide fallback, retained leases PASS"<<std::endl;
 std::mt19937 r(31337);std::vector<size_t> v;for(int i=0;i<2000000;++i)v.push_back(r()%250000);
 std::cout<<"EXACT 250000 owners, sentinel and 65535/65536 fallback, bytes "<<wide.bytes()<<" -> "<<compact.bytes()<<std::endl;
 for(int mode:{0,1,1,0,0,1,1,0}){const auto& m=mode?compact:wide;uint64_t h=0;auto t=Clock::now();for(auto k:v)h=(h^uint32_t(m[k]))*1099511628211ull;
 std::cout<<"BENCH "<<mode<<" "<<std::chrono::duration<double,std::milli>(Clock::now()-t).count()<<" hash "<<std::hex<<h<<std::dec<<std::endl;}
}
