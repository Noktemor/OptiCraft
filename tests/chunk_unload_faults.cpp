#include "world/logic/Hopper_Schedule.h"
#if __has_include("world/logic/Hopper_Unload.h")
#include "world/logic/Hopper_Unload.h"
#define FIXED 1
#endif
#include <set>
#include <cstdlib>
#include <new>
#include <iostream>
static int fail=-1;
void* operator new(std::size_t n){if(fail>=0&&fail--==0)throw std::bad_alloc();if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p) noexcept{std::free(p);}void operator delete(void* p,std::size_t) noexcept{std::free(p);}
using Key=Hopper_Schedule::Key;
int main(){int failures=0,checks=0,exceptions=0;for(int offset=0;offset<20;++offset){
 std::set<Key> keys;std::map<Key,uint64_t> ready,paused;Hopper_Schedule::Resident_Order resident;
 for(int i=0;i<8;++i){Key k{i,0,0};keys.insert(k);ready.emplace(k,100);resident.insert(k);}
 paused.emplace(Key{0,0,0},7);
 auto apply=[&]{
#ifdef FIXED
 Hopper_Unload::apply(keys.begin(),keys.end(),paused,ready,resident,uint64_t(50),[](auto k){return k[0]<6;});
#else
 for(auto k:keys){if(k[0]>=6)continue;resident.erase(k);if(ready.contains(k))paused.try_emplace(k,50);}
#endif
 };
 bool threw=false;fail=offset;try{apply();}catch(const std::bad_alloc&){threw=true;++exceptions;}fail=-1;
 bool safe=!threw||(resident.size()==8&&paused.size()==1&&paused.at(Key{0,0,0})==7);
 ++checks;failures+=!safe;
 apply();bool ok=resident.size()==2&&paused.size()==6&&paused.at(Key{0,0,0})==7;
 for(int i=0;i<8;++i)ok&=resident.contains(Key{i,0,0})==(i>=6);
 for(int i=1;i<6;++i)ok&=paused.at(Key{i,0,0})==50;
 ++checks;failures+=!ok;
 }std::cout<<checks-failures<<'/'<<checks<<" checks, "<<exceptions<<" injected allocation failures\n";return failures!=0;}
