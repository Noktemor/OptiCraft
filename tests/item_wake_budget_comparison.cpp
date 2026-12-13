// Compile against either the previous or current real Store header.
#ifndef WAKE_HEADER
#define WAKE_HEADER "entities/items/Dropped_Item_Residency.h"
#endif
#include WAKE_HEADER
#include <iostream>
struct Item { glm::vec3 position{}; int id=0; };
// No disk access in this RAM-only comparison.
struct Codec {
    static bool read(std::istream&,Item&){return false;}
    static bool write(std::ostream&,const Item&){return false;}
    static bool equal(const Item&,const Item&){return true;}
};
int main(){
    using namespace Dropped_Item_Residency;
    Store<Item,Codec> store;
    std::vector<Item> active;
    for(int i=0;i<10000;++i)active.push_back({{32,1,0},i});
    active.push_back({{64,1,0},10000});
    store.park(active,[](const Key&){return false;},[](const Item&){return true;});
    size_t peak=0,calls=0;bool ready=false;
    while(!ready&&calls<100){
        const auto n=active.size();
        ready=store.wake_async(active,2,[](const Key&){return true;},[](auto&& visit){visit(Key{1,0,0});visit(Key{2,0,0});});
        peak=std::max(peak,active.size()-n);++calls;
        if(active.size()+store.size()!=10001)return 2;
    }
    std::cout<<"PEAK "<<peak<<" CALLS "<<calls<<" TOTAL "<<active.size()<<" REMAINING "<<store.size()<<'\n';
    return !ready;
}
