#include "mobs/Wild_Mob_Save.h"
#include "mobs/Environmental_Death.h"
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <new>
#include <cstdlib>
using namespace Wild_Mob_Save;
static int fail_after=-1;
void* operator new(std::size_t n){if(fail_after==0)throw std::bad_alloc();if(fail_after>0)--fail_after;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p)noexcept{std::free(p);}void operator delete(void* p,std::size_t)noexcept{std::free(p);}
constexpr Group pending=Group(5);
Record intent(glm::vec3 p,unsigned tier){Record r;r.group=pending;r.kind=6;r.position=p;r.tier=tier;return r;}
enum class Hostile_Kind{Slime};
struct Chunk_Manager{bool loaded=true,blocked=false;int missing_x=999999;int model_fail=-1;};
static const Chunk_Manager* model_world=nullptr;static int models=0;
std::optional<Block_Types> aquatic_block(const Chunk_Manager& c,int x,int,int){if(!c.loaded||x==c.missing_x)return {};return Block_Types::Air;}
struct Stats{float width=.7f,height=.7f;};Stats hostile_stats(Hostile_Kind,unsigned){return {};}
namespace Hostile_Extras{unsigned child_count(unsigned n){return n?2:0;}}
struct Hostile_Mob{
 glm::vec3 pos{};unsigned tier=2;bool dying=false,split=false,owned=false,trusted=false;Pets::State pet{};
 Hostile_Mob()=default;Hostile_Mob(Hostile_Kind,const char*,glm::vec3 p,unsigned t):pos(p),tier(t){}
 glm::vec3 get_position()const{return pos;}unsigned slime_tier()const{return tier;}
 bool fits_at(glm::vec3,const Chunk_Manager& c)const{return !c.blocked;}
 bool load_model(){return models++!=model_world->model_fail;}void alert(glm::vec3){}
 bool is_dying()const{return dying;}bool splits_on_death()const{return split;}bool is_tamed()const{return false;}
};
Record wild_record(const Hostile_Mob& m){Record r;r.group=Group::Hostile;r.kind=6;r.tier=m.tier;r.position=m.pos;r.hp=m.dying?0:10;return r;}
struct Mobs_Update{Store m_sleeping_wild;std::vector<std::unique_ptr<Hostile_Mob>> m_hostiles,m_pigs,m_cows,m_sheep,m_chickens,m_horses,m_aquatic;void save_wild(std::ostream&)const;};
#include "slime_split_routes.inc"
int main(){int pass=0,total=0;auto ck=[&](bool b,const char* m){++total;pass+=b;if(!b)std::cout<<"FAIL "<<m<<'\n';};
 glm::vec3 p(-.1f,32,64.125f);Chunk_Manager world;model_world=&world;
 for(unsigned t=1;t<=2;++t){auto r=intent(p,t);ck(valid(r),"valid dead split intent");std::stringstream ss;ss<<magic<<'\n';write(ss,r);Store s;s.load(ss);ck(s.count()==1,"intent round trip");bool exact=false;s.each([&](const Record& x){exact=x.group==pending&&x.hp==0&&x.tier==t&&x.position==p;});ck(exact,"exact position and tier");
  Mobs_Update m;auto parent=std::make_unique<Hostile_Mob>();parent->pos=p;parent->tier=t;parent->dying=parent->split=true;m.m_hostiles.push_back(std::move(parent));std::stringstream snap;m.save_wild(snap);Store restored;restored.load(snap);ck(restored.count()==1,"actual save_wild preserves active dead intent");
  std::vector<std::unique_ptr<Hostile_Mob>> children;auto wake=[&](const Record& x){models=0;return publish_slime_split(children,x.tier,x.position,p,world);};world.loaded=false;restored.wake(p,64,16,wake);ck(restored.count()==1&&children.empty(),"unloaded target retains intent");world.loaded=true;world.missing_x=-1;restored.wake(p,64,16,wake);ck(restored.count()==1&&children.empty(),"missing child cell retains intent");world.missing_x=999999;world.model_fail=1;restored.wake(p,64,16,wake);ck(restored.count()==1&&children.empty(),"second model failure publishes neither child");world.model_fail=-1;restored.wake(p,64,16,wake);ck(restored.count()==0&&children.size()==2,"retry publishes exactly two children");ck(children.size()==2&&children[0]->tier==t-1&&children[1]->tier==t-1,"child tier preserved");restored.wake(p,64,16,wake);ck(children.size()==2,"no duplicate on subsequent wake");
  std::stringstream next;next<<magic<<'\n';for(auto& c:children)write(next,wild_record(*c));restored.load(next);ck(restored.count()==2,"postcommit checkpoint contains children only");
 }
 {auto r=intent(p,0);ck(!valid(r),"tier zero rejected");r.tier=3;ck(!valid(r),"tier three rejected");r.tier=2;r.kind=0;ck(!valid(r),"non slime rejected");r.kind=6;r.hp=1;ck(!valid(r),"live pending parent rejected");r.hp=0;r.position.x=std::numeric_limits<float>::infinity();ck(!valid(r),"nonfinite rejected");r=intent(p,2);r.group=Group::Hostile;ck(!valid(r),"dead ordinary hostile rejected");}
 {
  // Historical layouts: do not remove fields from the current writer to
  // synthesize them, since a new suffix would then break the old fixtures.
  const auto row=[&](unsigned group,int version){
   std::ostringstream out;out<<group<<" 0 0 "<<p.x<<' '<<p.y<<' '<<p.z
      <<" 10 0 0 0 0 0 0 0 1 0 360 0 0 0 \"\"";
   if(version>=2)out<<" 0"; // trusted
   if(version>=3)out<<" 0 0 0 0 0 0"; // equipment IDs
   if(version>=6)out<<" 0 0 0 0 0"; // leash
   if(version>=7)out<<" -"; // no extra armor state
   return out.str();
  };
  for(int v=1;v<=7;++v){
   std::stringstream src;src<<"OC_WILD_"<<v<<'\n'<<row(unsigned(Group::Hostile),v)<<'\n';
   Store store;store.load(src);ck(store.count()==1,"legacy living record loads");
  }
  std::stringstream old;old<<"OC_WILD_3\n"<<row(unsigned(Group::PendingSplit),3)<<'\n';
  Store s3;s3.load(old);ck(s3.count()==0,"old format rejects pending group");
 }
 {Store s;auto r=wild_record(Hostile_Mob{});r.position=p;s.add(r);try{s.wake(p,64,16,[](const Record&)->bool{throw std::bad_alloc();});}catch(const std::bad_alloc&){}ck(s.count()==1,"wake exception retains original record");}
 {Store s;for(int i=0;i<40;++i){auto r=wild_record(Hostile_Mob{});r.position=p;s.add(r);}auto n=s.wake(p,64,3,[](const Record&){return false;});ck(n==3&&s.count()==40,"retry budget retains all records");}
 for(int n=0;n<5;++n){std::vector<std::unique_ptr<Hostile_Mob>> children;models=0;fail_after=n;bool ok=publish_slime_split(children,2,p,p,world);fail_after=-1;ck(ok?children.size()==2:children.empty(),"allocation failure atomic");if(!ok){models=0;ok=publish_slime_split(children,2,p,p,world);}ck(ok&&children.size()==2,"allocation retry exact");}
 for(int failure=0;failure<2;++failure){world.model_fail=failure;models=0;std::vector<std::unique_ptr<Hostile_Mob>> children;bool ok=publish_slime_split(children,2,p,p,world);ck(!ok&&children.empty(),"transient model failure defers entire group");world.model_fail=-1;models=0;if(!ok)ok=publish_slime_split(children,2,p,p,world);ck(ok&&children.size()==2,"model retry publishes exactly two");}
 {Mobs_Update m;auto a=std::make_unique<Hostile_Mob>();a->pos=p;a->dying=true;a->split=false;m.m_hostiles.push_back(std::move(a));std::stringstream snap;m.save_wild(snap);Store restored;restored.load(snap);ck(restored.count()==0,"completed dead parent not serialized");}
 {Mobs_Update m;m.m_sleeping_wild.add(intent(p,2));std::stringstream snap;m.save_wild(snap);Store restored;restored.load(snap);ck(restored.count()==1,"sleeping pending intent survives checkpoint");}
 {world.blocked=true;std::vector<std::unique_ptr<Hostile_Mob>> c;ck(publish_slime_split(c,2,p,p,world)&&c.empty(),"confirmed blocked spawn preserved");}
 std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;}
