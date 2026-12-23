#include "world/generation/River_Small_Min_Queue.h"
#include "world/generation/River_Min_Queue.h"
#include <random>
#include <set>
#include <cassert>
#include <iostream>
int main(){
 size_t steps=0;
 for(int n:{1,2,63,64,65,127,4095,4096,4097,37249,65535,65536}){
  River_Detail::Small_Index_Min_Queue q(n);
  River_Detail::Index_Bitset_Min_Queue<true> old(n);
  std::set<int> oracle;std::mt19937 rng(n);
  for(int i=0;i<300000;++i){
   if(oracle.empty()||rng()%3){int x=rng()%n;if(oracle.insert(x).second){q.push(x);old.push(x);}}
   else{int expected=*oracle.begin();assert(q.pop_min()==expected);assert(old.pop_min()==expected);oracle.erase(oracle.begin());}
   assert(q.empty()==oracle.empty()&&old.empty()==oracle.empty());++steps;
  }
  while(!oracle.empty()){int expected=*oracle.begin();assert(q.pop_min()==expected);assert(old.pop_min()==expected);oracle.erase(oracle.begin());++steps;}
  assert(q.empty()&&old.empty());
 }
 std::cout<<steps<<" ordered queue operations exact\n";
}
