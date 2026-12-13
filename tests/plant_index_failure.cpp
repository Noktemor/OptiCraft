// Fault injection against actual plant managers, using the resident world test adapter.
#include <new>
#include <cstdlib>
#include <limits>
static long fail_after=-1;
void* operator new(std::size_t n) {
    if (fail_after>=0 && fail_after--==0) { fail_after=-1; throw std::bad_alloc(); }
    if (auto p=std::malloc(n?n:1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {return ::operator new(n);}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete[](void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
void operator delete[](void* p,std::size_t) noexcept {std::free(p);}
#define main resident_regression_main
#include "resident_plants.cpp"
#undef main
#include <set>
#include <tuple>
using Key=std::tuple<int,int,int>;
static std::set<Key> members(const Sapling_Manager& s,bool& unique){
    std::set<Key> all;std::istringstream in(s.serialize());int x,y,z,n,id;float a,b;
    unique=true;
    while(in>>x>>y>>z>>n>>a>>b>>id) for(int dz=0;dz<n;++dz) for(int dx=0;dx<n;++dx)
        unique &= all.emplace(x+dx,y,z+dz).second;
    unique &= all.size()==s.size();return all;
}
static bool valid(const Sapling_Manager& s,const std::set<Key>& expected){bool u;return members(s,u)==expected && u;}
static std::set<Key> square(int n){std::set<Key> o;for(int x=0;x<n;++x)for(int z=0;z<n;++z)o.emplace(x,2,z);return o;}
static void fault(long at,auto&& f){fail_after=at;try{f();}catch(const std::bad_alloc&){}fail_after=-1;}
#ifndef OPTICRAFT_PLANT_INDEX_HELPERS_ONLY
int main(){
    Chunk_Manager w;w.loaded.insert({0,0,0});w.loaded.insert({1,0,0});
    for(int f=0;f<12;++f){
        Resident_Plant_Map<int> m; m[{0,2,0}]=5;glm::ivec3 p{32,2,0};
        fault(f,[&]{m.try_emplace(p,9);});std::vector<glm::ivec3> active;m.resident_positions(w,active);
        bool ok=active.size()==m.size() && m.contains(p)==(std::find(active.begin(),active.end(),p)!=active.end());
        if(ok){m.try_emplace(p,9);m.resident_positions(w,active);ok=active.size()==2&&m.at(p)==9;m.erase(p);}
        check(ok,"spatial insertion fault and retry");
    }
    for(int f=0;f<80;++f){
        Sapling_Manager s;for(int x=0;x<2;++x)for(int z=0;z<2;++z)if(x!=1||z!=1)s.plant({x,2,z},Block_Types::Spruce_Sapling);
        auto want=square(2),old=want;old.erase({1,2,1});
        fault(f,[&]{s.plant({1,2,1},Block_Types::Spruce_Sapling);});
        bool ok=valid(s,want)||valid(s,old);
        if(ok){s.plant({1,2,1},Block_Types::Spruce_Sapling);ok=valid(s,want);}
        check(ok,"merge 2x2 fault and retry");
    }
    for(int f=0;f<100;++f){
        Sapling_Manager s;for(int x=0;x<3;++x)for(int z=0;z<3;++z)if(x!=2||z!=2)s.plant({x,2,z},Block_Types::Spruce_Sapling);
        auto want=square(3),old=want;old.erase({2,2,2});
        fault(f,[&]{s.plant({2,2,2},Block_Types::Spruce_Sapling);});
        bool ok=valid(s,want)||valid(s,old);
        if(ok){s.plant({2,2,2},Block_Types::Spruce_Sapling);ok=valid(s,want);}
        check(ok,"merge 3x3 fault and retry");
    }
    for(int f=0;f<100;++f){
        Sapling_Manager s;s.deserialize(sap_line(0,2,0,3));auto old=square(3),want=old;want.erase({1,2,1});
        fault(f,[&]{s.remove({1,2,1});});bool ok=valid(s,want)||valid(s,old);
        if(ok){s.remove({1,2,1});ok=valid(s,want);}
        check(ok,"split 3x3 fault and retry");
    }
    for(int f=0;f<40;++f){
        Sapling_Manager s;s.deserialize(sap_line(0,2,0,2));auto old=square(2);std::set<Key> want{{8,2,8},{9,2,8},{8,2,9},{9,2,9}};
        std::string data=sap_line(8,2,8,2);
        fault(f,[&]{s.deserialize(data);});check(valid(s,old)||valid(s,want),"sapling deserialize preserves complete state");
    }
    for(int f=0;f<30;++f){
        Crop_Manager c;fault(f,[&]{c.plant({1,2,1},Crop_Kind::Wheat);});auto data=c.serialize();
        bool crop=c.size()==1,soil=data.find("F 1 1 1 ")!=std::string::npos;
        check(crop==soil,"crop and soil admission atomic");
    }
    for(int f=0;f<40;++f){
        Crop_Manager c;c.deserialize("0 2 0 0 0 300\nF 0 1 0 0 100 0\n");auto old=c.serialize();
        std::string input="8 2 8 0 0 300\nF 8 1 8 0 100 0\n";Crop_Manager other;other.deserialize(input);auto want=other.serialize();
        fault(f,[&]{c.deserialize(input);});auto got=c.serialize();check(got==old||got==want,"crop deserialize preserves complete state");
    }
    {Sapling_Manager s;s.deserialize(sap_line(0,2,0,2)+sap_line(1,2,1,2));check(valid(s,square(2)),"overlapping saved groups rejected");}
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}

#endif
