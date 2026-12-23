#include "mobs/Skeleton_Wake.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Environmental_Death.h"
#include <iostream>
#include <memory>
#include <optional>
#include <random>
#include <vector>
#include <set>
#define OC_ZONE(x) ((void)0)
#undef LOG_ERROR
#define LOG_ERROR(x) ((void)0)
using Wild_Mob_Save::Record; using Wild_Mob_Save::Group;
struct Effects {std::string data;void deserialize(const std::string& v){data=v;} std::string serialize()const{return data;}};
struct Animal {glm::vec3 position{};float hp=10,yaw=0;Breeding_State breed{};Effects fx;std::string custom_name;Animal_Lead::State leash;bool tamed=false,dying=false;
    Animal()=default;Animal(std::string,glm::vec3 p):position(p){} bool is_dying()const{return dying;}bool is_tamed()const{return tamed;}
    bool load_model(const char* =nullptr){return true;} glm::vec3 get_position()const{return position;} float get_health()const{return hp;}
    Effects& effects(){return fx;}const Effects& effects()const{return fx;}
    void restore_wild(float h,float y,Breeding_State b={}){hp=h;yaw=y;breed=b;}
};
struct Pig:Animal{using Animal::Animal;};
enum class Passive_Kind{Cow,Sheep,Chicken};
int index_of(Passive_Kind k){return int(k);}
struct Passive_Stats{const char* label;const char* model_path;int min_count;float width,height;};
const Passive_Stats& passive_stats(Passive_Kind k){static const Passive_Stats stats[]={{"Cow","cow",Config::min_cow_count,.9f,1.3f},{"Sheep","sheep",Config::min_sheep_count,.8f,1.1f},{"Chicken","chicken",4,.45f,.75f}};return stats[int(k)];}
struct Passive_Animal:Animal{Passive_Kind kind;bool wool=true;float wool_timer=0,egg_timer=360;Passive_Animal(Passive_Kind k,std::string n,glm::vec3 p):Animal(n,p),kind(k){}
    void restore_wild(float h,float y,Breeding_State b,bool w,float wt,float et){Animal::restore_wild(h,y,b);wool=w;wool_timer=wt;egg_timer=et;}};
struct Horse:Animal{using Animal::Animal;Block_Types last{},a{},b{};void restore_wild(float h,float y,Breeding_State br,Block_Types l,Block_Types aa,Block_Types bb){Animal::restore_wild(h,y,br);last=l;a=aa;b=bb;}};
enum class Hostile_Kind{Zombie,Slime=6}; namespace Hostile_Extras{unsigned child_count(unsigned n){return n?2:0;}} struct Hostile_Stats{const char* label="Zombie";float width=.6f,height=1.9f;};
Hostile_Stats hostile_stats(Hostile_Kind,unsigned){return {};}
struct Hostile_Mob:Animal{unsigned tier=0;bool split=false;Hostile_Mob(Hostile_Kind,std::string n,glm::vec3 p,unsigned t,bool=true):Animal(n,p),tier(t){}void equip(Mob_Equipment_Slot,Item_Stack){} void restore_equipment(Mob_Equipment&&){} bool splits_on_death()const{return split;} bool is_removable()const{return dying;} unsigned slime_tier()const{return tier;} bool fits_at(glm::vec3,const struct Chunk_Manager&)const{return true;} void alert(glm::vec3){} Skeleton_Wake::Rest rest=Skeleton_Wake::Rest::None; bool settle_skeleton(Skeleton_Wake::Rest pose,float,const struct Chunk_Manager&){rest=pose;return true;}};
namespace Aquatic {enum class Kind{Fish};enum class Habitat{Water}; struct Stats{int cap=32,school=4;float radius=.1f,height=.3f,hp=10;Habitat habitat=Habitat::Water;};inline constexpr std::array<Stats,1> stats{};const Stats& get(Kind){return stats[0];}
struct Creature:Animal{Kind kind=Kind::Fish;bool owned=false,trusted=false,cargo=false;Pets::State pet{};float health=10;struct Model{void set_yaw_degrees(float){}void set_scale(float){}}model;};}
enum class Biome_Id{Plains};enum class Spawn_Group{Animal,Horse,Hostile};
bool biome_allows(Spawn_Group,Biome_Id){return true;}
struct World_Generator {int get_height(int,int)const{return 0;} std::optional<Biome_Id> try_biome_id(int,int,int)const{return Biome_Id::Plains;}};
struct Chunk_Manager {bool loaded=true;int queries=0;World_Generator gen;const World_Generator* world_generator()const{return &gen;}
    glm::ivec3 get_chunk_coords_for_world(int x,int y,int z)const{return {x/32,y/32,z/32};} bool is_chunk_loaded(int,int,int)const{return loaded;}
    Block_Types get_block_world(int,int y,int){++queries;return y==0?Block_Types::Grass:Block_Types::Air;} void request_generation_region(int,int){} };
