#include "world/fluids/Section_Fluid_Queue.h"
#include <map>
#include <random>
#include <iostream>
#include <limits>
#include <cstdlib>
#include <tuple>
using Key=glm::ivec3;
using Ref=std::map<std::tuple<int,int,int>,std::pair<uint64_t,uint64_t>>;
static size_t checks=0;
static void require(bool x){++checks;if(!x){std::cerr<<"FAIL check "<<checks<<'\n';std::exit(1);}}
static auto key(Key p){return std::tuple{p.x,p.y,p.z};}
static int sec(int x){return x/32-(x%32<0);}
static bool same(Key a,Key b){return a==b;}
int main(){
 Section_Fluid_Queue q; Ref ref;
 std::map<std::pair<uint64_t,uint64_t>,Key> order;
 uint64_t seq=0;
 auto add=[&](Key p,uint64_t due){++seq;auto it=ref.find(key(p));bool expected=it==ref.end()||it->second.first>due;
 require(q.schedule(p,due,seq)==expected);if(expected){if(it!=ref.end())order.erase(it->second);ref[key(p)]={due,seq};order[{due,seq}]=p;}require(q.size()==ref.size());};
 auto pop=[&](){require(q.empty()==order.empty());if(order.empty())return;auto [d,p]=*order.begin();auto top=q.top();require(top.due==d.first&&top.sequence==d.second&&same(top.position,p));auto e=q.pop();require(e.due==d.first&&e.sequence==d.second&&same(e.position,p));order.erase(order.begin());ref.erase(key(p));require(q.size()==ref.size());};
 auto retire=[&](Key s){size_t n=0;for(auto it=ref.begin();it!=ref.end();){auto [x,y,z]=it->first;if(s==Key(sec(x),sec(y),sec(z))){order.erase(it->second);it=ref.erase(it);++n;}else ++it;}require(q.retire_section(s)==n);require(q.size()==ref.size());};
 for(int i=0;i<32768;++i)add({-32+(i&31),-64+(i>>10),32+((i>>5)&31)},10+(i%17));
 require(q.section_count()==1);require(q.payload_bytes()<1024*1024);
 for(int i=0;i<32768;i+=7)add({-32+(i&31),-64+(i>>10),32+((i>>5)&31)},1);
 for(int i=0;i<10000;++i)pop();retire({-1,-2,1});require(q.empty());
 for(int x:{std::numeric_limits<int>::min(),-65,-64,-33,-32,-1,0,31,32,63,std::numeric_limits<int>::max()})add({x,x,x},7);
 while(!order.empty())pop();
 std::mt19937 rng(424);for(int i=0;i<150000;++i){int action=rng()%100;Key p(int(rng()%160)-80,int(rng()%64)-32,int(rng()%160)-80);if(action<85)add(p,rng()%100);else if(action<99)pop();else retire({sec(p.x),sec(p.y),sec(p.z)});}
 while(!order.empty())pop();require(q.empty()&&q.section_count()==0);
 auto cap=q.payload_bytes();for(int s=0;s<2000;++s){for(int i=0;i<512;++i)require(q.schedule({s*32+(i&31),-1,i>>5},s*3+i%10,++seq));require(q.retire_section({s,-1,0})==512);require(q.empty());}
 require(q.payload_bytes()<=cap+4096);q.clear();require(q.empty());std::cout<<checks<<" checks PASS, empty capacity="<<q.payload_bytes()<<" bytes\n";
}
