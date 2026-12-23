#include "world/chunks/Orgasm_Retention.h"
#include "world/chunks/Chunk_Retirement_Scan.h"
#include <cassert>
#include <iostream>
#include <vector>
using namespace Chunk_Residency;
int main(){
    using R=Retention;
    for(int d=0;d<=48;++d)for(int dy=0;dy<=12;++dy)
    for(bool within:{false,true})for(bool gpu:{false,true})
    for(bool modified:{false,true})for(bool grace:{false,true}){
        auto reason=retention_policy(within,dy,8,gpu,modified,d,6,grace);
        if(!within){assert(reason==R::Retire);continue;}
        if(dy>8){assert(reason==R::VerticalGrace);continue;}
        if(!gpu){assert(reason==R::Window);continue;}
        if(modified){assert(reason==R::Authored);continue;}
        assert(reason==(grace&&d<=8?R::GuardGrace:R::CheckStorage));
    }
    for(bool region:{false,true})for(bool saved:{false,true})
    for(bool known:{false,true})for(bool legacy:{false,true}){
        auto reason=storage_retention(region,saved,known,legacy);
        assert((reason==R::Retire)==(region&&!saved&&known&&!legacy));
    }
    // A pressure transition changes the bounded scanner policy without
    // discarding progress. Previously skipped grace residents are revisited.
    Chunk_Retirement_Scan scan;
    Chunk_Retirement_Scan::Window grace{{0,0,0,40,9,8,6,1}};
    auto pressured=grace;pressured.bounds[7]=0;
    std::vector<int> live(100,1);
    auto size=[&]{return live.size();};
    auto retire=[&](size_t i){live[i]=live.back();live.pop_back();return Chunk_Retirement_Scan::Visit::Removed;};
    auto a=scan.run(grace,40,32,size,[&](size_t){return Chunk_Retirement_Scan::Visit::Keep;});
    assert(a.visited==40&&a.more);
    for(int i=0;i<10&& !live.empty();++i)scan.run(pressured,40,32,size,retire);
    assert(live.empty());
    std::cout<<"retention classification, legacy unknown protection and pressure-induced rescan PASS\n";
}
