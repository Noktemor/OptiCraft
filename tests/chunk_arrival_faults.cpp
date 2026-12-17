#include "world/blocks/Resident_Tick_Index.h"
#include "world/logic/Hopper_Schedule.h"
#include "world/lighting/Cooperative_Local_Block_Light.h"
#include "world/lighting/Cooperative_Local_Sky_Light.h"
#if __has_include("world/chunks/Chunk_Arrival_Journal.h")
#include "world/chunks/Chunk_Arrival_Journal.h"
#define JOURNAL 1
#endif
#include <cstdlib>
#include <new>
#include <iostream>
#include <array>
#include <string_view>
static int fail=-1;
void* operator new(std::size_t n){if(fail>=0 && fail--==0)throw std::bad_alloc();if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
static int total=0,passed=0;
void check(bool ok,const char* label){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';}
using K=std::array<int,3>;
// Exercise actual allocation failures in the secondary indices, not mocks.
void resident(){Resident_Tick_Index<int> r;int e=3;K k{1,2,3};r.insert(k,k,e,false);fail=0;try{r.set_resident(k,true);}catch(const std::bad_alloc&){}fail=-1;r.set_resident(k,true);int calls=0;r.visit([&](auto,int& v){calls+=v;});check(r.active_count()==1 && calls==3,"resident activation retry");}
void hopper(){Hopper_Schedule::Resident_Order r;K k{1,2,3};fail=1;try{r.insert(k);}catch(const std::bad_alloc&){}fail=-1;r.insert(k);int calls=0;r.tick(1,[&](auto){++calls;});check(calls==1 && r.size()==1,"hopper index insertion retry");}
template<class Q> void light(const char* name){
 const typename Q::Key key{1,2,3};const typename Q::Box box{0,0,0,3,3,3};
 auto advance=[](Q& q,size_t n){auto d=std::chrono::steady_clock::time_point::max();auto probe=[](int,int,int){return typename Q::Sample{};};auto publish=[](int,int,int,uint8_t){};if constexpr(std::is_same_v<Q,Cooperative_Local_Sky_Light>)return q.advance(n,d,probe,[](int,int){return -1;},publish);else return q.advance(n,d,probe,publish);};
 {Q q;q.enqueue(key,box);fail=0;try{advance(q,1);}catch(const std::bad_alloc&){}fail=-1;check(!q.empty() && advance(q,1)==1,name);}
 {Q q;q.enqueue(key,box);advance(q,1);fail=0;try{q.residency_changed(box);}catch(const std::bad_alloc&){}fail=-1;check(!q.empty(),"active light job survives failed restart");if(!q.empty()){q.residency_changed(box);check(advance(q,1)==1,"light restart retry");}else check(false,"light restart retry");}
 // Force each early allocation of enqueue/restart, including deque growth.
 bool consistent=true;int exceptions=0;
 for(int offset=0;offset<6;++offset){Q q;for(int i=0;i<63;++i)q.enqueue({i,0,0},box);fail=offset;try{q.enqueue({100,0,0},box);}catch(const std::bad_alloc&){++exceptions;}fail=-1;q.enqueue({100,0,0},box);for(int i=0;i<1000&&!q.empty();++i)advance(q,1000);consistent &= q.empty();}
 check(consistent && exceptions>0,"light queue/index agreement after allocation faults");
}
int main(){resident();hopper();light<Cooperative_Local_Block_Light>("block light retains unstarted work");light<Cooperative_Local_Sky_Light>("sky light retains unstarted work");
#ifdef JOURNAL
 for(size_t fault=0;fault<9;++fault){Chunk_Arrival_Journal<K,9> j;K p{1,2,3};std::array<int,9> done{};j.begin(p);bool stopped=!j.resume([&](K,size_t i){if(i==fault)throw std::bad_alloc();++done[i];});bool retained=j.contains(p)&&j.next()==fault;bool ok=j.resume([&](K q,size_t i){if(q!=p)throw 1;++done[i];});for(auto n:done)ok&=n==1;check(stopped&&retained&&ok&&!j.pending(),"journal resumes exactly failed stage");}
 Chunk_Arrival_Journal<K,9> j;j.begin({1,1,1});for(int i=0;i<1000;++i)j.resume([](K,size_t){throw std::bad_alloc();});check(j.pending()&&j.next()==0,"persistent failure retains recovery slot");j.clear();j.begin({2,2,2});check(j.resume([](K,size_t){})&&!j.pending(),"world reset clears old journal");
#endif
 std::cout<<passed<<'/'<<total<<'\n';return passed!=total;}
