#include "world/chunks/Orgasm_Far_Horizon.h"
#include <atomic>
#include <cassert>
#include <iostream>
#include <thread>
using namespace Chunk_Residency;
int main(){
 auto h=[](int,int){return 96;};auto m=[](int,int){return uint16_t(1);};
 auto b=build_far_horizon(0,0,h,m,63,7);assert(b);
 Far_Horizon_Lane lane;std::atomic<int> builds=0,refines=0;
 auto make=[&](int,int,std::stop_token){++builds;return b;};
 lane.update(0,0,make);
 for(int i=0;i<1000&&builds.load()==0;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
 assert(builds==1&&!lane.snapshot());
 bool accepted=false;
 for(int i=0;i<1000&&!accepted;++i){accepted=lane.collect_finished();if(!accepted)std::this_thread::sleep_for(std::chrono::milliseconds(1));}
 assert(accepted&&lane.snapshot()==b&&lane.ready()&&builds==1&&!lane.collect_finished());
 lane.update(0,0,make);assert(builds==1&&lane.snapshot()==b);
 auto fine=std::make_shared<Far_Horizon_Frame>(*b);fine->refined=true;fine->coarseSource=b;
 lane.refine_once(0,0,[&](auto const&,auto const&,int,int,uint32_t,std::stop_token){++refines;return fine;});
 accepted=false;
 for(int i=0;i<1000&&!accepted;++i){accepted=lane.collect_finished();if(!accepted)std::this_thread::sleep_for(std::chrono::milliseconds(1));}
 assert(accepted&&lane.snapshot()==fine&&refines==1&&!lane.collect_finished());
 Far_Horizon_Lane failed;failed.update(0,0,[](int,int,std::stop_token){return std::shared_ptr<const Far_Horizon_Frame>{};});
 for(int i=0;i<1000&&!failed.ready();++i){assert(!failed.collect_finished());std::this_thread::sleep_for(std::chrono::milliseconds(1));}
 assert(failed.ready()&&!failed.snapshot());
 std::cout<<"owner receipt: exact snapshot, no duplicate scheduling, refined handoff, failure PASS\n";
}
