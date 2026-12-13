#include "world/fluids/Fluid_Simulator.h"
#include "world/chunks/Chunk_Manager.h"
#include <chrono>
#include <iostream>
using namespace std::chrono_literals;
int main(){Fluid_Simulator f;Chunk_Manager chunks;chunks.read_delay=100us;
    for(int i=1;i<=128;++i)f.schedule({i*32,1,0},1);
    auto start=std::chrono::steady_clock::now();f.update(chunks,Config::fluid_tick_seconds);
    double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    unsigned good=0,total=0;auto check=[&](bool ok,const char* n){++total;good+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<n<<'\n';};
    std::cout<<"METRIC first_tick_ms "<<ms<<" processed "<<chunks.reads.size()<<" remaining "<<f.pending_count()<<'\n';
    check(chunks.reads.size()>0,"guaranteed progress");check(f.pending_count()>0,"heavy work deferred across ticks");
    for(int i=0;i<128&&f.pending_count();++i)f.update(chunks,Config::fluid_tick_seconds);
    check(f.pending_count()==0&&chunks.reads.size()==128,"all deferred cells processed without duplication");
    bool ordered=true;for(size_t i=0;i<chunks.reads.size();++i)ordered &= chunks.reads[i].x==int(i)+1;check(ordered,"deadline order maintained");
    Fluid_Simulator expensive;chunks.reads.clear();chunks.read_delay=600us;
    for(int i=1;i<=32;++i)expensive.schedule({i*32,1,0},1);
    expensive.update(chunks,Config::fluid_tick_seconds);
    check(!chunks.reads.empty() && chunks.reads.size()<=4,
        "budget stops before the next expensive cell, not at an eight-cell boundary");
    check(chunks.reads.size()+expensive.pending_count()==32,
        "expensive-cell cutoff leaves unstarted cells in the queue");
    std::cout<<"RESULT "<<good<<'/'<<total<<'\n';return good!=total;}
