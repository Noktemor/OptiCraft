#include "mobs/Wild_Mob_Save.h"
#include <chrono>
#include <iostream>
#include <sstream>
#include <random>
using namespace Wild_Mob_Save;
#define CHECK(x) do{if(!(x)){std::cerr<<"failed line "<<__LINE__<<": "<<#x<<'\n';std::exit(1);}}while(0)
static Record record(int x,int z,int n=0){
    Record r;r.position={float(x*64+n%10),64.f,float(z*64+n%10)};r.hp=10.f+n%5;
    r.yaw=float(n)*.13f;r.custom_name="mob"+std::to_string(n);return r;
}
static std::string snapshot(const Store& s,int version,bool cache,bool link=true){
    std::ostringstream o;
    if(cache)s.save_sleeping(o,version,[=](const Record&){return link;},true);
    else s.each([&](const Record& r){if(r.compound_id&&!link){auto copy=r;copy.compound_id=0;write(o,copy,version);}else write(o,r,version);});
    CHECK(o.good());CHECK(!s.count()||o.precision()==9);return o.str();
}
static void exact(const Store& s,int version=13,bool link=true){
    const auto old=snapshot(s,version,false,link);
    CHECK(old==snapshot(s,version,true,link));CHECK(old==snapshot(s,version,true,link));
    CHECK(s.cached_region_capacity()<=Row_Detail::region_cache_limit);
    CHECK(s.cached_region_count()<=Row_Detail::region_cache_entries);
}
static Record spider(int x,uint64_t id){
    auto r=record(x,0);r.group=Group::Hostile;r.kind=spider_kind_id;r.compound_id=id;return r;
}
static Record rider(int x,uint64_t id){auto r=spider(x,id);r.kind=skeleton_kind_id;return r;}
struct Comma:std::numpunct<char>{char do_decimal_point()const override{return ',';}};
int main(){
    Store s;
    for(int x=-5;x<=5;++x)for(int n=0;n<5;++n)s.add(record(x,0,n));
    CHECK(s.count()==55);exact(s);CHECK(s.cached_region_count()==11);
    s.add(record(0,0,10));CHECK(s.cached_region_count()==10);exact(s);
    const auto first=snapshot(s,13,false);
    CHECK(s.wake({0,64,0},0,1,[](const Record&){return false;})==1);
    CHECK(s.cached_region_count()==10);CHECK(first!=snapshot(s,13,false));exact(s);
    CHECK(s.wake({0,64,0},0,1,[](const Record&){return true;})==1);exact(s);
    s.remove_if([](const Record& r){return r.position.x<0;});exact(s);
    const auto before=s.cached_region_count();s.remove_if([](const Record&){return false;});CHECK(s.cached_region_count()==before);
    CHECK(s.add_compound_pair(spider(0,99),rider(1,99)));exact(s,13);exact(s,13,false);
    CHECK(snapshot(s,13,false,true)!=snapshot(s,13,false,false));
    s.unlink_compound(99);exact(s);CHECK(snapshot(s,13,false,true)==snapshot(s,13,false,false));
    for(int version=9;version<=13;++version)exact(s,version);
    CHECK(s.add_compound_pair(spider(0,42),rider(0,42)));exact(s);s.clear_compounds();exact(s);
    CHECK(s.add_compound_pair(spider(0,43),rider(0,43)));
    CHECK(s.wake_compound({0,64,0},10,[](const Record&,const Record&){return true;}));exact(s);
    auto check_stream=[&](auto prep){
        std::ostringstream a,b;prep(a);prep(b);s.save_sleeping(a,13,[](const Record&){return true;},false);
        s.save_sleeping(b,13,[](const Record&){return true;},true);CHECK(a.str()==b.str());CHECK(a.precision()==b.precision());
    };
    check_stream([](auto& o){o.imbue(std::locale(std::locale::classic(),new Comma));});
    check_stream([](auto& o){o<<std::hex<<std::showbase;});
    check_stream([](auto& o){o<<std::fixed<<std::setw(10);});
    check_stream([](auto& o){o<<std::setprecision(3);});
    Store clone=s;CHECK(!clone.cached_region_count());exact(clone);CHECK(snapshot(s,13,false)==snapshot(clone,13,true));
    Store moved=std::move(clone);CHECK(clone.cached_region_capacity()==0);exact(moved);
    clone=s;CHECK(!clone.cached_region_count());exact(clone);
    moved.clear();CHECK(!moved.cached_region_count()&&!moved.cached_region_capacity());exact(moved);
    std::istringstream in(std::string(v13_magic)+"\n"+snapshot(s,13,false));moved.load(in);CHECK(moved.count()==s.count());exact(moved);
    CHECK(snapshot(moved,13,true)==snapshot(s,13,false));
    Store huge;
    for(int i=0;i<50;++i){auto r=record(0,0,i);r.effects=std::string(3000,'x');huge.add(r);}
    exact(huge);CHECK(!huge.cached_region_count());
    auto saddled=record(2,2);saddled.pig_saddle=Pig_Saddle::Worn;huge.add(saddled);exact(huge,13);
    std::ostringstream invalid;huge.save_sleeping(invalid,10,[](const Record&){return true;});CHECK(invalid.fail());
    std::ostringstream invalid_old;huge.each([&](const Record& r){write(invalid_old,r,10);});
    CHECK(invalid_old.fail()&&invalid_old.str()==invalid.str()&&invalid_old.precision()==invalid.precision());
    // Mixed order, removals, failed wakes and version churn across the same store.
    std::mt19937 rng(320383);Store random;
    for(int i=0;i<800;++i){
        int x=int(rng()%21)-10,z=int(rng()%21)-10;
        switch(rng()%5){
        case 0:case 1:case 2: random.add(record(x,z,i));break;
        case 3: random.wake({float(x*64),64,float(z*64)},0,1,[&](const Record&){return bool(rng()%2);});break;
        case 4: random.remove_if([&](const Record& r){return key(r.position)==Key{x,z};});break;
        }
        exact(random,9+int(rng()%5));
    }
    Store many;
    for(int i=0;i<500;++i)for(int j=0;j<4;++j)many.add(record(i-250,0,j));
    exact(many);CHECK(many.cached_region_count()==256);
    Store capacity;
    for(int i=0;i<200;++i){auto r=record(i,0);r.effects=std::string(4096,'y');capacity.add(r);}
    exact(capacity);CHECK(capacity.cached_region_count()<200);
    // Repeated checkpoints with one mutation among 128 sleeping regions.
    Store bench;
    for(int x=0;x<128;++x)for(int n=0;n<12;++n)bench.add(record(x,0,n));
    exact(bench);
    for(int mode:{0,1,1,0}){
        std::vector<double> times;
        for(int n=0;n<40;++n){
            bench.wake({0,64,0},0,1,[](const Record&){return false;});
            const auto start=std::chrono::steady_clock::now();auto output=snapshot(bench,13,mode!=0);
            times.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count());
            CHECK(!output.empty());
        }
        std::sort(times.begin(),times.end());std::cout<<"BENCH "<<mode<<" rows "<<bench.count()<<" us "<<times[20]<<" capacity "<<bench.cached_region_capacity()<<" entries "<<bench.cached_region_count()<<"\n";
    }
    std::cout<<"Exact rows, mutations, dynamic compound, versions, copy, move, capacity and fallback PASS\n";
}
