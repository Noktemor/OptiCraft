// Production-linked deterministic combat proof, not a full normal-health playthrough.
// Build with tools/link_mesh_fixture.py; working directory must contain assets.
#include "mobs/Mobs_Update.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <filesystem>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#include <sstream>
#include <stdexcept>
#include <thread>
namespace { thread_local bool fail_one=false; }
void* operator new(std::size_t n){if(fail_one){fail_one=false;throw std::bad_alloc{};}if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc{};}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,std::size_t)noexcept{std::free(p);}
void operator delete[](void* p,std::size_t)noexcept{std::free(p);}
namespace {
using B=Block_Types;
using K=Boss_State_Save::Knight_Record;
constexpr glm::vec3 center{12.5f,6.f,12.5f};
enum class Source{Sword,Arrow,Automated,Area};
void need(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
void prepare(Mobs_Update& m,std::istream& in){Mobs_Update::Prepared_Bosses p;need(m.prepare_bosses(&in,p),"prepare boss snapshot");m.install_prepared_bosses(std::move(p));}
void weak(Mobs_Update& m,float hp,bool sealed=false){K k;k.sealed_challenge=sealed;k.name="Reward checkpoint witness";k.position=center;k.health=hp;k.yaw=.25f;std::stringstream s;s<<Boss_State_Save::magic<<'\n';Boss_State_Save::write(s,k);prepare(m,s);}
std::string bosses(const Mobs_Update& m){std::ostringstream s;m.save_bosses(s);need(bool(s),"save bosses");return s.str();}
std::vector<K> rows(const Mobs_Update& m){std::istringstream s(bosses(m));std::string line;std::getline(s,line);need(line==Boss_State_Save::magic,"boss schema");std::vector<K> v;while(std::getline(s,line)){std::istringstream row(line);K k;need(Boss_State_Save::read(row,k),"read Knight row");v.push_back(k);}return v;}
std::string stored(const Dropped_Item_Manager& d){std::ostringstream s;d.save(s);need(bool(s),"save actual drops");return s.str();}
struct Loot {int crown=0,xp=0,other=0;};
Loot loot(const Dropped_Item_Manager& d){std::istringstream s(stored(d));std::string magic;unsigned version,count;need(bool(s>>magic>>version>>count)&&magic=="OC_DROPS"&&version==1,"drop header");Loot l;while(count--){Dropped_Item i;need(Dropped_Item_Codec::read(s,i),"drop record");if(i.stack.type==B::Thorn_Crown)l.crown+=i.stack.count;else if(i.stack.type==B::Experience_Orb)l.xp+=i.experience;else ++l.other;}return l;}
Mob_Result hit(Mobs_Update& m,Dropped_Item_Manager& d,Source source,glm::vec3 where=center,bool survival=true){
    if(source==Source::Area){m.damage_in_radius(where,9.f,10000.f,d);return {};}
    const auto sword=B(95);need(get_block_props(sword).tool_type==Tool_Type::Sword,"real iron sword");
    for(const float a:{0.f,1.57f,3.14f,4.71f})for(const float h:{1.62f,2.2f,2.9f,3.6f,4.4f,5.2f,6.f}){
        const glm::vec3 out{std::cos(a),0.f,std::sin(a)};
        const auto eye=where+3.f*out+glm::vec3(0.f,h,0.f),dir=-out;
        if(m.aim(eye,dir,6.f)<0.f)continue;
        Mob_Interact_Input i;i.left_click=i.block_targets_entity=true;i.survival=i.player.survival=survival;
        i.eye=eye;i.look_dir=dir;i.player.position=eye-glm::vec3(0,1.62f,0);
        if(source==Source::Sword){i.held_stack={sword,1};i.held_block=sword;}
        else{i.projectile_damage=100.f;i.uncredited_projectile=source==Source::Automated;}
        return m.interact(i,d);
    }
    throw std::runtime_error("no genuine Knight model hit zone from fixture rays");
}

}
int main()try{
    need(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"real atlas");
    {
        Mobs_Update m;Dropped_Item_Manager d;weak(m,60.f);hit(m,d,Source::Sword);
        auto before=rows(m);need(before.size()==1&&before[0].health>0.f&&before[0].health<60.f,"nonlethal sword");
        Mobs_Update restored;std::istringstream s(bosses(m));prepare(restored,s);auto after=rows(restored);
        need(after.size()==1&&after[0].health==before[0].health&&after[0].name==before[0].name&&after[0].phase==before[0].phase&&after[0].position==before[0].position,"midfight exact reopen");
        need(loot(d).crown==0,"no early reward");
        std::cout<<"PASS real sword 60 -> "<<after[0].health<<" HP; exact reopen\n";
    }
    for(const auto source:{Source::Sword,Source::Arrow,Source::Automated,Source::Area}){
        Mobs_Update m;Dropped_Item_Manager d;weak(m,1.f);
        if(source==Source::Area){const auto prior=bosses(m);fail_one=true;hit(m,d,source);
          need(!fail_one&&bosses(m)==prior&&loot(d).crown==0,"failed reward reservation leaves living boss and no loot");
          std::cout<<"PASS actual allocation failure before crown publishing preserves boss\n";}
        hit(m,d,source);
        const auto l=loot(d);need(rows(m).empty()&&l.crown==1&&l.other==0,"exact one Crown only on lethal");
        need(source==Source::Area?l.xp==0:(l.xp>=30&&l.xp<=50),"original XP accounting");
        m.damage_in_radius(center,9,10000,d);
        std::istringstream sb(bosses(m)),sd(stored(d));Mobs_Update mr;Dropped_Item_Manager dr;prepare(mr,sb);need(dr.load(sd),"save Crown reload");
        mr.damage_in_radius(center,9,10000,dr);const auto after=loot(dr);
        need(rows(mr).empty()&&after.crown==1&&after.xp==l.xp,"no duplicate after repeated damage and save/reopen");
        std::cout<<"PASS lethal source "<<static_cast<int>(source)<<" Crown x1, XP "<<l.xp<<"; exactly once across restart\n";
    }
    for(const bool sealed:{false,true})for(const bool survival:{false,true})
        for(const auto source:{Source::Sword,Source::Arrow,Source::Automated,Source::Area}){
            Mobs_Update m;Dropped_Item_Manager d;
            weak(m,1.f,sealed);
            need(rows(m).size()==1&&rows(m).front().sealed_challenge==sealed,"provenance survives checkpoint");
            (void)hit(m,d,source,center,survival);
            need(rows(m).empty()&&loot(d).crown==1,"provenance does not change crown admission");
        }
    {
        Mobs_Update m;Dropped_Item_Manager d;weak(m,60.f,true);
        (void)hit(m,d,Source::Sword);
        need(rows(m).size()==1&&rows(m).front().sealed_challenge,
             "surviving legacy Knight retains saved provenance");
    }
    std::cout<<"PASS sealed/ordinary, Survival/Creative, melee/player arrow/automated/area provenance matrix\n";
    
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
