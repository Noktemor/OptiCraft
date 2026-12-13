#include "mobs/Portal_Transfer.h"
#include <iostream>
#include <stdexcept>
#include <array>
struct Pet{int id;};using List=std::vector<std::unique_ptr<Pet>>;
static List make(int first,int n){List out;for(int i=0;i<n;++i)out.push_back(std::make_unique<Pet>(Pet{first+i}));return out;}
int main(){int total=0,passed=0;auto ck=[&](bool ok,const char* label){++total;passed+=ok;if(!ok)std::cerr<<"FAIL "<<label<<'\n';};
 for(int fault=0;fault<4;++fault){auto a=make(1,6),b=make(10,4);List sa,sb;auto pa=a.front().get(),pb=b.front().get();auto ac=a.capacity(),bc=b.capacity();bool ok=Portal_Transfer::stage_lists(a,b,sa,sb,[&]{if(fault==0)throw std::bad_alloc();a=make(100,2);if(fault==1)throw std::bad_alloc();b=make(200,3);if(fault==2)return false;return true;});ck(ok==(fault==3),"stage result");ck(a.size()==6&&b.size()==4&&a.front().get()==pa&&b.front().get()==pb,"source untouched");ck(a.capacity()==ac&&b.capacity()==bc,"source allocations retained");ck(ok?(sa.size()==2&&sb.size()==3):(sa.empty()&&sb.empty()),"staged batch all or nothing");if(ok){a.clear();b.clear();auto da=sa.front().get(),db=sb.front().get();a.swap(sa);b.swap(sb);ck(a.front().get()==da&&b.front().get()==db&&sa.empty()&&sb.empty(),"install prepared pets without reconstructing models");}}
 {auto a=make(1,1),b=make(2,1),sa=make(3,1);List sb;bool called=false;ck(!Portal_Transfer::stage_lists(a,b,sa,sb,[&]{called=true;return true;})&&!called&&a.front()->id==1&&sa.front()->id==3,"cannot replace unconsumed prepared pets");}
 {auto a=make(1,1),b=make(2,1);List sa,sb;ck(Portal_Transfer::stage_lists(a,b,sa,sb,[]{return true;})&&sa.empty()&&sb.empty()&&a.size()==1&&b.size()==1,"absent destination pet file yields empty batch");}
 std::cout<<"PORTAL DESTINATION PREPARATION "<<passed<<'/'<<total<<'\n';return total!=passed;
}
