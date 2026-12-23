#include "world/chunks/Orgasm_Work_Snapshot_Hints.h"
#include <cassert>
#include <deque>
#include <random>
#include <iostream>
using namespace Chunk_Residency;
int main(){
 Work_Snapshot_Hints<2048> q;std::deque<Work_Snapshot_Hint> ref;std::mt19937 r(31337);
 for(int i=0;i<2048;++i){Work_Snapshot_Hint h{i,-i,i%257,uint64_t(i)+1};assert(q.push(h));ref.push_back(h);}assert(!q.push({0,0,0,0}));
 for(int i=0;i<1000000;++i){if(ref.empty()||r()%3){Work_Snapshot_Hint h{int(r()),int(r()),int(r()),uint64_t(i)+3000};bool ok=ref.size()<2048;assert(q.push(h)==ok);if(ok)ref.push_back(h);}else{assert(q.pop()==ref.front());ref.pop_front();}assert(q.size()==ref.size()&&q.empty()==ref.empty());if(i%7919==0){q.clear();ref.clear();}}
 while(!ref.empty()){assert(q.pop()==ref.front());ref.pop_front();}assert(!q.pop());std::cout<<"1,000,000 ring operations, capacity/overflow/reuse exact PASS\n";
}
