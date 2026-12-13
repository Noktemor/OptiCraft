// Production processing helpers and real JSON persistence; fixture registry.
#include "world/crafting/Furnace.h"
#include "world/crafting/Infusion.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/logic/Hopper.h"
#include "world/logic/Copper_Assembler.h"
#include "world/logic/Compost_Transfer.h"
#ifndef BASELINE
#include "world/storage/Coffer_Payload.h"
#endif
#include <iostream>
#include <fstream>
#include <limits>
#include <random>
using B=Block_Types;
using E=Block_Entity_Type;
constexpr B tool=static_cast<B>(82);
Block_Registry::Block_Registry(){m_properties.resize(1024);for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="item"+std::to_string(i);m_properties[82].max_durability=100;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
bool Block_Registry::is_reserved(Block_ID) const{return false;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<size_t>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
Block_ID Block_Registry::get_block_id(const std::string& name)const{for(size_t i=1;i<m_properties.size();++i)if(m_properties[i].name==name)return static_cast<Block_ID>(i);return 0;}
Smelting_Registry::Smelting_Registry()=default;
Smelting_Registry& Smelting_Registry::get_instance(){static Smelting_Registry r;return r;}
const Smelting_Recipe* Smelting_Registry::find(B input) const {static const Smelting_Recipe rs[]={{B::Cobblestone,B::Stone,1,4.f},{B::Dirt,B::Stone,1,4.f},{B::Sand,B::Stone,2,4.f},{B::Iron_Ingot,tool,1,4.f},{B::Sugar,tool,2,4.f},{B::Wet_Sponge,B::Sponge,1,4.f}};for(auto& r:rs)if(r.input==input)return &r;return nullptr;}
float Smelting_Registry::get_fuel_time(B b)const{return b==B::Coal?8.f:b==B::Lava_Bucket?1000.f:0.f;}
#ifdef BASELINE
#include "legacy_furnace.inc"
#endif
static Furnace::Events step(Block_Entity& e,float dt){
#ifdef BASELINE
return legacy_tick(e,dt,Smelting_Registry::get_instance());
#else
return Furnace::tick(e,dt,Smelting_Registry::get_instance());
#endif
}
static Block_Entity furnace(B input=B::Cobblestone){auto e=Block_Entity::make(E::Furnace);e.slots[0]={input,2};e.slots[1]={B::Coal,2};e.furnace_input=input;return e;}
static Block_Entity infusion(){auto e=Block_Entity::make(E::Infusion_Station);e.slots[0]={B::Alchemy_Base,2};e.slots[1]={B::Sugar,2};e.infusion_input=e.slots[0].type;e.infusion_reagent=e.slots[1].type;return e;}
int main(int argc,char**argv){int passed=0,total=0;auto ck=[&](bool b,const char* name){++total;passed+=b;if(!b)std::cout<<"FAIL "<<name<<'\n';};
{auto e=furnace();auto a=step(e,2.f);ck(a.ignited&&!a.completed&&e.slots[1].count==1&&e.cook_progress==2.f,"ignition");auto b=step(e,2.f);ck(!b.ignited&&b.completed&&e.slots[0].count==1&&e.slots[2].count==1,"completion");step(e,4.f);ck(e.slots[0].is_empty()&&e.slots[2].count==2&&e.slots[1].count==1,"last fuel tick");step(e,4.f);ck(e.slots[1].count==1&&!e.is_burning(),"no idle fuel use");}
{auto e=furnace();step(e,3.f);e.slots[0]={B::Dirt,2};auto r=step(e,1.f);ck(!r.completed&&e.cook_progress==1.f&&e.slots[2].is_empty(),"recipe switch same output");}
{auto e=furnace();step(e,3.f);e.slots[0]={};step(e,.1f);ck(e.cook_progress==0,"removed input reset");}
{auto e=furnace();e.burn_time_left=.125f;e.burn_time_total=8.f;e.cook_progress=3.5f;auto r=step(e,1.f);ck(!r.completed&&e.cook_progress==3.625f&&e.slots[0].count==2&&!e.is_burning(),"partial fuel time");}
{auto e=furnace();e.burn_time_left=.5f;e.burn_time_total=8.f;e.cook_progress=3.5f;ck(step(e,1.f).completed&&e.slots[2].count==1,"exact last fuel completion");}
for(int mode=0;mode<6;++mode){auto e=furnace(mode==1||mode==2?B::Iron_Ingot:mode==3?B::Sugar:mode==4?B::Sand:B::Cobblestone);if(mode==0){e.slots[2]={B::Stone,1};e.slots[2].custom_name="Protected name";}if(mode==1)e.slots[2]={tool,1};if(mode==2){e.slots[2]={tool,1,20};}if(mode==4)e.slots[2]={B::Stone,63};if(mode==5)e.slots[2]={B::Stone,64};auto out=e.slots[2];auto ev=step(e,4.f);ck(!ev.ignited&&!ev.completed&&e.slots[1].count==2&&e.slots[0].count==2&&e.slots[2].count==out.count&&Item_Stack_Transfer::same(e.slots[2],out),"reject blocked output without fuel");}
{auto e=furnace(B::Sand);e.slots[2]={B::Stone,62};ck(step(e,4.f).completed&&e.slots[2].count==64,"multi output exact capacity");}
for(float dt:{0.f,-1.f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){auto e=furnace();auto ev=step(e,dt);ck(!ev.ignited&&!ev.completed&&e.slots[1].count==2&&e.cook_progress==0&&!e.is_burning(),"invalid dt no mutation");}
{auto e=furnace();e.cook_progress=std::numeric_limits<float>::quiet_NaN();e.burn_time_left=std::numeric_limits<float>::infinity();e.burn_time_total=8;step(e,1.f);ck(e.cook_progress==1&&e.burn_time_left==7&&e.slots[1].count==1,"bad timers recovered");}
{auto e=infusion();ck(!Infusion::tick(e,2.f)&&e.cook_progress==2.f,"infusion partial");ck(Infusion::tick(e,2.f)&&e.slots[2].type==B::Potion_Speed&&e.slots[0].count==1&&e.slots[1].count==1,"infusion commit");e.slots[2].custom_name="Protected";ck(!Infusion::tick(e,4.f)&&e.slots[0].count==1&&e.slots[2].count==1,"infusion metadata mismatch");}
{auto e=infusion();Infusion::tick(e,3.f);e.slots[1]={B::Apple,2};ck(!Infusion::tick(e,1.f)&&e.cook_progress==1.f,"infusion changed reagent");}
{auto e=infusion();e.cook_progress=std::numeric_limits<float>::quiet_NaN();ck(!Infusion::tick(e,1.f)&&e.cook_progress==1.f&&e.slots[0].count==2,"infusion bad timer");}
{auto e=infusion();e.slots[2]={B::Potion_Speed,64};ck(!Infusion::tick(e,4.f)&&e.slots[0].count==2&&e.slots[1].count==2,"infusion full output");}
{auto e=furnace();auto h=Block_Entity::make(E::Hopper);h.slots[0]={B::Cobblestone,1};ck(Hopper::push(h,e,true,Smelting_Registry::get_instance())&&e.slots[0].count==3,"hopper feeds input");h.slots[0]={B::Coal,1};ck(Hopper::push(h,e,false,Smelting_Registry::get_instance())&&e.slots[1].count==3,"hopper feeds fuel");step(e,4.f);ck(Hopper::pull(e,h)&&e.slots[2].is_empty()&&h.slots[0].type==B::Stone,"hopper drains output");}
#ifndef BASELINE
{
    auto e=furnace(B::Wet_Sponge);e.slots[0].count=1;e.slots[1]={B::Lava_Bucket,1};
    ck(step(e,1.f).ignited&&e.slots[1].type==B::Iron_Bucket&&e.burn_time_left==999.f,
       "lava ignition leaves one empty bucket");
    ck(step(e,3.f).completed&&e.slots[2].type==B::Sponge&&e.slots[1].type==B::Water_Bucket,
       "wet sponge fills remaining empty bucket on recipe completion");
}
{
    auto e=furnace();e.slots[1]={B::Lava_Bucket,1};
    ck(step(e,4.f).completed&&e.slots[2].type==B::Stone&&e.slots[1].type==B::Iron_Bucket,
       "ordinary smelting leaves the returned bucket empty");
}
{
    auto e=furnace(B::Wet_Sponge);e.slots[1]={};e.burn_time_total=e.burn_time_left=8.f;
    ck(step(e,4.f).completed&&e.slots[2].type==B::Sponge&&e.slots[1].is_empty(),
       "drying without an empty bucket does not create one");
}
{
    auto e=furnace(B::Wet_Sponge);e.slots[1]={B::Lava_Bucket,1};e.slots[2]={B::Stone,1};
    ck(!step(e,4.f).ignited&&e.slots[1].type==B::Lava_Bucket&&e.slots[0].count==2,
       "blocked output neither ignites lava nor creates a bucket");
}
#endif
// Real save/load path, including migration from an older JSON without the recipe key.
const std::filesystem::path path=argv[1];Block_Entity_Map m,loaded;auto e=furnace();step(e,1.25f);m.emplace(glm::ivec3{1,2,3},e);auto i=infusion();Infusion::tick(i,1.5f);m.emplace(glm::ivec3{2,2,3},i);
ck(Block_Entity_Store::save(path,m)&&Block_Entity_Store::load(path,loaded),"snapshot round trip");if(loaded.size()==2){auto& f=loaded.at({1,2,3});ck(f.furnace_input==B::Cobblestone&&f.cook_progress==1.25f&&f.burn_time_left==6.75f&&f.slots[0].count==2&&f.slots[1].count==1,"furnace recipe identity persisted");ck(step(f,2.75f).completed,"resume furnace");auto& a=loaded.at({2,2,3});ck(a.cook_progress==1.5f&&Infusion::tick(a,2.5f),"resume infusion");}
{std::ofstream out(path);out<<"{\"entities\":[{\"x\":1,\"y\":2,\"z\":3,\"type\":\"furnace\",\"burn_left\":4,\"burn_total\":8,\"cook\":3,\"slots\":[{\"slot\":0,\"item\":\"item"<<int(B::Cobblestone)<<"\",\"count\":2},{\"slot\":1,\"item\":\"item"<<int(B::Coal)<<"\",\"count\":1}]}]}";}
ck(Block_Entity_Store::load(path,loaded),"legacy snapshot read");if(loaded.size()==1){auto& f=loaded.at({1,2,3});ck(f.cook_progress==0&&f.burn_time_left==4&&f.slots[0].count==2&&f.slots[1].count==1,"legacy progress reset only");}
#ifndef BASELINE
{
    auto coffer=Block_Entity::make(E::Rift_Coffer);coffer.slots[17]={B::Stone,37};
    Item_Stack packed;auto ordinary=Block_Entity::make(E::Chest);
    ck(Coffer_Payload::pack(coffer.slots,packed),"coffer snapshot prepares");
    ordinary.slots[8]=packed;Block_Entity_Map world;
    const glm::ivec3 storage{2,3,4},placed{3,3,4};
    world.emplace(storage,std::move(ordinary));world.emplace(placed,std::move(coffer));
    ck(Block_Entity_Store::save(path,world)&&Block_Entity_Store::load(path,loaded)&&loaded.size()==2,
       "ordinary chest and placed coffer reload");
    ck(loaded.contains(storage)&&Coffer_Payload::equal(loaded.at(storage).slots.at(8),packed)&&
       loaded.contains(placed)&&loaded.at(placed).slots.at(17).count==37,"coffer placement and bag retain slot identity");
}
#endif
#ifndef BASELINE
{
    auto player=Block_Entity::make(E::Record_Player);
    auto source=Block_Entity::make(E::Hopper),sink=Block_Entity::make(E::Hopper);
    auto& smelt=Smelting_Registry::get_instance();
    source.slots[0]={B::Stone,1};
    ck(!Hopper::push(source,player,true,smelt)&&source.slots[0].count==1,
       "automation rejects non-disc items");
    source.slots[0]={B::Rift_Disc,1};
    ck(Hopper::push(source,player,true,smelt)&&source.slots[0].is_empty(),
       "automation starts a stored record");
    source.slots[0]={B::Dawn_Disc,1};
    ck(!Hopper::push(source,player,true,smelt)&&source.slots[0].count==1,
       "automation leaves the next disc in the hopper");
    ck(Record_Player::playing(player)&&!Hopper::pull(player,sink),
       "hopper extraction waits for completion");
    for(int i=0;i<100;++i)Record_Player::tick(player);
    const uint16_t remaining=player.record_ticks_left;
    Block_Entity_Map world;world.emplace(glm::ivec3{3,4,5},player);
    ck(Block_Entity_Store::save(path,world)&&Block_Entity_Store::load(path,loaded)&&
       loaded.at({3,4,5}).record_ticks_left==remaining&&
       Record_Player::comparator_output(loaded.at({3,4,5}))==2,
       "record remaining playback and analog level survive real world snapshot");
    auto& restored=loaded.at({3,4,5});
    bool active=true;
    for(unsigned i=1;i<remaining;++i)active&=Record_Player::tick(restored);
    ck(active&&!Record_Player::tick(restored)&&Record_Player::comparator_output(restored)==2,
       "record stops exactly on time without losing analog level");
    ck(Hopper::pull(restored,sink)&&sink.slots[0].type==B::Rift_Disc&&
       Record_Player::comparator_output(restored)==0,"finished disc reaches hopper");
}
#endif
#ifndef BASELINE
{
    auto assembler=Block_Entity::make(E::Copper_Assembler);
    assembler.assembler_mask=3;
    auto hopper=Block_Entity::make(E::Hopper);hopper.slots[0]={B::Stone,2};
    ck(Copper_Assembler::analog(assembler)==2,"disabled slots signal occupied with no items");
    const auto& smelt=Smelting_Registry::get_instance();
    ck(Hopper::push(hopper,assembler,true,smelt)&&assembler.slots[2].count==1&&
       Copper_Assembler::analog(assembler)==3,"first auto-fill skips both disabled cells");
    ck(Hopper::push(hopper,assembler,true,smelt)&&assembler.slots[3].count==1&&
       assembler.slots[0].is_empty()&&assembler.slots[1].is_empty()&&Copper_Assembler::analog(assembler)==4,
       "second auto-fill balances and comparator includes stores and masks");
    const glm::ivec3 pos{7,8,9};Block_Entity_Map world;world.emplace(pos,assembler);
    ck(Block_Entity_Store::save(path,world)&&Block_Entity_Store::load(path,loaded)&&
       loaded.at(pos).assembler_mask==3&&loaded.at(pos).slots[2].count==1&&
       Copper_Assembler::analog(loaded.at(pos))==4,"persisted mask retains exact cells and actual contents");
    // Even a hand-edited snapshot cannot silently destroy an ingredient.
    world.at(pos).slots[0]={B::Stone,1};
    ck(Block_Entity_Store::save(path,world)&&Block_Entity_Store::load(path,loaded)&&
       !loaded.at(pos).assembler_disabled(0)&&loaded.at(pos).assembler_disabled(1)&&
       loaded.at(pos).slots[0].count==1,"occupied cells win over a malformed conflicting mask");
}
#endif
#ifndef BASELINE
{
    auto source=Block_Entity::make(E::Hopper);
    source.slots[0]={B::Stone,1};
    source.slots[1]={B::Bread,2};
    int offered=0;
    auto feed=[&](B item){++offered;return item==B::Bread;};
    ck(!Compost_Transfer::feed_from_hopper(source,7,feed)&&offered==0&&source.slots[1].count==2,
       "a maturing composter does not draw another ingredient");
    ck(!Compost_Transfer::feed_from_hopper(source,0,[](B){return false;})&&source.slots[1].count==2,
       "failed compost insertion preserves source");
    ck(Compost_Transfer::feed_from_hopper(source,0,feed)&&offered==1&&source.slots[0].count==1&&source.slots[1].count==1,
       "upper hopper consumes exactly one compatible item");
    auto dropper=Block_Entity::make(E::Copper_Dropper);
    dropper.slots[0]={B::Bread,3};
    dropper.slots[3]={B::Stone,1};
    ck(!Compost_Transfer::feed_one(dropper.slots[3],0,feed)&&dropper.slots[0].count==3,
       "dropper does not scan other slots when its chosen item is unsuitable");
    ck(!Compost_Transfer::feed_one(dropper.slots[0],8,feed)&&dropper.slots[0].count==3,
       "dropper does not consume the selected item into a full composter");
    ck(Compost_Transfer::feed_one(dropper.slots[0],0,feed)&&dropper.slots[0].count==2&&dropper.slots[3].count==1,
       "dropper feeds one chosen item without altering another slot");
    auto sink=Block_Entity::make(E::Hopper);
    int collected=0;auto collect=[&]{++collected;return true;};
    ck(!Compost_Transfer::collect_into_hopper(sink,7,collect)&&collected==0,
       "hopper cannot remove unfinished compost");
    for(auto& item:sink.slots)item={B::Stone,64};
    ck(!Compost_Transfer::collect_into_hopper(sink,8,collect)&&collected==0,
       "full hopper leaves ready composter untouched");
    sink.slots[2]={B::Bone_Meal,1};
    ck(!Compost_Transfer::collect_into_hopper(sink,8,[]{return false;})&&sink.slots[2].count==1,
       "failed compost reset does not publish bone meal");
    ck(Compost_Transfer::collect_into_hopper(sink,8,collect)&&collected==1&&sink.slots[2].count==2,
       "ready compost resets exactly once and publishes one bone meal");
}
#endif
// Exact integer/quarter-second steps; resource conservation with random recipe changes and automation.
std::mt19937 rng(20261210);for(int j=0;j<1000;++j){auto f=furnace();int produced=0,consumed=0,coal_used=0;bool ok=true;for(int t=0;t<40;++t){if(rng()%4==0&&f.slots[0].is_empty())f.slots[0]={rng()%2?B::Dirt:B::Cobblestone,2};if(rng()%5==0&&f.slots[1].is_empty())f.slots[1]={B::Coal,2};if(rng()%4==0&&!f.slots[2].is_empty())f.slots[2]={};int a=f.slots[0].count,b=f.slots[1].count,c=f.slots[2].count;auto r=step(f,.25f);produced+=f.slots[2].count-c;consumed+=a-f.slots[0].count;coal_used+=b-f.slots[1].count;ok&=(r.completed==(a!=f.slots[0].count))&&(r.ignited==(b!=f.slots[1].count))&&f.cook_progress>=0&&f.cook_progress<4.f;}ck(ok&&produced==consumed&&produced*4.f<=coal_used*8.f,"randomized conservation");}
std::filesystem::remove(path);std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;}
