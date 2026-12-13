#include "world/storage/Diagnostic_Wal.h"
#include "world/storage/Diagnostic_Inventory_Edit.h"
#include "world/storage/World_Checkpoint.h"
#include "world/crafting/Recipe.h"
#include <chrono>
#include <iostream>
#include <cstdlib>
#include <new>
#include <random>
namespace fs=std::filesystem;
namespace T=World_Transaction;
using C=T::Inventory_Codec;using B=Block_Types;using S=Diagnostic_Wal::Status;
Block_Registry::Block_Registry(){m_properties.resize(1024);for(int n:{1,2,3,108,109,535}){m_properties[n].name="item";m_properties[n].show_in_creative=true;}m_properties[108].max_durability=100;m_properties[109].max_durability=200;m_properties[109].armor_slot=Armor_Slot::Head;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Recipe_Registry::Recipe_Registry()=default;
Recipe_Registry& Recipe_Registry::get_instance(){static Recipe_Registry r;return r;}
const Recipe* Recipe_Registry::match(const std::array<Item_Stack,9>& grid)const{static Recipe r=[](){Recipe r;r.output_type=B::Dirt;r.output_count=2;return r;}();return grid[0].type==B::Grass&&grid[0].count>0?&r:nullptr;}
static int fail_after=-1;
void* operator new(size_t n){if(fail_after==0)throw std::bad_alloc();if(fail_after>0)--fail_after;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,size_t)noexcept{std::free(p);}void operator delete[](void* p,size_t)noexcept{std::free(p);}
struct Probe {Inventory* live;Diagnostic_Wal* wal;int calls=0;bool before_live=false,empty=false;S result=S::Stopped;std::string before,after;};
static void observe(void* ptr,std::string_view before,std::string_view after)noexcept{
 auto& p=*static_cast<Probe*>(ptr);++p.calls;
 p.empty=before.empty()||after.empty();
 try{const auto live=C::capture(*p.live);p.before_live=live&&*live==before;p.before=before;p.after=after;}catch(...){}
 p.result=p.wal->record_inventory(before,after);
}
static Inventory make(){Inventory i;i.set_mode(Game_Mode::Survival);*i.get_panel_slot_mutable(27)={B::Grass,16};return i;}
static bool read_matches(const fs::path& p,World_Wal::Digest base,const Probe& probe,uint64_t count){World_Wal w;if(!w.open(p,base)||w.count()!=count)return false;auto all=w.read_all();if(!all||all->empty())return false;auto batch=T::decode(all->back());return batch&&batch->size()==1&&batch->front().key.domain==T::Domain::Player_Inventory&&batch->front().before==probe.before&&batch->front().after==probe.after;}
int main(){int total=0,passed=0;auto ck=[&](bool ok,const char* name){++total;passed+=ok;if(!ok)std::cerr<<"FAIL "<<name<<'\n';};
 const auto root=fs::temp_directory_path()/("oc-debug-wal-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(root);struct Clean{fs::path p;~Clean(){std::error_code ec;fs::remove_all(p,ec);}} clean{root};
 std::ofstream(root/"world.json")<<"old checkpoint";World_Checkpoint checkpoint;ck(checkpoint.open(root),"open checkpoint");auto base=checkpoint.diagnostic_base();if(!base)return 2;auto parent=checkpoint.working().parent_path();auto first=parent/"diagnostic-wal-1";
 Diagnostic_Wal trace;Inventory live=make();Probe p{&live,&trace};
 ck(live.exchange_resources(B::Grass,1,B::Dirt,1)==Inventory::Exchange_Result::Success&&!fs::exists(first),"disabled trade no files");
 Diagnostic_Inventory_Edit::apply(live,nullptr,nullptr,[](Inventory& i){i.click_panel_slot(27);});ck(!fs::exists(first)&&p.calls==0,"disabled inventory edit no files");
 live=make();ck(trace.begin(parent,*base),"open trace");ck(trace.active()&&!trace.failed(),"active state");
 ck(live.exchange_resources(B::Grass,16,B::Dirt,2,observe,&p)==Inventory::Exchange_Result::Success,"trade success");
 ck(p.calls==1&&p.before_live&&p.result==S::Written&&C::capture(live)==p.after,"write ahead before mutation, exact after state");
 ck(read_matches(first,*base,p,1),"durable real WAL trade record");
 auto old=C::capture(live);ck(live.exchange_resources(B::Grass,1,B::Dirt,1,observe,&p)==Inventory::Exchange_Result::Insufficient&&p.calls==1&&C::capture(live)==old,"rejected exchange not logged");
 Diagnostic_Inventory_Edit::apply(live,observe,&p,[](Inventory& i){i.click_panel_slot(27);});ck(p.calls==2&&p.before_live&&p.result==S::Written&&C::capture(live)==p.after,"inventory edit write ahead");ck(read_matches(first,*base,p,2),"durable real WAL inventory record");
 Diagnostic_Inventory_Edit::apply(live,observe,&p,[](Inventory&){});ck(p.calls==3&&p.result==S::No_Change,"no-op skipped");World_Wal reader;ck(reader.open(first,*base)&&reader.count()==2,"no-op did not append");reader.close();
 // A full inventory with no room must not call the observer.
 Inventory full=make();for(size_t j=0;j<36;++j)*full.get_panel_slot_mutable(j)={B::Grass,64};Probe fp{&full,&trace};ck(full.exchange_resources(B::Grass,1,B::Dirt,1,observe,&fp)==Inventory::Exchange_Result::Full&&fp.calls==0,"full inventory does not log");
 // Simulate corruption/uncertain I/O: remove the published head.
 fs::remove(first/"head");Diagnostic_Inventory_Edit::apply(live,observe,&p,[](Inventory& i){i.click_panel_slot(0);});ck(p.result==S::Failed&&trace.failed()&&!trace.active()&&C::capture(live)==p.after,"storage failure does not veto edit");ck(!fs::exists(first/"head")&&!trace.begin(parent,*base),"no silent recreation after failure");
 trace.reset();ck(trace.begin(parent,*base)&&fs::exists(parent/"diagnostic-wal-2")&&!fs::exists(first/"head"),"new session preserves evidence");
 live=make();p=Probe{&live,&trace};Diagnostic_Inventory_Edit::apply(live,observe,&p,[](Inventory& i){i.click_panel_slot(27);i.click_craft_slot(0,false);i.click_craft_output();});ck(p.result==S::Written&&p.before_live&&C::capture(live)==p.after&&live.get_carried_stack().type==B::Dirt,"craft captures inputs and result");
 const auto second=parent/"diagnostic-wal-2";ck(read_matches(second,*base,p,1),"craft record readable");
 trace.reset();std::ofstream(checkpoint.working()/"world.json",std::ios::trunc)<<"new checkpoint";ck(checkpoint.commit(),"commit ordinary checkpoint with diagnostic directories");auto next=checkpoint.diagnostic_base();ck(next&&*next!=*base,"new base fingerprint");ck(!fs::exists(checkpoint.working()/"diagnostic-wal-2"),"diagnostic data outside working snapshot");ck(next&&trace.begin(parent,*next),"new checkpoint new trace");ck(!reader.open(second,*next)&&reader.open(second,*base),"old evidence tied to original base");reader.close();
 // The normal checkpoint does not load the diagnostic WAL, even if damaged.
 trace.reset();checkpoint.close();ck(checkpoint.open(root)&&checkpoint.diagnostic_base()==next,"world reopens with damaged diagnostic evidence");
 // Observer must never change the exchange result. Fail allocations in capture.
 for(int n=0;n<30;++n){Inventory i=make();Diagnostic_Wal w;Probe q{&i,&w};fail_after=n;auto r=i.exchange_resources(B::Grass,1,B::Dirt,1,observe,&q);fail_after=-1;ck(r==Inventory::Exchange_Result::Success&&i.has_resource(B::Dirt,1)&&i.has_resource(B::Grass,15)&&!i.has_resource(B::Grass,16)&&q.calls==1,"allocation failure optional exchange capture");}
 // Copy/capture faults on the optional UI route must still apply a simple no-allocation edit once.
 for(int n=0;n<40;++n){Inventory i=make();Diagnostic_Wal w;Probe q{&i,&w};fail_after=n;Diagnostic_Inventory_Edit::apply(i,observe,&q,[](Inventory& v){v.click_panel_slot(27);});fail_after=-1;ck(i.get_carried_stack().type==B::Grass&&i.get_carried_stack().count==16&&i.get_panel_slot(27).is_empty()&&q.calls==1,"allocation failure optional UI staging");}
 // Differential test of the staged path for actual inventory-only actions.
 std::mt19937 rng(123);for(int n=0;n<500;++n){Inventory i=make();for(size_t j=0;j<36;++j)if(rng()%3==0)*i.get_panel_slot_mutable(j)={B::Grass,int(1+rng()%64)};auto expected=i;const size_t a=rng()%36,b=rng()%36;auto edit=[&](Inventory& v){v.click_panel_slot(a);v.right_click_panel_slot(b);};edit(expected);Diagnostic_Wal w;Probe q{&i,&w};Diagnostic_Inventory_Edit::apply(i,observe,&q,edit);ck(C::capture(i)==C::capture(expected)&&q.before_live&&q.calls==1,"staged UI differential");}
 // Verify source/after metadata and correct storage/hotbar order.
 for(int n=0;n<200;++n){Inventory i=make();*i.get_panel_slot_mutable(0)={B::Grass,16};auto* named=i.get_panel_slot_mutable(15);*named={B::Dirt,4};named->custom_name="named item";named->enchant_looting=2;auto expected=i;auto result=expected.exchange_resources(B::Grass,17,B::Dirt,4);Diagnostic_Wal w;Probe q{&i,&w};auto observed=i.exchange_resources(B::Grass,17,B::Dirt,4,observe,&q);ck(observed==result&&C::capture(i)==C::capture(expected)&&q.before_live&&q.after==C::capture(i),"planned exchange matches real result with metadata");}
 std::cout<<"DIAGNOSTIC WAL "<<passed<<'/'<<total<<'\n';return total!=passed;
}
