#include "world/storage/World_Replay.h"
#include "world/crafting/Recipe.h"
#include <iostream>
#include <random>
#include <chrono>
#include <cstdlib>
#include <new>
namespace T=World_Transaction;
using I=T::Inventory_Codec;using D=T::Domain;using S=T::Replay_Status;using B=Block_Types;
// Actual Inventory implementation, model registry and crafting recipes.
Block_Registry::Block_Registry(){m_properties.resize(1024);for(int n:{1,2,3,108,109,535}){m_properties[n].name="item";m_properties[n].show_in_creative=true;}m_properties[108].max_durability=100;m_properties[109].max_durability=200;m_properties[109].armor_slot=Armor_Slot::Head;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID id)const{return id==535;}
Recipe_Registry::Recipe_Registry()=default;
Recipe_Registry& Recipe_Registry::get_instance(){static Recipe_Registry r;return r;}
const Recipe* Recipe_Registry::match(const std::array<Item_Stack,9>&)const{return nullptr;}
static int fail_after=-1;
void* operator new(size_t n){if(fail_after==0)throw std::bad_alloc();if(fail_after>0)--fail_after;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,size_t)noexcept{std::free(p);}void operator delete[](void* p,size_t)noexcept{std::free(p);}
int main(){
    int total=0,pass=0;auto ck=[&](bool b,const char* l){++total;pass+=b;if(!b)std::cerr<<"FAIL "<<l<<'\n';};
    Inventory inv;I::State state;state.mode=Game_Mode::Survival;state.selected=8;state.xp=2000000000;state.items[0]={B::Grass,64};
    state.items[27]={static_cast<B>(108),1,199,3,5,3,5,5,3,4,"Клинок длинное имя"};
    state.items[36]={B::Dirt,3};state.items[40]={static_cast<B>(109),1,9};state.items[44]={B::Grass,5};state.items[45]={B::Dirt,7};
    auto bytes=I::encode(state);if(!bytes)return 2;ck(I::restore(inv,*bytes)&&I::capture(inv)==bytes,"actual inventory roundtrip all groups");
    ck(inv.get_mode()==Game_Mode::Survival&&inv.total_xp()==2000000000&&inv.get_selected_index()==8&&inv.get_armor_slot(0).damage==9&&inv.has_pending_container_return(),"all fields restored");
    ck(T::item_bytes(state.items[27])==T::item_bytes(*T::item_state(*T::item_bytes(state.items[27]))),"item metadata canonical");
    ck(T::item_bytes({})==std::string(1,'\0'),"canonical empty");
    auto old=I::capture(inv);for(size_t i=0;i<bytes->size();++i)ck(!I::restore(inv,std::string_view(*bytes).substr(0,i))&&I::capture(inv)==old,"truncated inventory atomic refusal");
    ck(!I::restore(inv,*bytes+"x")&&I::capture(inv)==old,"trailing bytes");
    for(int j=0;j<12;++j){auto bad=state;switch(j){case 0:bad.selected=9;break;case 1:bad.xp=2000000001;break;case 2:bad.mode=static_cast<Game_Mode>(2);break;case 3:bad.items[0].count=65;break;case 4:bad.items[0].type=static_cast<B>(999);break;case 5:bad.items[0].type=static_cast<B>(535);break;case 6:bad.items[27].damage=250;break;case 7:bad.items[27].enchant_efficiency=6;break;case 8:bad.items[40]=bad.items[0];break;case 9:bad.items[0].custom_name=" leading";break;case 10:bad.items[0].damage=1;break;case 11:bad.items[1].count=1;break;}ck(!I::encode(bad),"invalid logical state");}
    Inventory creative;creative.click_palette_slot(0);ck(creative.carried_is_infinite(),"infinite palette fixture");auto c=I::capture(creative);auto cs=I::decode(*c);ck(cs&&cs->items[44].is_empty(),"infinite cursor excluded");ck(I::restore(creative,*c)&&!creative.carried_is_infinite()&&!creative.has_carried_stack(),"infinite cursor not recreated");
    for(int n=0;n<30;++n){Inventory dst;auto base=I::capture(dst);fail_after=n;bool ok=I::restore(dst,*bytes);fail_after=-1;ck(I::capture(dst)==(ok?bytes:base),"allocation failure restore atomic");}
    std::mt19937 rng(20261210);for(int n=0;n<1000;++n){I::State st;st.xp=rng()%2000000001;st.selected=rng()%9;for(size_t j=0;j<36;++j)if(rng()%3==0)st.items[j]={B::Grass,int(1+rng()%64)};auto wire=I::encode(st);auto decoded=wire?I::decode(*wire):std::nullopt;ck(decoded&&I::encode(*decoded)==wire,"random inventory roundtrip");}
    for(int n=0;n<1000;++n){auto wire=*bytes;wire[rng()%wire.size()]^=static_cast<char>(1u<<(rng()%8));auto decoded=I::decode(wire);ck(!decoded||I::encode(*decoded)==wire,"mutated inventory canonical or rejected");}
    T::Key bk{D::Block,"overworld",1,2,3,0},ik{D::Player_Inventory,"",0,0,0,0};auto newer=state;newer.items[0].count--;auto nb=I::encode(newer);auto newest=newer;newest.items[0].count--;auto nc=I::encode(newest);
    T::Batch a{{bk,1,T::block_bytes({1,0}),T::block_bytes({2,0})},{ik,1,bytes,nb}},b{{bk,1,T::block_bytes({2,0}),T::block_bytes({3,0})},{ik,1,nb,nc}};
    T::Replay_Overlay base{{bk,a[0].before},{ik,bytes}},after{{bk,a[0].after},{ik,nb}};
    auto read=[&](const T::Key& k)->T::Read_State{auto it=base.find(k);if(it==base.end())return {};return T::Read_State{it->second};};
    auto r=T::stage_replay(std::vector<T::Batch>{a,b},read);ck(r.status==S::Ready&&r.applied==2&&r.overlay.at(ik)==nc&&r.overlay.at(bk)==b[0].after,"overlapping sequential batches");
    ck(base.at(ik)==bytes&&base.at(bk)==a[0].before,"base immutable");
    r=T::stage_replay(std::vector<T::Batch>{a,a},read);ck(r.status==S::Ready&&r.applied==1&&r.already_applied==1,"repeat single batch idempotent");
    base=after;r=T::stage_replay(std::vector<T::Batch>{a},read);ck(r.status==S::Ready&&r.applied==0&&r.already_applied==1,"all after");
    base[bk]=a[0].before;r=T::stage_replay(std::vector<T::Batch>{a},read);ck(r.status==S::Conflict&&r.overlay.empty(),"mixed before after rejected");
    base[ik]=bytes;auto wrong=b;wrong[0].before=T::block_bytes({4,0});r=T::stage_replay(std::vector<T::Batch>{a,wrong},read);ck(r.status==S::Conflict&&r.overlay.empty()&&r.applied==0,"later conflict discards entire overlay");
    wrong=a;wrong[1].after="bad";r=T::stage_replay(std::vector<T::Batch>{wrong},read);ck(r.status==S::Invalid&&r.overlay.empty(),"opaque inventory invalid");
    wrong=a;wrong.push_back({{D::Entity,"overworld",0,0,0,1},1,{},"x"});r=T::stage_replay(std::vector<T::Batch>{wrong},read);ck(r.status==S::Unsupported&&r.overlay.empty(),"unsupported domain rejected");
    r=T::stage_replay(std::vector<T::Batch>{a},[](const T::Key&)->T::Read_State{return {};});ck(r.status==S::Unavailable&&r.overlay.empty(),"unavailable not air");
    r=T::stage_replay(std::vector<T::Batch>{a},[](const T::Key&)->T::Read_State{throw std::bad_alloc();});ck(r.status==S::Failed&&r.overlay.empty(),"reader exception");
    r=T::stage_replay(std::vector<T::Batch>{a},[](const T::Key&)->T::Read_State{return T::Read_State{std::in_place,std::nullopt};});ck(r.status==S::Conflict&&r.overlay.empty(),"absent object is not unavailable or air");
    wrong=a;wrong.push_back(a[0]);r=T::stage_replay(std::vector<T::Batch>{wrong},read);ck(r.status==S::Invalid&&r.overlay.empty(),"duplicate key invalid");
    const std::vector<T::Batch> both{a,b};for(int n=0;n<120;++n){fail_after=n;r=T::stage_replay(both,read);fail_after=-1;ck(r.status==S::Ready?(r.overlay.at(ik)==nc&&r.applied==2):(r.overlay.empty()&&r.applied==0&&r.already_applied==0),"allocation fault whole-prefix atomicity");}
    auto root=std::filesystem::temp_directory_path()/ ("oc-replay-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));std::filesystem::create_directory(root);struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code ec;std::filesystem::remove_all(p,ec);}} cleanup{root};
    World_Wal wal;World_Wal::Digest digest{1,2};ck(wal.create(root/"wal",digest)&&T::append(wal,a)==World_Wal::Result::Committed&&T::append(wal,b)==World_Wal::Result::Committed,"real WAL write");wal.close();ck(wal.open(root/"wal",digest),"real WAL reopen");r=T::stage_wal(wal,read);ck(r.status==S::Ready&&r.overlay.at(ik)==nc,"real WAL staged replay");ck(I::restore(inv,*r.overlay.at(ik))&&I::capture(inv)==nc,"restore real inventory from overlay");
    std::cout<<"WORLD REPLAY "<<pass<<'/'<<total<<'\n';return total!=pass;
}
