#include "world/portals/Portal_Link_Registry.h"
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <new>
static int countdown=-1;
void* operator new(std::size_t n) {
    if(countdown==0) throw std::bad_alloc();
    if(countdown>0) --countdown;
    if(auto p=std::malloc(n?n:1))return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
static int total=0,passed=0;
static void check(bool b,const char* name){++total;passed+=b;if(!b)std::cout<<"FAIL "<<name<<'\n';}
static bool apply(Portal_Link_Registry& r,const Portal_Site& site,bool& world,bool allow=true){
#ifdef OLD_PORTAL_REGISTRY
    if(!allow)return false;
    world=true;
    r.remember(site);
    return true;
#else
    return r.remember_with_edit(site.dimension,site.origin,site.along_z,site.end_portal,[&]{if(!allow)return false;world=true;return true;});
#endif
}
static bool has(const Portal_Link_Registry& r,const Portal_Site& s){auto p=r.nearest(s.dimension,float(s.origin.x),float(s.origin.z),s.end_portal,0);return p&&p->origin==s.origin;}
static bool load(Portal_Link_Registry& r,std::istream& s){
#ifdef OLD_PORTAL_REGISTRY
    r.load(s);return true;
#else
    return r.load(s);
#endif
}
int main(){
    const Portal_Site initial{"overworld",{1,2,3},false,false};
    const Portal_Site site{std::string(80,'d'),{10,20,30},true,false};
    for(int fail=0;fail<20;++fail){
        Portal_Link_Registry r;r.remember(initial);bool world=false,ok=false;
        countdown=fail;try{ok=apply(r,site,world);}catch(const std::bad_alloc&){}countdown=-1;
        check(has(r,initial),"old link preserved");
        check(world==has(r,site)&&ok==world,"block and registry committed together");
        check(apply(r,site,world)&&has(r,site),"retry");
    }
    {Portal_Link_Registry r;bool world=false;check(!apply(r,site,world,false)&&!world&&!has(r,site),"rejected block transaction");}
    {Portal_Link_Registry r;r.remember(initial);bool world=false;countdown=0;bool ok=false;try{ok=apply(r,initial,world);}catch(...){}countdown=-1;check(ok&&world&&has(r,initial),"duplicate succeeds without allocation");}
    {Portal_Link_Registry r;r.remember(initial);std::stringstream s; r.save(s);Portal_Link_Registry copy;check(load(copy,s)&&has(copy,initial),"legacy text roundtrip");}
    for(const char* text:{"\"nether\" 9 9 9 0 0\n\"end\" 8", "\"nether\" 9 9 9 0 0\n\"\" 1 2 3 0 1", "\"nether\" 9 9 9 0 0\n\"end\" 1 2 3 2 0"}){
        Portal_Link_Registry r;r.remember(initial);std::istringstream s(text);bool ok=load(r,s);check(!ok&&has(r,initial),"malformed load preserves prior registry");
    }
    for(int fail=0;fail<20;++fail){Portal_Link_Registry r;r.remember(initial);std::ostringstream out;out<<std::quoted(site.dimension)<<" 10 20 30 1 0\n";std::istringstream in(out.str());bool ok=false;countdown=fail;try{ok=load(r,in);}catch(const std::bad_alloc&){}countdown=-1;check(ok?has(r,site)&&!has(r,initial):has(r,initial)&&!has(r,site),"load allocation failure atomicity");}
    {Portal_Link_Registry r;r.remember(initial);std::istringstream s(" \n");check(load(r,s)&&!has(r,initial),"empty registry valid");}
    {Portal_Link_Registry r;r.remember(initial);bool world=false;auto changed=initial;changed.along_z=true;check(apply(r,changed,world)&&r.nearest("overworld",1,3,false,0)->along_z,"update orientation after commit");}
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
