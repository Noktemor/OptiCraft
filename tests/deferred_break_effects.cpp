#include "world/blocks/Deferred_Break_Effects.h"
#include <cstdlib>
#include <iostream>
#include <new>
#include <sstream>
#include <set>
#include <vector>
static long fail=-1;
void* operator new(std::size_t n){if(fail==0){fail=-1;throw std::bad_alloc();}if(fail>0)--fail;if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
void operator delete[](void* p,std::size_t) noexcept{std::free(p);}
int main(){using J=Deferred_Break_Effects;using R=J::Result;int pass=0,total=0;auto check=[&](bool b,const char* m){++total;pass+=b;if(!b)std::cout<<"FAIL "<<m<<'\n';};
 auto state=[](const J& j){std::ostringstream o;j.save(o);return o.str();};
 J j;
 check(j.admit({0,0,0},0,true)&&j.size()==1,"admit");
 check(j.admit({0,0,0},0,false)&&j.size()==1,"coalesce latest mode");
 check(j.retry([&](auto p,int index,bool drops){check(p==glm::ivec3(0)&&index==0&&!drops,"captured latest mode");return R::Waiting;})==1&&j.size()==1,"waiting retained");
 check(j.retry([](auto...)->R{throw std::bad_alloc();})==1&&j.size()==1,"exception retained");
 check(j.retry([](auto...){return R::Retry;})==1&&j.size()==1,"rejection retained");
 check(j.retry([](auto...){return R::Done;})==1&&j.size()==0,"commit retires");
 for(int i=0;i<10000;++i)j.admit({i,0,0},i%7,i%2);
 std::set<int> seen;
 size_t max_visits=0;for(int i=0;i<157;++i){size_t n=j.retry([&](auto p,int,bool){seen.insert(p.x);return R::Waiting;});max_visits=std::max(max_visits,n);}
 check(max_visits==64&&seen.size()==10000&&j.size()==10000,"bounded fair visits through 10000 waiting keys");
 size_t done=0;for(int i=0;i<157;++i)j.retry([&](auto,int,bool){++done;return R::Done;});check(done==10000&&j.size()==0,"all keys drain exactly once");
 for(int i=0;i<128;++i)j.admit({i,0,0},0,false);seen.clear();for(int i=0;i<2;++i)j.retry([&](auto p,int,bool){seen.insert(p.x);return p.x%2?R::Done:R::Retry;});check(seen.size()==128&&j.size()==64,"failures do not block unrelated keys");
 j.clear();j.admit({-32,31,-1},6,false);j.admit({32,-256,0},4,true);auto canonical=state(j);
 std::istringstream good(canonical);J loaded;check(loaded.load(good)&&state(loaded)==canonical,"roundtrip exact and negative coords");
 for(const char* bad:{"", "OC_DEFERRED_BREAK 2 0\n", "OC_DEFERRED_BREAK 1 1\n", "OC_DEFERRED_BREAK 1 1\n0 0 0 7 1\n", "OC_DEFERRED_BREAK 1 1\n0 -257 0 0 1\n", "OC_DEFERRED_BREAK 1 1\n0 0 0 0 3\n", "OC_DEFERRED_BREAK 1 1\n2147483647 0 0 0 1\n", "OC_DEFERRED_BREAK 1 2\n0 0 0 0 1\n0 0 0 0 0\n", "OC_DEFERRED_BREAK 1 0\ntrailing\n", "OC_DEFERRED_BREAK 1 -1\n"}){std::istringstream in(bad);check(!loaded.load(in)&&state(loaded)==canonical,"bad snapshot rejected transactionally");}
 for(int f=0;f<12;++f){std::istringstream in(canonical);J old;old.admit({99,0,0},1,false);auto previous=state(old);fail=f;bool ok=old.load(in);fail=-1;check(state(old)==(ok?canonical:previous),"allocation failure during import retains old snapshot");}
 fail=0;bool accepted=loaded.admit({1,0,0},1,true);fail=-1;check(!accepted&&state(loaded)==canonical,"admission failure retained prior journal");
 check(!loaded.admit({0,1025,0},0,true)&&!loaded.admit({0,0,0},8,true)&&state(loaded)==canonical,"invalid key rejected");
 std::cout<<"WAITING 10000 keys; maximum visits/tick "<<max_visits<<"; all visited in 157 ticks\nRESULT "<<pass<<'/'<<total<<'\n';return pass!=total;}
