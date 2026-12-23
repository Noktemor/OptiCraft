#include "world/chunks/Orgasm_Far_Horizon.h"
#include <cassert>
#include <iostream>
#include <chrono>
#include <thread>
using namespace Chunk_Residency;
using namespace std::chrono_literals;
int main(){
 Far_Fine_Demand_Controller c;auto t=std::chrono::steady_clock::time_point{};double x=0,z=0;
 c.observe(x,z,t,0);
 for(int i=0;i<80;++i){t+=8ms;c.observe(x+=5,z,t,0);t+=8ms;c.observe(x,z,t,0);}
 assert(c.coarse_lead()==std::pair(9,0));
 for(int i=0;i<80;++i){t+=8ms;c.observe(x-=5,z+=5,t,0);t+=8ms;c.observe(x,z,t,0);}
 assert(c.coarse_lead()==std::pair(-9,9));
 for(int i=0;i<40;++i){t+=16ms;c.observe(x,z,t,0);}
 assert(c.coarse_lead()==std::pair(0,0));
 for(int i=0;i<80;++i){t+=16ms;c.observe(x,z-=5,t,0);}
 assert(c.coarse_lead()==std::pair(0,-9));
 t+=16ms;c.observe(x+=256,z,t,0);assert(c.coarse_lead()==std::pair(0,0));
 for(int i=0;i<8;++i){t+=16ms;c.observe(x,z,t,0);assert(c.coarse_lead()==std::pair(0,0));}
 for(int i=0;i<80;++i){t+=16ms;c.observe(x,z-=5,t,0);}
 assert(c.coarse_lead()==std::pair(0,-9));
 t+=16ms;c.observe(x+=10000,z,t,0);assert(c.coarse_lead()==std::pair(0,0));
 for(int i=0;i<80;++i){t+=16ms;c.observe(x,z-=5,t,0);}
 assert(c.coarse_lead()==std::pair(0,-9));
 t+=2s;c.observe(x,z,t,0);assert(c.coarse_lead()==std::pair(0,0));
 const auto build=[](int x,int z,std::stop_token){auto f=std::make_shared<Far_Horizon_Frame>();f->centerX=x;f->centerZ=z;f->coveredColumns=250000;return f;};
 for(int direction:{-1,1}){
  Far_Horizon_Lane lane;
  auto poll=[&](int x,int z,int lead,int expected){
   for(int i=0;i<1000;++i){lane.update(x,z,build,true,lead,0);if(auto f=lane.snapshot();f&&f->centerX==expected)return;std::this_thread::sleep_for(1ms);}assert(false);
  };
  poll(0,0,direction*9,0); // initial review never biased
  for(int i=0;i<10;++i){lane.update(direction*31,0,build,true,direction*9,0);assert(lane.snapshot()->centerX==0);}
  const int expected=far_coarse_lead_enabled()?direction*48:direction*32;
  poll(direction*32,0,direction*9,expected);
  assert(lane.snapshot()->coveredColumns==250000);
  // Subsequent shift is still based on the actual player, not the prediction.
  for(int i=0;i<10;++i){lane.update(expected+direction*31,0,build,true,direction*9,0);assert(lane.snapshot()->centerX==expected);}
 }
 std::cout<<"sustained motion, duplicate callbacks, diagonal, reversal, stop/teleport, both reanchor signs PASS\n";
}
