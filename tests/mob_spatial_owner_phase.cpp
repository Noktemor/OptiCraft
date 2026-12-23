#include "mobs/Mob_Spatial_Bins_Rebuild.h"
#include <cassert>
#include <memory>
#include <vector>
#include <algorithm>
#include <iostream>
struct Actor {
    struct Pos {float x,z;};
    int id; Pos p; bool dying=false,spider=false;
    bool is_dying()const{return dying;}
    Pos get_position()const{return p;}
};
int main(){
    std::vector<std::unique_ptr<Actor>> a;
    auto append=[&](int id,bool spider=false,bool dying=false,float x=0){
        a.push_back(std::make_unique<Actor>(Actor{id,{x,0},dying,spider}));
    };
    Mob_Spatial_Bins bins;
    const auto all=[](const Actor&){return true;};
    const auto spiders=[](const Actor& x){return x.spider;};
    auto ids=[&](float x,float radius){
        std::vector<int> out;
        bins.visit(x,0,radius,[&](size_t i){
            assert(i<a.size()&&a[i]&&!a[i]->dying);
            if(std::abs(a[i]->p.x-x)<=radius)out.push_back(a[i]->id);
            return false;
        });
        std::sort(out.begin(),out.end());return out;
    };
    append(1);append(2,true);append(3);append(4,true);
    rebuild_mob_bins(bins,a,spiders);assert((ids(0,7)==std::vector<int>{2,4}));
    a.erase(a.begin());a.pop_back(); // previous indices now stale/out of range
    rebuild_mob_bins(bins,a,all);assert((ids(0,7)==std::vector<int>{2,3}));
    a.erase(a.begin());append(5); // same count, different owners
    rebuild_mob_bins(bins,a,all);assert((ids(0,7)==std::vector<int>{3,5}));
    a[0]->dying=true;append(6,true);rebuild_mob_bins(bins,a,all);assert((ids(0,7)==std::vector<int>{5,6}));
    a.clear();rebuild_mob_bins(bins,a,all);assert(ids(0,7).empty());
    for(int i=0;i<240;++i)append(i,i%2==0,false,float(i*12));
    rebuild_mob_bins(bins,a,all);assert((ids(1200,7)==std::vector<int>{100}));
    a.erase(a.begin(),a.begin()+101);append(900,true,false,1200);
    rebuild_mob_bins(bins,a,all);assert((ids(1200,7)==std::vector<int>{900}));
    std::cout<<"PASS owner-phase index rebuilt after prune/wake, same-count replacement, death, reset and sorted path\n";
}
