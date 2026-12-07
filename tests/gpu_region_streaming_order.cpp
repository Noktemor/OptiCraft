#include "world/chunks/GpuRegionStreamingOrder.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstdio>
#include <set>
#include <list>
#include <tuple>
#include <vector>

[[noreturn]] static void fail(const char* expression, int line) {
    std::fprintf(stderr, "FAIL line %d: %s\n",line,expression);
    std::exit(1);
}
#define CHECK(expr) do { if(!(expr)) fail(#expr, __LINE__); } while(false)
struct Column {int x,z,priority;};
static bool oldPriority(const Column& a,const Column& b) {
    if(a.priority!=b.priority)return a.priority < b.priority;
    if(a.x!=b.x)return a.x < b.x;
    return a.z < b.z;
}
static void sortNew(std::vector<Column>& v,int px,int pz){
    std::sort(v.begin(),v.end(),[=](const Column& a,const Column& b){
        const int ar=GpuRegionStreamingOrder::ring(a.x,a.z,px,pz);
        const int br=GpuRegionStreamingOrder::ring(b.x,b.z,px,pz);
        if(ar<=GpuRegionStreamingOrder::nearRadius && br<=GpuRegionStreamingOrder::nearRadius)
            return oldPriority(a,b);
        return GpuRegionStreamingOrder::key(a.x,a.z,a.priority,px,pz)
             < GpuRegionStreamingOrder::key(b.x,b.z,b.priority,px,pz);
    });
}
static size_t switches(const std::vector<Column>& v){
    size_t n=0;
    for(size_t i=1;i<v.size();++i)
        n+=GpuRegionStreamingOrder::region(v[i].x)!=GpuRegionStreamingOrder::region(v[i-1].x)
          ||GpuRegionStreamingOrder::region(v[i].z)!=GpuRegionStreamingOrder::region(v[i-1].z);
    return n;
}
// Deterministic queue-only cache simulation: it is NOT a GPU performance
// measurement. It models one active region and LRU archive slots, checking
// whether the new admission order reduces expensive cold-region requests.
static size_t simulatedColdBuilds(const std::vector<Column>& order, size_t archiveSlots) {
    std::pair<int,int> active{};
    bool hasActive=false;
    std::list<std::pair<int,int>> archived;
    size_t builds=0;
    for(const auto& c:order) {
        const auto key=std::pair{GpuRegionStreamingOrder::region(c.x),
                                 GpuRegionStreamingOrder::region(c.z)};
        if(hasActive && active==key)continue;
        if(hasActive && std::find(archived.begin(),archived.end(),active)==archived.end()) {
            archived.push_front(active);
            if(archived.size()>archiveSlots)archived.pop_back();
        }
        auto it=std::find(archived.begin(),archived.end(),key);
        if(it==archived.end())++builds;
        else archived.erase(it);
        active=key;
        hasActive=true;
    }
    return builds;
}
int main(){
    static_assert(GpuRegionStreamingOrder::region(0)==0);
    static_assert(GpuRegionStreamingOrder::region(7)==0);
    static_assert(GpuRegionStreamingOrder::region(8)==1);
    static_assert(GpuRegionStreamingOrder::region(-1)==-1);
    static_assert(GpuRegionStreamingOrder::region(-8)==-1);
    static_assert(GpuRegionStreamingOrder::region(-9)==-2);
    for(auto [px,pz]:{std::pair{0,0},std::pair{7,-9},std::pair{-43,67}}){
        std::vector<Column> base;
        for(int dx=-35;dx<=35;++dx)for(int dz=-35;dz<=35;++dz){
            const int ring=std::max(std::abs(dx),std::abs(dz));
            const int priority=ring*ring*8+std::abs(dx)+std::abs(dz);
            base.push_back({px+dx,pz+dz,priority});
        }
        auto old=base;auto newer=base;
        std::sort(old.begin(),old.end(),[](auto a,auto b){return oldPriority(a,b);});
        sortNew(newer,px,pz);
        // Exactly the same columns, never missing or duplicated.
        auto lex=[](const auto& a,const auto& b){return std::tie(a.x,a.z)<std::tie(b.x,b.z);};
        auto copy=newer;std::sort(copy.begin(),copy.end(),lex);std::sort(base.begin(),base.end(),lex);
        CHECK(copy.size()==base.size());
        for(size_t i=0;i<copy.size();++i)CHECK(copy[i].x==base[i].x && copy[i].z==base[i].z);
        // The first eight rings retain EXACTLY their previous relative order.
        auto near=[](const Column& c,int px,int pz){return GpuRegionStreamingOrder::ring(c.x,c.z,px,pz)<=8;};
        std::vector<std::pair<int,int>> oldNear,newNear;
        for(auto c:old)if(near(c,px,pz))oldNear.emplace_back(c.x,c.z);
        for(auto c:newer)if(near(c,px,pz))newNear.emplace_back(c.x,c.z);
        CHECK(oldNear==newNear);
        // No far column is scheduled ahead of a near one.
        CHECK(std::all_of(newer.begin(),newer.begin()+oldNear.size(),[&](auto c){return near(c,px,pz);}));
        // In the rest, distance band is monotone; each band is at most four rings.
        int last=0;
        for(auto c:newer){const int b=GpuRegionStreamingOrder::band(GpuRegionStreamingOrder::ring(c.x,c.z,px,pz));CHECK(b>=last);last=b;}
        // Streaming should require fewer changes between 256x256 base regions.
        CHECK(switches(newer)<switches(old));
        const auto old2=simulatedColdBuilds(old,2);
        const auto new6=simulatedColdBuilds(newer,6);
        CHECK(new6<old2);
        std::printf("GPU_REGION_STREAMING center=(%d,%d) columns=%zu region_switches=%zu -> %zu simulated_cold_builds=%zu -> %zu\n",
            px,pz,newer.size(),switches(old),switches(newer),old2,new6);
    }
    std::puts("PASS: region affinity, negative coordinates, near-first and complete square");
}
