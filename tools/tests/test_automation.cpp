#include "world/logic/Hopper.h"
#include "world/logic/Hopper_Cooldown.h"
#include "world/logic/Hopper_Schedule.h"
#include "world/logic/Copper_Automation.h"
#include "world/logic/Copper_Meter.h"
#include "world/logic/Logic_Manager.h"
#include "world/logic/Piston_Entities.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/crafting/Recipe.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <cassert>
#include <iostream>
#include <map>
#include <sstream>
using B=Block_Types;using E=Block_Entity_Type;
int main(){
 assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 auto& reg=Block_Registry::get_instance();const auto& smelt=Smelting_Registry::get_instance();
 assert(reg.get_block_id("Hopper")==419&&reg.get_block_id("Copper Meter")==680);
 assert(block_entity_type_for(B::Hopper)==E::Hopper);
 assert(block_entity_type_from_name(block_entity_type_name(E::Hopper))==E::Hopper);
 const auto hopper=[](){return Block_Entity::make(E::Hopper);};
 const auto chest=[](){return Block_Entity::make(E::Chest);};
 assert(hopper().slots.size()==5);
 unsigned transfers=0;
 for(int n=1;n<=64;++n)for(int d=0;d<=64;++d){
    auto h=hopper(),c=chest();h.slots[0]={B::Stone,n};for(auto& s:c.slots)s={B::Stone,64};c.slots[0]={B::Stone,d};
    const bool moved=Hopper::push(h,c,true,smelt);assert(moved==(d<64));
    assert(h.slots[0].count==n-int(moved)&&c.slots[0].count==d+int(moved));
    ++transfers;
 }
 auto c=chest(),h=hopper();auto f=Block_Entity::make(E::Furnace);
 h.slots[0]={B::Iron_Ore,3};assert(Hopper::push(h,f,true,smelt)&&f.slots[0].count==1);
 assert(!Hopper::push(h,f,false,smelt));h.slots[0]={B::Charcoal,3};assert(Hopper::push(h,f,false,smelt)&&f.slots[1].count==1);
 f.slots[2]={B::Iron_Ingot,2};assert(Hopper::pull(f,h)&&f.slots[2].count==1&&h.slots[1].type==B::Iron_Ingot);
 assert(!Hopper::push(h,h,true,smelt)&&!Hopper::pull(h,h));
 Item_Stack named{static_cast<B>(reg.get_block_id("Iron Sword")),1};named.damage=9;named.enchant_sharpness=3;named.custom_name="Northern Blade";c.slots[0]=named;
 assert(Hopper::pull(c,h)&&c.slots[0].is_empty()&&Hopper::same(h.slots[2],named));
 for(glm::ivec3 d: {glm::ivec3(1,0,0),glm::ivec3(-1,0,0),glm::ivec3(0,0,1),glm::ivec3(0,0,-1),glm::ivec3(0,-1,0)})assert(Hopper::offset(Hopper::direction(d))==d);
 auto file=std::filesystem::temp_directory_path()/"opticraft_hopper_test.json";Block_Entity_Map saved,loaded;saved.emplace(glm::ivec3(-32,64,1),h);assert(Block_Entity_Store::save(file,saved));assert(Block_Entity_Store::load(file,loaded));std::filesystem::remove(file);
 assert(loaded.size()==1&&loaded.begin()->second.type==E::Hopper&&Hopper::same(loaded.begin()->second.slots[2],named));
 // Persistent cooldown: save/load at all eight remaining tick values using
 // real Block_Entity_Store and check an older snapshot without this field.
 for (unsigned remaining=0;remaining<=8;++remaining) {
     const uint64_t now=700;
     const uint64_t ready=Hopper_Cooldown::deadline(now,static_cast<uint8_t>(remaining));
     assert(Hopper_Cooldown::remaining(ready,now)==remaining);
     assert(Hopper_Cooldown::remaining(ready,ready)==0);
     auto persisted=hopper();persisted.slots[2]=named;persisted.hopper_cooldown_ticks=Hopper_Cooldown::remaining(ready,now);
     Block_Entity_Map save_one,read_one;save_one.emplace(glm::ivec3(-32,64,1),persisted);
     assert(Block_Entity_Store::save(file,save_one));
     assert(!std::filesystem::exists(std::filesystem::path(file.string()+".tmp")));
     assert(Block_Entity_Store::load(file,read_one));
     assert(read_one.size()==1);const auto& loaded_hopper=read_one.begin()->second;
     assert(loaded_hopper.hopper_cooldown_ticks==remaining&&Hopper::same(loaded_hopper.slots[2],named));
     assert(Hopper_Cooldown::remaining(Hopper_Cooldown::deadline(0,loaded_hopper.hopper_cooldown_ticks),0)==remaining);
     std::filesystem::remove(file);
 }
 // Java Edition hopper-to-hopper timing depends on receiver tick order.
 // Earlier receiver: seven ticks; later receiver: eight ticks.
 static_assert(Hopper_Cooldown::transfer_ticks == 8);
 static_assert(Hopper_Cooldown::incoming_empty_ticks == 7);
 {
     auto source=hopper(),receiver=hopper();source.slots[0]={B::Stone,2};
     const bool was_empty=std::all_of(receiver.slots.begin(),receiver.slots.end(),
         [](const Item_Stack& s){return s.is_empty();});
     assert(was_empty&&Hopper::push(source,receiver,true,smelt));
     assert(source.slots[0].count==1&&receiver.slots[0].count==1);
     const uint64_t first_tick=700;
     for (bool receiver_first : {false,true}) {
         const Hopper_Schedule::Key source_key{31,64,0};
         const Hopper_Schedule::Key destination_key{receiver_first?30:32,64,0};
         Hopper_Schedule::Resident_Order resident;
         if(receiver_first)resident.insert(destination_key);
         resident.insert(source_key);
         if(!receiver_first)resident.insert(destination_key);
         std::uint8_t receiver_delay=0;
         resident.tick(first_tick,[&](const auto& p){
             if(p==source_key) receiver_delay=Hopper_Schedule::empty_receiver_delay(
                 resident,destination_key,first_tick);
         });
         assert(receiver_delay==(receiver_first?7:8));
         const uint64_t receiver_ready=Hopper_Cooldown::deadline(first_tick,receiver_delay);
         const uint64_t sender_ready=Hopper_Cooldown::deadline(first_tick,Hopper_Cooldown::transfer_ticks);
         for(uint64_t offset=0;offset<8;++offset){
             assert((receiver_ready>first_tick+offset)==(offset<receiver_delay));
             assert(sender_ready>first_tick+offset);
         }
         assert(sender_ready==first_tick+8);
     }
 }
 // Unloaded chunk freezes time: the same remaining delay survives arbitrarily
 // long absence, including crossing the previous ready deadline.
 for(uint64_t old=0;old<=8;++old)for(uint64_t sleeping=0;sleeping<=2048;sleeping+=17){
     const uint64_t paused_at=1000,old_ready=Hopper_Cooldown::deadline(paused_at,static_cast<uint8_t>(old));
     const uint64_t reloaded_at=paused_at+sleeping;
     const uint64_t new_ready=Hopper_Cooldown::resume_after_unload(old_ready,paused_at,reloaded_at);
     assert(Hopper_Cooldown::remaining(new_ready,reloaded_at)==old);
     assert(Hopper_Cooldown::remaining(new_ready,new_ready)==0);
     if(old)assert(Hopper_Cooldown::remaining(new_ready,new_ready-1)==1);
 }
 std::cout << "hopper timing: 7/8-tick incoming by receiver tick order, 8-tick transfer, frozen unload/reload OK\n";
 assert(Hopper_Cooldown::remaining(850,700)==8); // future/corrupt deadline clamps
 assert(Hopper_Cooldown::remaining(699,700)==0); // expired deadline
 {
     // Legacy JSON without cooldown must continue to load with a ready hopper.
     auto legacy=hopper();Block_Entity_Map older,loaded_old;older.emplace(glm::ivec3(1,2,3),legacy);
     assert(Block_Entity_Store::save(file,older));
     assert(Block_Entity_Store::load(file,loaded_old));
     assert(loaded_old.at(glm::ivec3(1,2,3)).hopper_cooldown_ticks==0);
     std::filesystem::remove(file);
 }
 for(int a=0;a<16;++a)for(int b=0;b<16;++b){assert(Copper_Meter::compare(a,b,false)==(a>=b?a:0));assert(Copper_Meter::compare(a,b,true)==std::max(0,a-b));}
 for(int n=0;n<=320;++n){auto v=hopper();for(int i=0;i<5;++i)v.slots[i]={B::Stone,std::clamp(n-i*64,0,64)};assert(Copper_Meter::fullness(v)==(n?1+(14*n)/320:0));}
 auto full=chest(),empty=chest();for(auto& s:full.slots)s={B::Stone,64};assert(Copper_Meter::fullness(full,&empty)==8);assert(Copper_Meter::fullness(full)==15);
 // Execute the actual logic step on an in-memory world straddling x=31/32.
 std::map<Copper_Logic_Key,std::pair<B,uint8_t>> world;
 world[{31,0,0}]={B::Copper_Meter,Block_Meta::facing_east};world[{32,0,0}]={B::Copper_Wire,0};world[{33,0,0}]={B::Copper_Lamp,0};world[{30,0,0}]={B::Chest,0};world[{31,-1,0}]={B::Stone,0};
 int rear=8;bool loaded_boundary=true,lock=false;
 auto get=[&](int x,int y,int z){auto it=world.find({x,y,z});return it==world.end()?std::pair{B::Air,uint8_t(0)}:it->second;};
 Logic_Manager::World_Access w{[&](int x,int y,int z){return get(x,y,z).first;},[&](int x,int y,int z){return get(x,y,z).second;},[&](int x,int y,int z,B b,uint8_t m){world[{x,y,z}]={b,m};},[&](int x,int,int){return loaded_boundary||x<32;},{},[&](glm::ivec3 p)->std::optional<int>{if(p==glm::ivec3(30,0,0))return rear;return std::nullopt;},[&](const std::function<bool(glm::ivec3)>& powered){lock=powered({32,0,0});}};
 auto restart=[](Logic_Manager& l){std::stringstream data;l.save(data);Logic_Manager restored;assert(restored.load(data));l=std::move(restored);};
 Logic_Manager logic;for(int x=31;x<=33;++x)logic.track({x,0,0});
 // A change is applied after two game ticks, then wire power is refreshed.
 auto ticks=[&](Logic_Manager& l,int n){for(int i=0;i<n;++i)l.step(w);};
 logic.step(w);assert(Copper_Meter::output(get(31,0,0).second)==0);restart(logic);
 logic.step(w);assert(Copper_Meter::output(get(31,0,0).second)==0);
 logic.step(w);assert(Copper_Meter::output(get(31,0,0).second)==8&&lock&&get(33,0,0).first==B::Copper_Lamp_On);
 // Java lateral input is a directional diode or wire, not a bare lever.
 world[{31,0,1}]={B::Repeater_On,Block_Meta::facing_north};logic.track({31,0,1});
 // Keep the repeater powered from behind.
 world[{31,0,2}]={B::Lever_On,0};logic.track({31,0,2});
 ticks(logic,3);assert(Copper_Meter::output(get(31,0,0).second)==0&&get(33,0,0).first==B::Copper_Lamp);
 world[{31,0,1}]={B::Air,0};world[{31,0,2}]={B::Air,0};assert(logic.interact(w,{31,0,0}));ticks(logic,3);assert((get(31,0,0).second&4)&&Copper_Meter::output(get(31,0,0).second)==8);
 rear=0;ticks(logic,3);assert(Copper_Meter::output(get(31,0,0).second)==0);
 loaded_boundary=false;rear=15;ticks(logic,3);assert(get(33,0,0).first==B::Copper_Lamp);
 std::array<Item_Stack,9> grid{};for(int i:{1,3,5})grid[i]={B::Signal_Clamp,1};grid[4]={B::Copper_Wire,1};for(int i:{6,7,8})grid[i]={B::Stone,1};const auto* recipe=Recipe_Registry::get_instance().match(grid);assert(recipe&&recipe->output_type==B::Copper_Meter);
 // New production logic: pulse latching, four-game-tick delay, no repeat while held.
 assert(reg.get_block_id("Copper Dispenser")==681&&reg.get_block_id("Copper Dropper")==682&&reg.get_block_id("Copper Daylight")==683);
 for(auto t:{B::Copper_Dispenser,B::Copper_Dropper}){
    auto container=Block_Entity::make(block_entity_type_for(t));assert(container.slots.size()==9);
    assert(block_entity_type_from_name(block_entity_type_name(container.type))==container.type);
    container.slots[3]=named;auto restored=hopper();assert(Hopper::pull(container,restored)&&Hopper::same(restored.slots[0],named));
    assert(Hopper::push(restored,container,true,smelt)&&Hopper::same(container.slots[0],named));
 }
 for(int amount=1;amount<=64;++amount)for(int free=0;free<=64;++free){
    auto v=hopper();for(auto& slot:v.slots)slot={B::Stone,64};v.slots[2].count=64-free;
    Item_Stack drop{B::Stone,amount};const int inserted=Hopper::insert_stack(drop,v);
    assert(inserted==std::min(amount,free));assert(drop.count==amount-inserted);assert(v.slots[2].count==64-free+inserted);
 }
 for(int f=0;f<6;++f){const auto d=Copper_Automation::direction(f);assert(glm::dot(glm::vec3(d),glm::vec3(d))==1.f);assert(d==Copper_Automation::direction(f|8));}
 assert(Copper_Automation::daylight(15,0,1,false)==15);
 assert(Copper_Automation::daylight(15,11,-1,false)==0);
 assert(Copper_Automation::daylight(15,11,-1,true)==11);
 assert(Copper_Automation::daylight(0,0,1,true)==15);
 for(int sky=0;sky<=15;++sky)for(int dark=0;dark<=11;++dark)for(int i=0;i<=20;++i){
    const float elev=(i-10)/10.f;const int n=Copper_Automation::daylight(sky,float(dark),elev,false), inv=Copper_Automation::daylight(sky,float(dark),elev,true);
    assert(n>=0&&n<=15&&inv>=0&&inv<=15);assert(n<=std::max(0,sky-dark));assert(inv==15-std::max(0,sky-dark));
 }
 // Replace previous test scene. The actual Logic_Manager is run at 20 Hz.
 world.clear();loaded_boundary=true;
 world[{31,0,0}]={B::Copper_Dispenser,1};world[{30,0,0}]={B::Lever_On,0};
 Logic_Manager pulse; pulse.track({31,0,0});pulse.track({30,0,0});
 unsigned fired=0;w.fire_actuator=[&](glm::ivec3 p,B t,uint8_t meta){assert(p==glm::ivec3(31,0,0)&&t==B::Copper_Dispenser&&(meta&7)==1);++fired;};
 pulse.step(w);assert(fired==0);world[{30,0,0}]={B::Lever,0};ticks(pulse,3);assert(fired==0);restart(pulse);pulse.step(w);assert(fired==1);
 world[{30,0,0}]={B::Lever_On,0};pulse.step(w);ticks(pulse,3);assert(fired==1);pulse.step(w);assert(fired==2);
 ticks(pulse,50);assert(fired==2);
 world[{30,0,0}]={B::Lever,0};pulse.step(w);world[{30,0,0}]={B::Lever_On,0};pulse.step(w);
 world[{31,0,0}]={B::Air,0};ticks(pulse,4);assert(fired==2);
 world.clear();world[{31,0,0}]={B::Copper_Daylight,0};world[{32,0,0}]={B::Copper_Wire,0};
 Logic_Manager day;day.track({31,0,0});day.track({32,0,0});
 w.daylight_signal=[](glm::ivec3,bool inverted){return inverted?4:11;};w.fire_actuator={};
 day.step(w);assert((get(31,0,0).second&15)==11);assert(day.interact(w,{31,0,0}));
 for(int i=0;i<20;++i)day.step(w);assert((get(31,0,0).second&31)==20);
 // Craftable production blocks: exercise the actual registry, not hand-written recipes.
 auto id=[&](const char* name){return static_cast<B>(reg.get_block_id(name));};
 grid={};for(int i:{0,1,2,3,5,6,8})grid[i]={id("Cobblestone"),1};grid[4]={id("Recurve Bow"),1};grid[7]={B::Copper_Wire,1};
 recipe=Recipe_Registry::get_instance().match(grid);assert(recipe&&recipe->output_type==B::Copper_Dispenser);
 grid[4]={};recipe=Recipe_Registry::get_instance().match(grid);assert(recipe&&recipe->output_type==B::Copper_Dropper);
 grid={};for(int i=0;i<3;++i){grid[i]={id("Glass"),1};grid[i+3]={B::Copper_Wire,1};grid[i+6]={B::Stone,1};}
 recipe=Recipe_Registry::get_instance().match(grid);assert(recipe&&recipe->output_type==B::Copper_Daylight);
 // Actual registry and metadata-dependent texture resolution for vertical pistons.
 for(auto t:{B::Piston,B::Sticky_Piston,B::Observer}){
    const auto& props=get_block_props(t);assert(props.orientation==Block_Orientation::Facing&&props.textures.has_front);
    for(uint8_t m:{4u,5u,12u,13u}){bool rotated=false;int face=(m&7u)==4u?Block_Face::pos_y:Block_Face::neg_y;
      assert(props.resolve_face_uv(face,m,rotated)==props.textures.front);assert(!rotated);
      assert(props.resolve_face_uv(face==Block_Face::pos_y?Block_Face::neg_y:Block_Face::pos_y,m,rotated)!=props.textures.front);}
 }
 world.clear();world[{31,0,0}]={B::Sticky_Piston,1};world[{31,1,0}]={B::Lever_On,0};
 world[{32,0,0}]={B::Slime_Block,0};world[{32,0,1}]={B::Stone,7};world[{32,0,-1}]={B::Obsidian,0};
 Logic_Manager advanced;advanced.track({31,0,0});advanced.track({31,1,0});
 int batches=0;w.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){++batches;for(const auto& e:edits)world[{e.pos.x,e.pos.y,e.pos.z}]={e.type,e.meta};};
 advanced.step(w);assert(batches==1&&get(33,0,1)==std::make_pair(B::Stone,uint8_t(7))&&get(32,0,-1).first==B::Obsidian);
 restart(advanced);advanced.step(w);advanced.step(w);assert(batches==1);
 world[{31,1,0}]={B::Lever,0};advanced.step(w);assert(batches==2&&get(32,0,1)==std::make_pair(B::Stone,uint8_t(7)));
 std::cout<<"Copper Logic snapshot: meter, pending dispenser and cross-chunk motion, real registry OK\n";
 // Real piston planner -> staged body transaction -> committed batch -> body move.
 // The first blocked attempt must not alter blocks or displace the body.
 world.clear();world[{31,0,0}]={B::Sticky_Piston,1};world[{31,1,0}]={B::Lever_On,0};world[{32,0,0}]={B::Slime_Block,0};
 world[{34,0,0}]={B::Obsidian,0};
 Logic_Manager body_logic;body_logic.track({31,0,0});body_logic.track({31,1,0});
 glm::vec3 body{33.7f,.1f,.5f};unsigned moves=0,stages=0;bool was_slime=false;
 w.piston_entities=[&](const auto& edits,const auto& cells,glm::ivec3 motion,std::function<void()>& commit){
    using namespace Piston_Entities;
    ++stages;assert(cells.size()==2&&cells[0].source==glm::ivec3(32,0,0)&&cells[0].slime);
    auto tx=std::make_shared<Transaction>(cells,motion,[&](glm::ivec3 p){
        for(const auto& e:edits)if(e.pos==p)return e.type==B::Piston_Head||get_block_props(e.type).is_solid;
        return get_block_props(get(p.x,p.y,p.z).first).is_solid;
    });
    if(!tx->consider(feet_box(body,.2f,.5f),[&](Push p){assert(get(33,0,0).first==B::Slime_Block);body+=p.delta;was_slime=p.slime;++moves;}))return false;
    commit=[tx]{tx->commit();};return true;
 };
 const int old_batches=batches;body_logic.step(w);assert(stages==1&&moves==0&&batches==old_batches&&get(32,0,0).first==B::Slime_Block);
 world.erase({34,0,0});body_logic.notify_block_changed({34,0,0});body_logic.step(w);
 assert(stages==2&&moves==1&&was_slime&&batches==old_batches+1&&std::abs(body.x-34.201f)<.0001f);
 assert(get(32,0,0).first==B::Piston_Head&&get(33,0,0).first==B::Slime_Block);
 // Real registry: short pulse leaves the load across a chunk boundary.
 w.piston_entities={};world.clear();world[{31,0,0}]={B::Sticky_Piston,1};
 world[{31,1,0}]={B::Lever_On,0};world[{32,0,0}]={B::Stone,7};
 Logic_Manager short_pulse;short_pulse.track({31,0,0});short_pulse.track({31,1,0});
 short_pulse.step(w);short_pulse.step(w);world[{31,1,0}]={B::Lever,0};short_pulse.step(w);
 assert(get(32,0,0).first==B::Air&&get(33,0,0)==std::make_pair(B::Stone,uint8_t(7)));
 // An active-state component produces its normal item once, after commit.
 world.clear();world[{31,0,0}]={B::Piston,1};world[{31,1,0}]={B::Lever_On,0};
 world[{32,0,0}]={B::Stone,7};world[{33,0,0}]={B::Repeater_On,1};
 Logic_Manager fragile;fragile.track({31,0,0});fragile.track({31,1,0});unsigned drops=0;
 w.piston_drop=[&](const Logic_Manager::Block_Edit& e){
   assert(e.pos==glm::ivec3(33,0,0)&&e.type==B::Repeater_On&&e.meta==1);
   assert(Logic_Manager::item_of(e.type)==B::Repeater&&get(33,0,0)==std::make_pair(B::Stone,uint8_t(7)));++drops;
 };
 w.piston_entities=[](const auto&,const auto&,glm::ivec3,std::function<void()>&){return false;};
 fragile.step(w);assert(drops==0&&get(33,0,0).first==B::Repeater_On);
 w.piston_entities={};fragile.step(w);assert(drops==1);fragile.step(w);fragile.step(w);assert(drops==1);
 std::cout<<"short pulse and fragile component drop: real registry, boundary, rejected body transaction OK\n";
 std::cout<<"piston body integration: blocked transaction, retry, slime descriptor, cross-chunk commit order OK\n";
 std::cout<<"advanced piston real registry: vertical UV and cross-chunk sticky batch OK\n";
 std::cout<<"automation II: 4160 loose stack transfers, 4032 daylight combinations, 6 directions, pulse/hold/cancel and real recipes OK\n";
 std::cout<<"automation: "<<transfers<<" transfer cases, 512 signal cases, 321 fullness states, metadata/save/furnace/recipe/circuit OK\n";
}
