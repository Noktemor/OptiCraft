#include "mobs/Carrier_Death.h"
#include "mobs/Carrier_Save.h"
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <new>
static int fail_after=-1;
void* operator new(size_t n){if(fail_after==0)throw std::bad_alloc();if(fail_after>0)--fail_after;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,size_t)noexcept{std::free(p);}void operator delete[](void* p,size_t)noexcept{std::free(p);}
Block_Registry::Block_Registry(){m_properties.resize(1024);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
bool Block_Registry::is_reserved(Block_ID) const{return false;}
const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
using B=Block_Types;
std::shared_ptr<Block_Entity> cargo(int chests=3){auto c=std::make_shared<Block_Entity>();c->type=Block_Entity_Type::Chest;c->slots.resize(chests*27);c->slots[0]={B::Raw_Fish,12};c->slots[1]={B::Enchanted_Book,1};c->slots[1].enchant_looting=3;c->slots[1].custom_name="A long named magic book";return c;}
bool release(std::shared_ptr<Block_Entity>& c,Dropped_Item_Manager& d){
#ifdef BASELINE
 // Previous production sequence: clear cargo before the Game consumes Mob_Result.
 if(!c)return true;std::vector<std::pair<glm::vec3,Item_Stack>> cargo_drops;
 auto& slots=c->slots;for(auto& st:slots)if(!st.is_empty())cargo_drops.emplace_back(glm::vec3(0),st);
 if(!slots.empty())cargo_drops.emplace_back(glm::vec3(0),Item_Stack{B::Chest,int(slots.size()/27)});
 slots.clear();c.reset();for(auto& [pos,stack]:cargo_drops)d.spawn_from_mob(pos,stack);return true;
#else
 return Carrier_Death::release(c,{},d);
#endif
}
bool complete(Dropped_Item_Manager& d,int chests=3){int fish=0,books=0,ch=0;for(auto& item:d.get_items()){auto& s=item.stack;if(s.type==B::Raw_Fish)fish+=s.count;if(s.type==B::Chest)ch+=s.count;if(s.type==B::Enchanted_Book&&s.enchant_looting==3&&s.custom_name=="A long named magic book")books+=s.count;}return fish==12&&books==1&&ch==chests;}
int main(){(void)Block_Registry::get_instance();int total=0,pass=0;auto ck=[&](bool x,const char* l){++total;pass+=x;if(!x)std::cout<<"FAIL "<<l<<'\n';};
 for(int n=0;n<15;++n){auto c=cargo();Dropped_Item_Manager d;fail_after=n;try{release(c,d);}catch(const std::bad_alloc&){}fail_after=-1;ck(c?c->slots.size()==81&&d.size()==0:complete(d),"allocation failure preserves ownership");if(c)release(c,d);ck(!c&&complete(d),"retry complete");}
 {auto c=cargo();auto ui=c;Dropped_Item_Manager d;ck(!release(c,d)&&c&&ui->slots.size()==81&&d.size()==0,"open UI holds cargo");ui.reset();release(c,d);ck(!c&&complete(d),"close releases cargo");release(c,d);ck(complete(d)&&d.size()==3,"no duplicate");}
 for(int n=1;n<=3;++n){auto c=cargo(n);Dropped_Item_Manager d;release(c,d);ck(!c&&complete(d,n),"all attached chests");}
 {auto c=std::make_shared<Block_Entity>();c->slots.resize(27);Dropped_Item_Manager d;release(c,d);ck(!c&&d.size()==1&&d.get_items()[0].stack.type==B::Chest,"empty chest still drops");}
 {auto c=cargo();std::stringstream ss;Carrier_Save::write(ss,{1,20,3},0,c.get());Carrier_Save::Record r;
 #ifdef BASELINE
 bool accepted=false; // old save excluded dying carriers; old parser rejected zero HP
 #else
 bool accepted=Carrier_Save::read(ss,r,1024,true);
 #endif
 ck(accepted&&r.health==0&&r.cargo.slots.size()==81,"dead cargo roundtrip");if(accepted){auto restored=std::make_shared<Block_Entity>(std::move(r.cargo));Dropped_Item_Manager d;release(restored,d);ck(complete(d),"restored cargo metadata and count");}else ck(false,"restored cargo metadata and count");}
 {auto c=cargo(1);std::stringstream ss;Carrier_Save::write(ss,{1,20,3},20,c.get());Carrier_Save::Record r;ck(Carrier_Save::read(ss,r,1024)&&r.health==20&&r.cargo.slots.size()==27,"legacy live record");}
 {std::stringstream ss;Carrier_Save::write(ss,{1,20,3},0,nullptr);Carrier_Save::Record r;ck(!Carrier_Save::read(ss,r,1024),"legacy rejects zero HP");}
 std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;}
