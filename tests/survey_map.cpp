#include "world/survey/Survey_Map.h"
#include <cassert>
#include <sstream>

int main(){
    using namespace Survey_Map;
    assert(origin_for_world(0)==0&&origin_for_world(191)==0&&origin_for_world(192)==48);
    assert(origin_for_world(-1)==-48&&origin_for_world(-192)==-48&&origin_for_world(-193)==-96);
    Store next;
    const auto id1=next.stage_id();
    auto* first=next.try_create(0,-12,12);
    assert(first&&id1==1&&first->origin_x==-48&&first->origin_z==0);
    auto* second=next.try_create(2,202,170);
    assert(second&&second->id==2&&second->dimension==2&&second->origin_x==48);
    unsigned reads=0;
    const auto colors=[&](int x,int z)->uint32_t{++reads;return (x&1)?uint32_t(z+0xffff00):0u;};
    assert(!Store::survey(*first,2,-12,36,120,colors)&&reads==0);
    assert(Store::survey(*first,0,-12,36,32,colors));
    assert(reads<=32);
    const auto copy=first->colors;
    assert(!Store::survey(*first,0,20000,20000,32,colors)&&first->colors==copy);
    assert(std::count(copy.begin(),copy.end(),0u)>0);
    std::stringstream file;assert(next.save(file));
    Store restored;assert(restored.open(file));
    assert(restored.find(id1)->colors==copy&&restored.find(2)->dimension==2&&restored.stage_id()==3);
    std::string truncated=file.str();truncated.pop_back();std::istringstream bad(truncated);
    assert(!restored.open(bad)&&restored.size()==2&&restored.find(1)->colors==copy);
    std::istringstream trailing(file.str()+"x");
    assert(!restored.open(trailing)&&restored.size()==2);
    for(unsigned i=2;i<max_maps;++i)assert(restored.try_create(0,100,100));
    assert(!restored.try_create(0,0,0)&&restored.stage_id()==0);
}
