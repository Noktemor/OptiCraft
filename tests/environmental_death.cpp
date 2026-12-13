#include "mobs/Aquatic_Mob.h"
#include "mobs/Environmental_Death.h"
#include <iostream>
#include <cstdlib>
#include <optional>
#include <new>
static int fail_after=-1;
void* operator new(size_t n){if(fail_after==0)throw std::bad_alloc();if(fail_after>0)--fail_after;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p)noexcept{std::free(p);}void operator delete(void* p,size_t)noexcept{std::free(p);}
using namespace Environmental_Death;
using B=Block_Types;
// Baseline adapters reproduce the former failure/commit order from Mobs_Update
// and the former interpretation of a missing voxel as a negative fit.
template<class Read> Water_Space water(glm::vec3 p,const Aquatic::Stats& st,Read&& read){
#ifdef BASELINE
 return Aquatic::fits(p,st,[&](int x,int y,int z){return read(x,y,z)==B::Water;})?Water_Space::Wet:Water_Space::Dry;
#else
 return Aquatic::water_space(p,st,read);
#endif
}
int breath(Liquid_Physics::Breath& b,float dt,bool known,bool wet){
#ifdef BASELINE
 return b.tick(dt,known&&wet,Config::breath_max_seconds);
#else
 return b.tick_resident(dt,known,wet,Config::breath_max_seconds);
#endif
}
struct Mob_Test{int id;};
template<class Factory> bool split(std::vector<std::unique_ptr<Mob_Test>>& v,Factory&& factory){
#ifdef BASELINE
 std::vector<std::unique_ptr<Mob_Test>> staged;
 try{for(unsigned i=0;i<2;++i){auto c=factory(i);if(c)staged.push_back(std::move(c));}v.erase(v.begin());for(auto& c:staged)v.push_back(std::move(c));return true;}catch(const std::bad_alloc&){return false;}
#else
 if(!publish_split(v,2,factory))return false;
 v.erase(v.begin());return true;
#endif
}
int main(){int pass=0,total=0;auto ck=[&](bool b,const char* m){++total;pass+=b;if(!b)std::cout<<"FAIL "<<m<<'\n';};
 const auto st=Aquatic::get(Aquatic::Kind::GiantJellyfish);const glm::vec3 pos(16.f,32.f,-16.f);
 auto wet=[](int,int,int){return std::optional<B>(B::Water);};auto dry=[](int,int,int){return std::optional<B>(B::Air);};
 ck(water(pos,st,wet)==Water_Space::Wet,"fully resident water");ck(water(pos,st,dry)==Water_Space::Dry,"fully resident dry space");
 for(int dir=0;dir<6;++dir){auto missing=[&](int x,int y,int z)->std::optional<B>{if((dir==0&&x<16)||(dir==1&&x>16)||(dir==2&&y==32)||(dir==3&&y>32)||(dir==4&&z<-16)||(dir==5&&z>-16))return {};return B::Water;};
  const auto sp=water(pos,st,missing);ck(sp==Water_Space::Unknown,"unknown face");float elapsed=2.f;bool died=false;for(int i=0;i<100;++i)died|=dry_tick(elapsed,.25f,sp);ck(!died&&elapsed==2.f,"streaming never kills or advances timer");}
 {float e=0;ck(!dry_tick(e,2.75f,Water_Space::Dry)&&e==2.75f,"real dry timer");ck(dry_tick(e,.25f,Water_Space::Dry),"three second death");dry_tick(e,.1f,Water_Space::Wet);ck(e==0,"water recovery");}
 for(int i=0;i<8;++i){Liquid_Physics::Breath b;b.air=float(i);b.drown_timer=.5f;int n=breath(b,1.f,false,false);ck(n==0&&b.air==float(i)&&b.drown_timer==.5f,"unknown head freezes breath");}
 {Liquid_Physics::Breath b;b.air=2;breath(b,1,true,true);ck(b.air==1,"water consumes air");breath(b,1,true,false);ck(b.air>1&&b.drown_timer==0,"resident air restores breath");}
 for(int n=0;n<8;++n){std::vector<std::unique_ptr<Mob_Test>> v;v.reserve(1);v.push_back(std::make_unique<Mob_Test>(Mob_Test{0}));auto factory=[](unsigned i){return std::make_unique<Mob_Test>(Mob_Test{int(i)+1});};fail_after=n;bool ok=split(v,factory);fail_after=-1;ck(ok?(v.size()==2&&v[0]->id==1&&v[1]->id==2):(v.size()==1&&v[0]->id==0),"split atomic under allocation failure");if(!ok&&v.size()==1&&v[0]->id==0)ok=split(v,factory);ck(ok&&v.size()==2&&v[0]->id==1&&v[1]->id==2,"retry exact offspring");}
 {std::vector<std::unique_ptr<Mob_Test>> v;v.push_back(std::make_unique<Mob_Test>(Mob_Test{0}));ck(split(v,[](unsigned i)->std::unique_ptr<Mob_Test>{return i?nullptr:std::make_unique<Mob_Test>(Mob_Test{1});})&&v.size()==1&&v[0]->id==1,"confirmed blocked child follows existing rule");}
 std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;}
