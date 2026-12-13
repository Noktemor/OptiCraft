#include "entities/player/Inventory.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "mobs/village/Village_Rules.h"
#include <cstdlib>
#include <iostream>
#include <new>
#include <random>
#include <memory>
#include <chrono>
static int fail_after=-1;
static size_t allocations=0;
void* operator new(size_t n){if(fail_after==0)throw std::bad_alloc();if(fail_after>0)--fail_after;++allocations;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,size_t)noexcept{std::free(p);}void operator delete[](void* p,size_t)noexcept{std::free(p);}
using B=Block_Types;using P=Village::Profession;
static B id(int n){return static_cast<B>(n);}
Block_Registry::Block_Registry(){m_properties.resize(1024);for(size_t i=1;i<m_properties.size();++i){m_properties[i].name="Registered item with long name "+std::to_string(i);m_properties[i].show_in_creative=true;}m_properties[108].max_durability=100; m_properties[95].max_durability=100;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
// Real production trader() and trade() bodies compiled against minimal resident state.
class Village_System {
public:
 struct Resident {uint64_t id=1;bool live=true,grown=true;P profession=P::Farmer;bool alive()const{return live;}bool adult()const{return grown;}};
 std::vector<std::unique_ptr<Resident>> m_residents;uint64_t m_open_trader=1;P m_trade_profession=P::Farmer;
 Village_System(){m_residents.push_back(std::make_unique<Resident>());}
 const Resident* trader()const;
#ifdef BASELINE
 bool trade(int,Inventory&,std::string&);
#else
 bool trade(int,Inventory&,std::string&,Inventory::Exchange_Observer=nullptr,void* =nullptr);
#endif
};
#include "trade_route.inc"
static bool reference(Inventory& inv,B cost,int n,B result,int m){Inventory copy=inv;if(!copy.remove_resource(cost,n)||copy.try_add(result,m)!=m)return false;inv=std::move(copy);return true;}
static bool exchange(Inventory& inv,B cost,int n,B result,int m){
#ifdef BASELINE
 if(cost==B::Air||result==B::Air)return false;
 return reference(inv,cost,n,result,m);
#else
 return inv.exchange_resources(cost,n,result,m)==Inventory::Exchange_Result::Success;
#endif
}
static bool identical(const Inventory& a,const Inventory& b){for(size_t i=0;i<36;++i){auto x=a.get_panel_slot(i),y=b.get_panel_slot(i);if(x.count!=y.count||!Item_Stack_Transfer::same(x,y))return false;}return a.serialize()==b.serialize()&&a.get_mode()==b.get_mode();}
static void fill(Inventory& i){for(size_t j=0;j<36;++j)*i.get_panel_slot_mutable(j)={id(1),64};}
static void payment(Inventory& i,int count=16){*i.get_panel_slot_mutable(27)={id(71),count};}
int main(){(void)Block_Registry::get_instance();int total=0,pass=0;auto ck=[&](bool b,const char* l){++total;pass+=b;if(!b)std::cout<<"FAIL "<<l<<'\n';};
 for(int p=1;p<=6;++p)for(int j=0;j<3;++j){Village_System v;v.m_residents[0]->profession=v.m_trade_profession=static_cast<P>(p);auto o=Village::offers(static_cast<P>(p))[j];Inventory i;i.set_mode(Game_Mode::Survival);*i.get_panel_slot_mutable(27)={id(o.cost),o.cost_count};Inventory expected=i;reference(expected,id(o.cost),o.cost_count,id(o.result),o.result_count);std::string f;ck(v.trade(j,i,f)&&identical(i,expected)&&!f.empty(),"all existing offers");}
 {Inventory i;fill(i);payment(i,17);Inventory before=i;Village_System v;std::string f;ck(!v.trade(0,i,f)&&identical(i,before),"full inventory unchanged");payment(i);ck(v.trade(0,i,f)&&i.get_panel_slot(27).type==id(535),"payment frees slot");}
 {Inventory i;payment(i,15);Village_System v;std::string f;Inventory before=i;ck(!v.trade(0,i,f)&&identical(i,before),"insufficient unchanged");*i.get_panel_slot_mutable(0)={id(71),1};ck(v.trade(0,i,f)&&!i.has_resource(id(71)),"split payment");}
 {Inventory i;payment(i);i.set_carried_stack({id(535),3});i.add_xp(25);i.select_index(4);*i.get_panel_slot_mutable(1)={id(535),63};auto* s=i.get_panel_slot_mutable(2);*s={id(535),4};s->custom_name="Precious special currency";s->enchant_fortune=3;auto expected=i;reference(expected,id(71),16,id(535),1);Village_System v;std::string f;ck(v.trade(0,i,f)&&identical(i,expected),"metadata cursor XP and selection preserved");}
 for(int n=0;n<20;++n){Inventory i;payment(i);Village_System v;std::string f;bool ok=false,threw=false;fail_after=n;try{ok=v.trade(0,i,f);}catch(const std::bad_alloc&){threw=true;}fail_after=-1;ck(!threw&&ok&&!i.has_resource(id(71))&&i.has_resource(id(535),1),"feedback or allocation failure cannot hide accepted trade");}
 for(int mode=0;mode<3;++mode){Inventory i;payment(i);Village_System v;std::string f;if(mode==0)*i.get_panel_slot_mutable(28)={id(53),12};auto before=i;if(mode==0)v.m_residents[0]->profession=P::Cook;else if(mode==1)v.m_residents[0]->grown=false;else v.m_residents[0]->live=false;ck(!v.trade(0,i,f)&&identical(i,before),"stale or invalid trader");}
 {Inventory i;payment(i);Village_System v;std::string f="old";ck(!v.trade(-1,i,f)&&f.empty(),"invalid index clears old feedback");ck(!v.trade(3,i,f),"invalid index");}
 {Inventory i;payment(i);auto before=i;ck(!exchange(i,id(71),-1,id(535),1)&&identical(i,before),"negative cost rejected");i=before;ck(!exchange(i,id(71),0,id(535),1)&&identical(i,before),"zero cost rejected");i=before;ck(!exchange(i,id(71),1,id(535),0)&&identical(i,before),"zero output rejected");i=before;ck(!exchange(i,B::Air,1,id(535),1)&&identical(i,before),"air cost rejected");}
 {Inventory i;payment(i);ck(exchange(i,id(71),16,id(71),7)&&i.has_resource(id(71),7)&&!i.has_resource(id(71),8),"same ID exchange");}
 // Differential test of existing successful/failed exchange semantics with varied inventories.
 std::mt19937 rng(68429);for(int k=0;k<2000;++k){Inventory i;for(size_t j=0;j<36;++j){int r=rng()%6;if(r==0)continue;auto* s=i.get_panel_slot_mutable(j);*s={id(r<3?71:r<5?535:1),int(1+rng()%64)};if(rng()%9==0){s->custom_name="Special named stack";s->enchant_looting=1;}}auto ref=i;int n=1+rng()%128,m=1+rng()%128;B result=k%3==0?id(71):k%3==1?id(535):id(108);bool exp=reference(ref,id(71),n,result,m);bool got=exchange(i,id(71),n,result,m);ck(got==exp&&identical(i,ref),"random differential");}
 std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';
 // Allocation and time measurement excludes construction, uses identical alternating exchanges.
 Inventory i;*i.get_panel_slot_mutable(27)={id(71),64};*i.get_panel_slot_mutable(28)={id(535),64};const int iterations=100000;size_t begin=allocations;auto t0=std::chrono::steady_clock::now();for(int k=0;k<iterations;++k){if(!exchange(i,k%2?id(535):id(71),1,k%2?id(71):id(535),1))return 2;}auto t1=std::chrono::steady_clock::now();std::cout<<"BENCH "<<iterations<<" exchanges "<<std::chrono::duration<double,std::milli>(t1-t0).count()<<" ms, "<<allocations-begin<<" allocations\n";return pass!=total;}
