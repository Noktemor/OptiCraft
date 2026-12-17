#include "world/lighting/Local_Block_Light_Cache.h"
#include <iostream>
#include <queue>
#include <random>
#include <cassert>
using namespace Local_Block_Light_Cache;
constexpr size_t N=32;
static size_t checks=0;
static void check(bool ok,const char* name){++checks;if(!ok){std::cerr<<"FAIL "<<name<<'\n';std::exit(1);}}
// Independent priority-queue oracle; no shared bit masks or wave code.
static std::vector<uint8_t> oracle(const std::vector<uint16_t>& ids,size_t nx,const std::array<bool,5>& t,const std::array<uint8_t,5>& e,std::vector<uint8_t> values={}){
    if(values.empty()){values.resize(ids.size());for(size_t i=0;i<ids.size();++i)values[i]=e[ids[i]];}
    std::priority_queue<std::pair<uint8_t,size_t>> q;
    for(size_t i=0;i<ids.size();++i)if(values[i])q.emplace(values[i],i);
    while(!q.empty()){
        auto [v,i]=q.top();q.pop();if(v!=values[i]||v<=1)continue;
        auto visit=[&](size_t j){if(t[ids[j]]&&values[j]<v-1){values[j]=v-1;q.emplace(v-1,j);}};
        const auto x=i%nx,z=i/nx%N,y=i/(nx*N);
        if(x)visit(i-1);if(x+1<nx)visit(i+1);if(z)visit(i-nx);if(z+1<N)visit(i+nx);if(y)visit(i-nx*N);if(y+1<N)visit(i+nx*N);
    }return values;
}
int main(){
    const std::array<bool,5> t{true,false,true,false,true};const std::array<uint8_t,5> e{0,0,15,12,1};
    const std::array<uint16_t,5> palette{0,1,2,3,4};std::mt19937 rng(5012);
    Chunk_Light_Grid direct;direct.fill_sky(15);
    auto sky=Initial_Sky_Cache::encode({{1,2,3,4,5,6,7,8},"test"},palette,t,direct);
    std::array<uint16_t,count> ids{};Levels levels{},restored{};
    for(int mode=0;mode<6;++mode)for(int k=0;k<10;++k){
        for(size_t i=0;i<count;++i)ids[i]=mode==0?0:mode==1?2:mode==2?(i==16384?3:0):mode==3?(rng()%7==0?3:rng()%2):mode==4?rng()%5:(rng()%5==0?1:0);
        if(mode==5)ids[31+k*1024]=2;
        solve(ids,t,e,levels);const auto expected=oracle({ids.begin(),ids.end()},N,t,e);
        check(std::equal(levels.begin(),levels.end(),expected.begin()),"local wave vs scalar");
        auto bytes=encode_local(k%2?sky:Snapshot{},palette,t,e,levels);Parts p;
        check(bytes&&split(*bytes,p)&&restore_local(p,palette,t,e,restored)&&restored==levels,"disk codec roundtrip");
        auto changed=e;changed[2]=14;check(!restore_local(p,palette,t,changed,restored)&&restored==levels,"emission invalidation");
        auto transparent=t;transparent[1]=true;check(!restore_local(p,palette,transparent,e,restored)&&restored==levels,"transparency invalidation");
        auto grid=direct;grid.assign_local_block_levels(levels);std::array<uint8_t,count> packed;grid.unpack(packed.data());
        bool ok=true;for(size_t i=0;i<count;++i)ok&=packed[i]==uint8_t(240|levels[i]);check(ok,"merge preserves sky");
        auto broken=*bytes;broken.pop_back();Parts bp;check(!split(broken,bp)||!restore_local(bp,palette,t,e,restored),"truncated envelope");
    }
    // Two chunks, independently cached. A boundary reconciliation from their
    // local fixed points must give the same result as one full-domain solve.
    for(int mode=0;mode<12;++mode){
        std::vector<uint16_t> full(count*2);for(auto& id:full)id=rng()%13==0?1:0;
        full[(16*N+16)*64+30]=2;full[(15*N+16)*64+33]=3;
        if(mode&1)full[(16*N+16)*64+31]=1;
        for(int j=0;j<mode*3;++j)full[rng()%full.size()]=2;
        std::vector<uint8_t> initial(full.size());
        for(size_t side=0;side<2;++side){
            for(size_t y=0;y<N;++y)for(size_t z=0;z<N;++z)for(size_t x=0;x<N;++x)ids[(y*N+z)*N+x]=full[(y*N+z)*64+side*N+x];
            solve(ids,t,e,levels);auto bytes=encode_local({},palette,t,e,levels);Parts p;
            check(bytes&&split(*bytes,p)&&restore_local(p,palette,t,e,restored),"two chunk local cache");
            for(size_t y=0;y<N;++y)for(size_t z=0;z<N;++z)for(size_t x=0;x<N;++x)initial[(y*N+z)*64+side*N+x]=restored[(y*N+z)*N+x];
        }
        check(oracle(full,64,t,e,initial)==oracle(full,64,t,e),"boundary composition exact");
    }
    levels.fill(15);auto uniform=encode_local({},palette,t,e,levels);check(uniform&&uniform->size()==38,"uniform envelope bytes");
    for(size_t i=0;i<count;++i)levels[i]=i&15;auto dense=encode_local({},palette,t,e,levels);check(dense&&dense->size()==16+20+1+16384,"nibble dense bound");
    check(!has_emitter(std::array<uint16_t,2>{0,1},e),"no emitter fast path");
    std::cout<<"RESULT "<<checks<<'/'<<checks<<" passed\n";
}
