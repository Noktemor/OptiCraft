#include "world/chunks/Chunk_Table.h"
#include "world/chunks/Chunk_Retirement_Scan.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <new>
#include <cassert>
#include <iostream>
#include <string_view>
#include <vector>

static bool fail_next=false;
void* operator new(std::size_t n){
    if(fail_next){fail_next=false;throw std::bad_alloc();}
    if(void* p=std::malloc(n))return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}

static int passed=0,total=0;
static void check(bool result,const char* what){
    ++total;passed+=result;
    std::cout<<(result?"PASS ":"FAIL ")<<what<<'\n';
}

static void add(Chunk_Table& table,Chunk_Slot_Pool& pool,int x) {
    table.insert_or_assign(x,0,0,Chunk_Ptr(pool.acquire(x),Chunk_Slot_Release{&pool}));
}

int main(int argc,char** argv){
    if(argc>1&&std::string_view(argv[1])=="set"){
        Chunk_Coord_Set s;for(int i=0;i<896;++i)assert(s.insert(i,0,0));
        fail_next=true;
        try{s.insert(896,0,0);assert(false);}catch(const std::bad_alloc&){}
        assert(s.size()==896);
        for(int i=0;i<896;++i)assert(s.contains(i,0,0));
        assert(s.insert(896,0,0) && s.size()==897);
        std::cout<<"set: 896 keys survived allocation failure and retry\n";
        return 0;
    }
    {
        Chunk_Slot_Pool pool(3600);Chunk_Table t;
        for(int i=0;i<3584;++i)add(t,pool,i);
        Chunk_Ptr next(pool.acquire(3584),Chunk_Slot_Release{&pool});
        fail_next=true;try{t.insert_or_assign(3584,0,0,std::move(next));assert(false);}catch(const std::bad_alloc&){}
        bool intact=bool(next)&&t.size()==3584;
        for(int i=0;i<3584;++i)intact&=t.find(i,0,0)==t.resident_at(i).chunk&&t.resident_at(i).key.x==i;
        check(intact,"3584 resident keys and incoming chunk survive rehash allocation failure");
        t.insert_or_assign(3584,0,0,std::move(next));
        intact=t.size()==3585;
        for(int i=0;i<3585;++i)intact&=t.resident_at(i).key.x==i&&t.resident_at(i).chunk==t.find(i,0,0);
        check(intact,"successful rehash preserves dense residency order and exact pointers");
        for(int i=0;i<3585;i+=3)t.erase(i,0,0);
        std::vector<bool> seen(3585);
        intact=t.size()==2390;
        for(std::size_t n=0;n<t.size();++n){
            const auto [key,chunk]=t.resident_at(n);
            if(key.x<0||key.x>=3585||key.x%3==0||seen[key.x]||!chunk||chunk->id!=key.x||chunk!=t.find(key.x,0,0))
                intact=false;
            else seen[key.x]=true;
        }
        check(intact,"swap erase and backward hash shifts keep a bijective dense index");
        add(t,pool,-9); add(t,pool,-9);
        check(t.size()==2391 && t.resident_at(t.size()-1).key.x==-9,
              "replacement does not add a duplicate residency entry");
        t.clear();
        check(t.empty()&&pool.in_use()==0,"clear releases pool slots and resets the index");
    }
    {
        Chunk_Slot_Pool pool(2);Chunk_Table t;
        Chunk_Ptr next(pool.acquire(19),Chunk_Slot_Release{&pool});
        fail_next=true;
        bool stopped=false;
        try{t.insert_or_assign(19,0,0,std::move(next));}catch(const std::bad_alloc&){stopped=true;}
        check(stopped&&next&&t.empty()&&!t.find(19,0,0),"dense index allocation failure leaves incoming ownership unchanged");
        t.insert_or_assign(19,0,0,std::move(next));
        check(t.size()==1&&t.resident_at(0).chunk==t.find(19,0,0),"retry after dense index failure publishes exactly once");
    }
    {
        Chunk_Slot_Pool pool(26000);Chunk_Table t;
        for(int i=0;i<25000;++i)add(t,pool,i-12500);
        Chunk_Retirement_Scan scan;
        using V=Chunk_Retirement_Scan::Visit;
        std::size_t probes=0,steps=0,peak=0,removed=0;
        bool more=true;
        while(more&&steps<100){
            auto r=scan.run({},2048,192,[&]{return t.size();},[&](std::size_t i){
                const int x=t.resident_at(i).key.x;
                if(x>=-7700)return V::Keep;
                return t.erase(x,0,0)?V::Removed:V::Deferred;
            });
            probes+=r.visited;peak=std::max(peak,r.visited);removed+=r.removed;more=r.more;++steps;
        }
        std::cout<<"BENCHMARK scenario=shrink residents=25000 outgoing=4800 probes="<<probes
                 <<" peak="<<peak<<" steps="<<steps<<'\n';
        check(!more&&t.size()==20200&&removed==4800,"budgeted retirement removes every outgoing chunk and no retained chunk");
        check(probes==25000&&peak<=2048,"one stable pass visits each resident once with bounded selection work");
    }
    {
        Chunk_Slot_Pool pool(60);Chunk_Table t;
        for(int i=0;i<30;++i)add(t,pool,i);
        Chunk_Retirement_Scan scan;
        using V=Chunk_Retirement_Scan::Visit;
        bool pinned=true,more=true,retained_pin=false;
        unsigned removed=0;
        for(int frame=0;more && frame<100;++frame){
            const int boundary=frame<2?5:21;
            if(frame==3)add(t,pool,-1); // late arrival appended during old pass
            if(frame==6)pinned=false;
            Chunk_Retirement_Scan::Window w{{boundary},nullptr};
            auto r=scan.run(w,3,2,[&]{return t.size();},[&](std::size_t i){
                const int x=t.resident_at(i).key.x;
                if(x>=boundary)return V::Keep;
                if(x==7&&pinned)return V::Deferred;
                return t.erase(x,0,0)?V::Removed:V::Deferred;
            });
            if(frame==5)retained_pin=t.contains(7,0,0);
            removed+=r.removed;more=r.more;
        }
        check(retained_pin&&!more&&removed==22&&t.size()==9&&!t.contains(-1,0,0),
              "moving window, late arrival and deferred pin drain without skipping swapped keys");
    }
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
    return passed==total?0:1;
}
