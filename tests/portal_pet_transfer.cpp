#include "mobs/Portal_Transfer.h"
#include <cstdlib>
#include <iostream>
#include <cassert>
#include <new>
#include <set>
#include <array>
static int fail_after=-1;
void* operator new(std::size_t n) {
    if(fail_after==0)throw std::bad_alloc{};
    if(fail_after>0)--fail_after;
    if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc{};
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
struct Pet {int id; bool follows; int hp; int position;};
using List=std::vector<std::unique_ptr<Pet>>;
static auto selected=[](const auto& a) noexcept{return a->follows;};
static auto detach=[](auto*) noexcept{};
static int checks=0;
void check(bool b){++checks;if(!b){std::cerr<<"FAIL "<<checks<<'\n';std::exit(1);}}
List make(int first,int n){List a;for(int i=0;i<n;++i)a.push_back(std::make_unique<Pet>(Pet{first+i,i%2==0,17,first+i}));return a;}
void verify(const List& a,const List& b,int first,int n){std::set<int> ids;for(auto* list:{&a,&b})for(auto& p:*list){check(bool(p));check(p->hp==17);check(p->position==p->id);check(ids.insert(p->id).second);}check(ids.size()==std::size_t(n));for(int i=0;i<n;++i)check(ids.count(first+i)==1);}
int main(){
    for(int failure=0;failure<=2;++failure){
        auto a=make(0,12), h=make(100,10);List ap,hp;
        std::array<Pet*,12> identity{};for(int i=0;i<12;++i)identity[i]=a[i].get();
        bool ok=false;fail_after=failure;
        try{Portal_Transfer::prepare(ap,a,selected);Portal_Transfer::prepare(hp,h,selected);Portal_Transfer::extract_prepared(ap,a,selected,detach);Portal_Transfer::extract_prepared(hp,h,selected,detach);ok=true;}catch(const std::bad_alloc&){}fail_after=-1;
        check(ok==(failure==2));check(a.size()==(ok?6:12));check(h.size()==(ok?5:10));verify(a,ap,0,12);verify(h,hp,100,10);
        // Source disk failure: original capacity is sufficient, even if allocator is dead.
        fail_after=0;Portal_Transfer::append_prepared(a,ap);Portal_Transfer::append_prepared(h,hp);fail_after=-1;
        check(ap.empty()&&hp.empty());check(a.size()==12&&h.size()==10);for(auto& p:a)check(p.get()==identity[p->id]);
    }
    for(int failure=0;failure<=2;++failure){
        auto a=make(0,12),h=make(100,10);List ap,hp,da,dh;
        Portal_Transfer::prepare(ap,a,selected);Portal_Transfer::prepare(hp,h,selected);
        Portal_Transfer::extract_prepared(ap,a,selected,detach);Portal_Transfer::extract_prepared(hp,h,selected,detach);
        bool ok=false;fail_after=failure;
        try{Portal_Transfer::reserve_arrival(da,ap);Portal_Transfer::reserve_arrival(dh,hp);ok=true;}catch(const std::bad_alloc&){}fail_after=-1;
        check(ok==(failure==2));check(ap.size()==6&&hp.size()==5&&da.empty()&&dh.empty());
        Portal_Transfer::reserve_arrival(da,ap);Portal_Transfer::reserve_arrival(dh,hp);
        fail_after=0;Portal_Transfer::append_prepared(da,ap);Portal_Transfer::append_prepared(dh,hp);fail_after=-1;
        check(ap.empty()&&hp.empty());verify(a,da,0,12);verify(h,dh,100,10);
    }
    // No ownership limit: 8192 travelling pets, no allocations during detach/append.
    auto large=make(0,16384);List batch,target;Portal_Transfer::prepare(batch,large,selected);
    fail_after=0;Portal_Transfer::extract_prepared(batch,large,selected,detach);fail_after=-1;
    check(batch.size()==8192&&large.size()==8192);Portal_Transfer::reserve_arrival(target,batch);
    fail_after=0;Portal_Transfer::append_prepared(target,batch);fail_after=-1;check(batch.empty()&&target.size()==8192);
    std::cout<<checks<<" checks passed\n";
}