Block_Registry::Block_Registry() = default;
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types b) const {static const auto air=[](){Block_Properties p{};p.is_solid=false;return p;}();static const auto solid=[](){Block_Properties p{};p.is_solid=true;return p;}();return b==Block_Types::Grass?solid:air;}
std::optional<Block_Types> aquatic_block(const Chunk_Manager& c,int,int y,int){if(!c.loaded)return {};return y==0?Block_Types::Grass:Block_Types::Air;}
bool aquatic_fits(const Chunk_Manager& c,glm::vec3,const Aquatic::Stats&){return c.loaded;}
std::optional<glm::vec3> aquatic_site(const Chunk_Manager& c,glm::vec3,Aquatic::Kind,std::mt19937&,float,float,bool){if(!c.loaded)return {};return glm::vec3(10,1,10);}
std::optional<Biome_Id> fauna_biome_at(const Chunk_Manager&,glm::vec3){return Biome_Id::Plains;}
namespace Fauna{bool marine(Biome_Id){return false;}bool fauna_biome(Aquatic::Kind,Biome_Id){return true;}int local_budget(Aquatic::Habitat,bool){return 10;}int allowance(const Aquatic::Stats& s,int n,int local,int same,int budget,bool fish){return std::max(0,std::min({s.school,s.cap-n,budget-local,(fish?4:2)-same}));}}
using Fauna::marine;using Fauna::fauna_biome;
Record common(const Animal& m,Group g){Record r;r.group=g;r.position=m.position;r.hp=m.hp;r.yaw=m.yaw;r.breeding=m.breed;r.effects=m.fx.data;r.custom_name=m.custom_name;return r;}
Record wild_record(const Pig& m){auto r=common(m,Group::Pig);r.leash=m.leash;return r;}
Record wild_record(const Passive_Animal& m){auto r=common(m,Group::Passive);r.kind=unsigned(m.kind);r.wool=m.wool;r.wool_timer=m.wool_timer;r.egg_timer=m.egg_timer;r.leash=m.leash;return r;}
Record wild_record(const Horse& m){auto r=common(m,Group::Horse);r.last_food=unsigned(m.last);r.parent_a=unsigned(m.a);r.parent_b=unsigned(m.b);return r;}
Record wild_record(const Hostile_Mob& m){auto r=common(m,Group::Hostile);r.tier=m.tier;return r;}
Record wild_record(const Aquatic::Creature& m){auto r=common(m,Group::Fauna);r.pet=m.pet;r.trusted=m.trusted;r.hp=m.health;return r;}
struct Mob_Player_View{glm::vec3 position{};bool overworld=true;};
struct Mobs_Update{
    std::vector<std::unique_ptr<Pig>> m_pigs;
    std::vector<std::unique_ptr<Passive_Animal>> m_cows,m_sheep,m_chickens;
    std::vector<std::unique_ptr<Horse>> m_horses;
    std::vector<std::unique_ptr<Hostile_Mob>> m_hostiles;
    std::vector<std::unique_ptr<Aquatic::Creature>> m_aquatic;
    Horse* m_ridden_horse=nullptr;Aquatic::Creature* m_ridden_slime=nullptr;
    float m_spawn_radius=48,m_pig_respawn_cooldown=0,m_horse_respawn_cooldown=0;std::array<float,3> m_passive_respawn_cooldown{};
    unsigned m_aquatic_spawn_ticks=0,m_aquatic_kind_cursor=0,m_aquatic_school=0,m_wild_restore_grace=0;bool m_hostiles_enabled=true;
    std::mt19937 m_aquatic_rng{123};Wild_Mob_Save::Store m_sleeping_wild;
    auto& passive_list(Passive_Kind k){return k==Passive_Kind::Cow?m_cows:k==Passive_Kind::Sheep?m_sheep:m_chickens;}
    bool natural_spawn_allowed(const char*,glm::vec3)const{return true;}
    int remaining_wild_spawn_slots()const;std::size_t wild_fauna_count()const;
    void spawn_missing_pigs(const glm::vec3&,Chunk_Manager&);void spawn_missing_passive(Passive_Kind,const glm::vec3&,Chunk_Manager&);void spawn_missing_horses(const glm::vec3&,Chunk_Manager&);
    void save_wild(std::ostream&)const;void wake_wild(const Mob_Player_View&,Chunk_Manager&);
    bool add_aquatic(Aquatic::Kind kind,const glm::vec3& p,uint32_t,bool persistent=false){if(!persistent&&!Pets::can_add(false,wild_fauna_count()))return false;auto a=std::make_unique<Aquatic::Creature>();a->kind=kind;a->position=p;a->owned=persistent;m_aquatic.push_back(std::move(a));return true;}
    void sleep_land(Mob_Player_View player,Chunk_Manager& chunks){
#include "land_sleep.inc"
    }
    void fauna_phase(Mob_Player_View player,Chunk_Manager& chunks){using K=Aquatic::Kind;
#include "fauna_phase.inc"
    }
    void spawn_all(Chunk_Manager& c){spawn_missing_pigs({},c);for(auto k:{Passive_Kind::Cow,Passive_Kind::Sheep,Passive_Kind::Chicken})spawn_missing_passive(k,{},c);spawn_missing_horses({},c);fauna_phase({},c);}
    int wild_count()const{int n=0;auto all=[&](const auto& l){for(auto& m:l)n+=!m->dying;};all(m_pigs);all(m_cows);all(m_sheep);all(m_chickens);for(auto& h:m_horses)n+=!h->dying&&!h->tamed;for(auto& a:m_aquatic)n+=!a->dying&&!a->owned&&!a->pet.tamed;return n;}
    void cows(int n){for(int i=0;i<n;++i)m_cows.push_back(std::make_unique<Passive_Animal>(Passive_Kind::Cow,"Cow",glm::vec3(1,1,1)));}
};
#include "population.inc"
static int passed=0,total=0;
void check(const char* name,bool v){++total;passed+=v;std::cout<<(v?"PASS ":"FAIL ")<<name<<'\n';}
int main(){constexpr int limit=96;Chunk_Manager c;
    {Mobs_Update m;m.cows(limit);m.spawn_all(c);check("all natural spawn paths blocked at cap",m.wild_count()==limit);check("full cap avoids ground spawn probes",m.m_pigs.empty()&&m.m_sheep.empty()&&m.m_chickens.empty()&&m.m_horses.empty());check("full cap avoids aquatic spawn",m.m_aquatic.empty());}
    {Mobs_Update m;m.cows(limit-1);m.spawn_missing_pigs({},c);check("pig batch clamps to one remaining slot",m.m_pigs.size()==1&&m.wild_count()==limit);}
    {Mobs_Update m;m.cows(limit-1);m.spawn_missing_passive(Passive_Kind::Sheep,{},c);check("passive batch clamps to one slot",m.m_sheep.size()==1&&m.wild_count()==limit);}
    {Mobs_Update m;m.cows(limit-1);m.fauna_phase({},c);check("fauna school clamps to one slot",m.m_aquatic.size()==1&&m.wild_count()==limit);}
    {Mobs_Update m;m.cows(limit-1);m.spawn_missing_horses({},c);check("horse uses last slot",m.m_horses.size()==1&&m.wild_count()==limit);m.spawn_missing_passive(Passive_Kind::Chicken,{},c);check("next species sees consumed slot",m.m_chickens.empty());}
    {Mobs_Update m;m.cows(limit+20);m.spawn_all(c);check("already over cap: no deletion or natural additions",m.wild_count()==limit+20);}
    {Mobs_Update m;m.cows(limit);m.m_cows[0]->dying=true;m.spawn_missing_pigs({},c);check("death frees exactly one natural slot",m.wild_count()==limit&&m.m_pigs.size()==1);}
    {Mobs_Update m;for(int i=0;i<150;++i){auto h=std::make_unique<Horse>();h->tamed=true;m.m_horses.push_back(std::move(h));auto a=std::make_unique<Aquatic::Creature>();a->owned=a->pet.tamed=true;m.m_aquatic.push_back(std::move(a));}m.spawn_missing_pigs({},c);check("tamed animals do not exhaust wild cap",m.m_pigs.size()==Config::min_pig_count&&m.m_horses.size()==150&&m.m_aquatic.size()==150);}
    {Mobs_Update m;m.spawn_missing_pigs({},c);m.spawn_missing_passive(Passive_Kind::Cow,{},c);m.spawn_missing_passive(Passive_Kind::Sheep,{},c);m.spawn_missing_passive(Passive_Kind::Chicken,{},c);m.spawn_missing_horses({},c);check("existing species minimums preserved",m.m_pigs.size()==8&&m.m_cows.size()==6&&m.m_sheep.size()==4&&m.m_chickens.size()==1&&m.m_horses.size()==1);}
    {Mobs_Update m;m.m_pig_respawn_cooldown=10;m.spawn_missing_pigs({},c);check("respawn cooldown preserved",m.m_pigs.empty());}
    {Mobs_Update m;m.spawn_missing_pigs({0,300,0},c);check("no natural land spawn far below active player",m.m_pigs.empty());}
    {Mobs_Update m;m.cows(limit);auto& a=*m.m_cows.front();a.position={-5.25f,1,7.75f};a.hp=7.25f;a.yaw=19.f;a.breed.grow_left=30;a.fx.data="test effect";c.loaded=false;m.sleep_land({},c);check("unloaded land mobs leave active list and are saved",m.m_cows.empty()&&m.m_sleeping_wild.count()==limit);c.loaded=true;m.spawn_missing_pigs({},c);check("unloaded population releases spawn budget",m.m_pigs.size()==8);std::stringstream ss;m.save_wild(ss);Mobs_Update restored;restored.m_sleeping_wild.load(ss);check("saved active and sleeping animals persist",restored.m_sleeping_wild.count()==limit+8);restored.cows(limit);for(int i=0;i<60;++i)restored.wake_wild({},c);check("wake bypasses full natural cap",restored.wild_count()==2*limit+8&&restored.m_sleeping_wild.count()==0);bool exact=false;for(auto& x:restored.m_cows)if(x->position.x==-5.25f)exact=x->position.y==1&&x->position.z==7.75f&&x->hp==7.25f&&x->yaw==19&&x->breed.grow_left==30&&x->fx.data=="test effect";check("saved coordinates and state exactly restored",exact);restored.spawn_missing_passive(Passive_Kind::Chicken,{},c);check("natural spawn stays blocked after excess wake",restored.m_chickens.empty());}
    {Mobs_Update m;auto a=std::make_unique<Aquatic::Creature>();a->position={4,1,4};m.m_aquatic.push_back(std::move(a));c.loaded=false;m.fauna_phase({},c);check("wild fauna saved when CPU chunk unloads",m.m_aquatic.empty()&&m.m_sleeping_wild.count()==1);c.loaded=true;m.wake_wild({},c);check("wild fauna restored at original position",m.m_aquatic.size()==1&&m.m_aquatic[0]->position.x==4&&m.m_aquatic[0]->position.z==4);}
    {Mobs_Update m;m.cows(1);m.m_cows[0]->dying=true;c.loaded=false;m.sleep_land({},c);check("dead animal is not saved or resurrected",m.m_sleeping_wild.count()==0&&m.m_cows.empty());c.loaded=true;}
    {Mobs_Update m;Record r;r.group=Group::Passive;r.kind=2;r.position={3,1,3};r.hp=4;r.egg_timer=123;m.m_sleeping_wild.add(r);c.loaded=false;m.wake_wild({},c);check("unavailable chunk retains saved animal",m.m_sleeping_wild.count()==1&&m.m_chickens.empty());c.loaded=true;m.wake_wild({},c);check("reloaded chicken retains egg timer",m.m_sleeping_wild.count()==0&&m.m_chickens.size()==1&&m.m_chickens[0]->egg_timer==123);}
    {Mobs_Update m;auto parent=std::make_unique<Hostile_Mob>(Hostile_Kind::Slime,"Slime",glm::vec3(1,1,1),2);parent->dying=parent->split=true;m.m_hostiles.push_back(std::move(parent));c.loaded=false;m.sleep_land({},c);check("pending split sleeps without live model",m.m_hostiles.empty()&&m.m_sleeping_wild.count()==1);std::stringstream snap;m.save_wild(snap);Mobs_Update restored;restored.m_sleeping_wild.load(snap);restored.wake_wild({},c);check("pending split waits for loaded chunk",restored.m_hostiles.empty()&&restored.m_sleeping_wild.count()==1);c.loaded=true;restored.wake_wild({},c);check("pending split wakes directly into offspring",restored.m_hostiles.size()==2&&restored.m_sleeping_wild.count()==0);restored.wake_wild({},c);check("no duplicate offspring on next wake",restored.m_hostiles.size()==2);}
    {Mobs_Update m;m.cows(1);auto& a=*m.m_cows[0];
        a.leash={Animal_Lead::Mode::Fence,true,{-4,2,7}};a.custom_name="Дымка";
        c.loaded=false;m.sleep_land({},c);std::stringstream save;m.save_wild(save);
        Mobs_Update restored;restored.m_sleeping_wild.load(save);c.loaded=true;restored.wake_wild({},c);
        check("paid tether and anchor persist across sleep/save/wake",restored.m_cows.size()==1&&
            restored.m_cows[0]->leash.mode==Animal_Lead::Mode::Fence&&restored.m_cows[0]->leash.paid&&
            restored.m_cows[0]->leash.anchor==glm::ivec3(-4,2,7)&&restored.m_cows[0]->custom_name=="Дымка");
        unsigned drops=0;
        auto& lead=restored.m_cows[0]->leash;
        check("failed staged refund retains the paid lead",!Animal_Lead::release(lead,[]{return false;})&&bool(lead));
        check("lead released exactly once",Animal_Lead::release(lead,[&]{++drops;return true;})&&
            !Animal_Lead::release(lead,[&]{++drops;return true;})&&drops==1);
        lead={Animal_Lead::Mode::Held,false,{}};
        check("creative lead refund does not mint an item",Animal_Lead::release(lead,[&]{++drops;return true;})&&drops==1);
    }
    {Mobs_Update m;Record r;r.group=Group::Hostile;r.kind=Wild_Mob_Save::skeleton_kind_id;
      r.hp=9;r.position={3,1,3};r.skeleton_rest=2;m.m_sleeping_wild.add(r);
      m.wake_wild({},c);
      check("dormant skeleton posture reaches the restored hostile",m.m_hostiles.size()==1&&
       m.m_hostiles[0]->rest==Skeleton_Wake::Rest::Lying&&m.m_hostiles[0]->hp==9.f);}
    std::cout<<passed<<"/"<<total<<" checks passed\n";return passed==total?0:1;
}
