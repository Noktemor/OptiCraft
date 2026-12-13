#include "world/transport/Rail_Carts.h"
#include <cassert>
#include <set>
#include <sstream>

using B=Block_Types;
static constexpr auto pickaxe=static_cast<B>(97);
Block_Registry::Block_Registry(){
    m_properties.resize(1024);m_properties[5].is_solid=true;
    m_properties[static_cast<Block_ID>(B::Hopper)].is_solid=true;
    auto& gold=m_properties[static_cast<Block_ID>(B::Gold_Ingot)];gold.name="Gold Ingot";
    auto& tool=m_properties[static_cast<Block_ID>(pickaxe)];tool.name="Diamond Pickaxe";tool.max_durability=1561;
}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B b)const{return m_properties.at(static_cast<unsigned>(b));}

using Key=std::array<int,3>;
static Key key(glm::ivec3 p){return {p.x,p.y,p.z};}
int main(){
    std::set<Key> rails,solid;
    auto add=[&](glm::ivec3 p){rails.insert(key(p));solid.insert(key(p+glm::ivec3(0,-1,0)));};
    for(int z=0;z>=-4;--z)add({0,40,z});
    for(int x=1;x<=5;++x)add({x,40,-4});
    add({6,41,-4});add({7,41,-4});
    auto read=[&](glm::ivec3 p)->std::optional<B>{
        if(p.x>8)return {}; // a chunk that isn't loaded
        if(rails.contains(key(p)))return B::Mine_Rail;
        if(solid.contains(key(p)))return B::Stone;
        return B::Air;
    };
    assert(Rail_Carts::track({0,40,0},read));
    assert(Rail_Carts::dispenser_track({0,40,0},read).cell==glm::ivec3(0,40,0));
    assert(Rail_Carts::dispenser_track({0,41,0},read).cell==glm::ivec3(0,40,0));
    assert(!Rail_Carts::dispenser_track({0,42,0},read).cell);
    assert(Rail_Carts::dispenser_track({9,40,0},read).waiting);
    const auto slope=Rail_Carts::next_track({5,40,-4},1,read);
    assert(slope==glm::ivec3(6,41,-4));
    Rail_Carts carts;
    assert(carts.spawn({0,40,0},0)&&!carts.spawn({0,40,0},0));
    assert(carts.aim({.5f,40.4f,3.f},{0,0,-1},5.f)->index==0);
    assert(!carts.aim({.5f,40.4f,3.f},{0,0,1},5.f));
    assert(carts.board(0,{0,0,-1})&&!carts.erase(0));
    for(int n=0;n<110;++n)carts.tick({0,40,0},{1,0},read);
    const auto end=carts.ridden()->position();
    assert(end==glm::vec3(7.5f,41.08f,-3.5f));
    assert(carts.ridden()->speed==0.f);
    for(int n=0;n<24;++n)carts.tick(end,{-1,0},read);
    assert(carts.ridden()->position().x<6.4f);
    carts.dismount();
    std::stringstream snapshot;carts.write(snapshot);Rail_Carts resumed;
    assert(resumed.read(snapshot)&&!resumed.ridden()&&resumed.carts().size()==1);
    assert(glm::distance(resumed.carts()[0].position(),carts.carts()[0].position())<.0001f);
    assert(resumed.carts()[0].speed==0.f);
    std::istringstream corrupt("OPTICRAFT_RAIL_CARTS 1\n1\n0 40 0 15 40 2 0.5 1\n");
    assert(!resumed.read(corrupt)&&resumed.carts().size()==1);
    assert(resumed.erase(0)&&resumed.carts().empty());

    const auto sensor=glm::ivec3(0,40,-2);
    bool loaded=true;
    auto read_sensor=[&](glm::ivec3 p)->std::optional<B>{
        if(p!=sensor)return read(p);
        return loaded?std::optional<B>(B::Detector_Rail):std::nullopt;
    };
    Rail_Carts sensed;
    assert(sensed.spawn(sensor,0,true));
    unsigned visits=0;
    sensed.visit_detectors(read_sensor,[&](auto p,const auto& cart){
        assert(p==sensor&&cart.cargo&&cart.cargo->slots.size()==27);++visits;
    });
    assert(visits==1);
    loaded=false;
    sensed.visit_detectors(read_sensor,[&](auto,const auto&){++visits;});
    assert(visits==1);
    loaded=true;
    assert(Rail_Carts::next_track({0,40,-1},0,read_sensor)==sensor);

    bool bumper=true;
    auto read_power=[&](glm::ivec3 p)->std::optional<B>{
        if(p.x==0&&p.y==40&&p.z==1)return bumper?B::Stone:B::Air;
        if(p.x==0&&p.y==40&&p.z<=0&&p.z>=-4)return p.z>=-2?B::Powered_Rail_On:B::Powered_Rail;
        return read(p);
    };
    const auto rail_meta=[](glm::ivec3){return uint8_t{0};}; // N/S
    assert(!Rail_Carts::next_track({0,40,0},1,read_power,false,rail_meta));
    assert(Rail_Carts::next_track({0,40,0},0,read_power,false,rail_meta)==glm::ivec3(0,40,-1));
    Rail_Carts motor;
    assert(motor.spawn({0,40,0},0));
    for(int i=0;i<100;++i)motor.tick({0,40,0},{},read_power,rail_meta);
    assert(motor.carts()[0].position().z< -2.f);
    assert(motor.carts()[0].speed==0.f&&motor.carts()[0].position().z>-4.f);
    bumper=false;
    Rail_Carts idle_motor;
    assert(idle_motor.spawn({0,40,0},0));
    for(int i=0;i<20;++i)idle_motor.tick({0,40,0},{},read_power,rail_meta);
    assert(!idle_motor.carts()[0].moving()&&idle_motor.carts()[0].speed==0.f);

    Rail_Carts pair;
    assert(pair.spawn({0,40,0},0)&&pair.spawn({0,40,-3},0)&&pair.board(0,{0,0,-1}));
    for(int n=0;n<80;++n)pair.tick({0,40,0},{1,0},read);
    assert(glm::distance(pair.carts()[0].position(),pair.carts()[1].position())>=.85f);
    assert(pair.carts()[0].position().z<-1.f);
    Rail_Carts freight;
    assert(freight.spawn({0,40,0},0,true));
    assert(!freight.board(0,{0,0,-1}));
    auto cargo=freight.carts()[0].cargo;
    assert(cargo && cargo->slots.size()==27);
    cargo->slots[8]=Item_Stack{B::Gold_Ingot,13};
    cargo->slots[10]=Item_Stack{pickaxe,1,19,1,3,0,0,0,0,0,"Prospector"};
    assert(freight.spawn({5,40,-4},1)); // vector growth cannot invalidate an open cargo
    assert(freight.hauling(cargo)==&freight.carts()[0]);
    for(int n=0;n<24;++n)freight.tick({.5f,40.f,1.15f},{1,0,{0,0,-1}},read);
    assert(freight.carts()[0].position().z<-.5f);
    std::stringstream fdata;freight.write(fdata);
    Rail_Carts resumedFreight;
    assert(resumedFreight.read(fdata) && resumedFreight.carts().size()==2);
    const auto& s=resumedFreight.carts()[0].cargo->slots;
    assert(s[8].type==B::Gold_Ingot && s[8].count==13);
    assert(s[10].custom_name=="Prospector" && s[10].damage==19 && s[10].enchant_efficiency==3);
    assert(!resumedFreight.carts()[1].cargo);
    std::istringstream truncated(fdata.str().substr(0,50));
    assert(!resumedFreight.read(truncated)&&resumedFreight.carts().size()==2);
    std::istringstream legacy("OPTICRAFT_RAIL_CARTS 1\n1\n0 40 0 0 40 0 0 0\n");
    assert(resumedFreight.read(legacy)&&!resumedFreight.carts()[0].cargo);
    Rail_Carts engine;
    assert(engine.spawn({0,40,0},0,false,true));
    assert(!engine.board(0,{0,0,-1}));
    assert(engine.spawn({0,40,-2},0,true));
    assert(engine.fuel(0,{0,0,-1}));
    engine.tick({0,40,200},{},read);
    assert(engine.carts()[0].fuel_ticks==Rail_Carts::fuel_per_coal);
    for(int n=0;n<55;++n){
        engine.tick({0,40,0},{},read);
        assert(glm::distance(engine.carts()[0].position(),engine.carts()[1].position())>=.849f);
    }
    assert(engine.carts()[1].position().x>1.0f); // bumped cargo through the corner
    assert(engine.carts()[0].fuel_ticks==Rail_Carts::fuel_per_coal-55);
    std::stringstream powered;
    engine.write(powered);
    Rail_Carts restoredEngine;
    assert(restoredEngine.read(powered)&&restoredEngine.carts()[0].engine);
    assert(restoredEngine.carts()[0].fuel_ticks==engine.carts()[0].fuel_ticks);
    std::istringstream oldFreight("OPTICRAFT_RAIL_CARTS 2\n1\n0 40 0 0 40 0 0 0 0\n");
    assert(restoredEngine.read(oldFreight)&&!restoredEngine.carts()[0].engine);
    Rail_Carts collector;
    assert(!collector.spawn({0,40,0},0,true,false,true));
    assert(collector.spawn({0,40,0},0,false,false,true));
    assert(!collector.board(0,{0,0,-1}));
    const auto above=glm::ivec3(0,41,0);
    solid.insert(key(above));
    assert(!Rail_Carts::track({0,40,0},read)&&Rail_Carts::track({0,40,0},read,true));
    auto source=Block_Entity::make(Block_Entity_Type::Chest);
    source.slots[0]={B::Gold_Ingot,20};
    source.slots[1]=Item_Stack{pickaxe,1,19,1,3,0,0,0,0,0,"Prospector"};
    auto transfer=[&](glm::ivec3 cell,Block_Entity& dst){
        assert(cell==glm::ivec3(0,40,0));return Hopper::pull(source,dst);
    };
    assert(collector.carts()[0].cargo->slots.size()==5);
    // Java 26.4: after the first collection, each following tick takes one item.
    for(int tick=1;tick<=5;++tick){
        collector.collect(read,transfer);
        assert(source.slots[0].count==20-tick);
        assert(collector.carts()[0].cargo->slots[0].count==tick);
    }
    const auto missing_read=[&](glm::ivec3 p)->std::optional<B>{return p==above?std::nullopt:read(p);};
    for(int i=0;i<40;++i)collector.collect(missing_read,transfer);
    assert(source.slots[0].count==15&&collector.carts()[0].collect_cooldown==Rail_Carts::hopper_delay);
    auto& stored=*collector.carts()[0].cargo;
    for(auto& slot:stored.slots)slot={B::Gold_Ingot,max_stack_for(B::Gold_Ingot)};
    for(unsigned i=0;i<Rail_Carts::hopper_delay;++i)collector.collect(read,transfer);
    assert(source.slots[0].count==15&&collector.carts()[0].collect_cooldown==0);
    stored.slots[3]=source.slots[1];
    auto unloader=Block_Entity::make(Block_Entity_Type::Hopper);
    for(int i=0;i<3;++i)unloader.slots[i]={B::Gold_Ingot,max_stack_for(B::Gold_Ingot)};
    for(int i:{0,1,2,4})stored.slots[i]={};
    collector.visit_collectors(read,[&](glm::ivec3, Rail_Carts::Cart& c){assert(Hopper::pull(*c.cargo,unloader));});
    assert(stored.slots[3].is_empty()&&unloader.slots[3].custom_name=="Prospector"&&unloader.slots[3].damage==19);
    stored.slots[4]=unloader.slots[3];
    std::stringstream hdata;collector.write(hdata);Rail_Carts restoredCollector;
    assert(restoredCollector.read(hdata)&&restoredCollector.carts()[0].hopper);
    const auto& restored=restoredCollector.carts()[0].cargo->slots[4];
    assert(restored.custom_name=="Prospector"&&restored.damage==19&&restored.enchant_efficiency==3);
    {
        auto rail=B::Activator_Rail_On;
        const glm::ivec3 control{0,40,0};
        const auto activator_map=[&](glm::ivec3 p)->std::optional<B>{
            if(p==control)return rail;
            return read(p);
        };
        Rail_Carts cart;
        assert(cart.spawn(control,0,false,false,true));
        unsigned transfers=0;
        const auto collect=[&](glm::ivec3,Block_Entity&){++transfers;return true;};
        cart.collect(activator_map,collect);
        assert(transfers==0&&cart.carts()[0].collector_disabled);
        std::stringstream checkpoint;cart.write(checkpoint);Rail_Carts reopened;
        assert(reopened.read(checkpoint)&&reopened.carts()[0].collector_disabled);
        rail=B::Mine_Rail;reopened.collect(activator_map,collect);
        assert(transfers==0&&reopened.carts()[0].collector_disabled);
        rail=B::Activator_Rail;reopened.collect(activator_map,collect);
        assert(transfers==1&&!reopened.carts()[0].collector_disabled);
        solid.erase(key(above));
        Rail_Carts passenger;assert(passenger.spawn(control,0)&&passenger.board(0,{0,0,-1}));
        assert(!passenger.activator_eject(activator_map));
        rail=B::Activator_Rail_On;
        assert(passenger.activator_eject(activator_map));
    }
    {
        const glm::ivec3 cell{0,40,0};
        Rail_Carts freight;
        assert(freight.spawn(cell,0,true,false,false));
        auto dst=Block_Entity::make(Block_Entity_Type::Hopper);
        freight.carts()[0].cargo->slots[0]=Item_Stack{pickaxe,1,19,1,3,0,0,0,0,0,"Prospector"};
        unsigned visits=0;
        freight.visit_collectors(read,[&](auto,auto&){++visits;});
        assert(visits==0);
        const auto unloading=[&](glm::ivec3 p,Rail_Carts::Cart& cart){
            assert(p==cell);++visits;assert(Hopper::pull(*cart.cargo,dst));
        };
        freight.visit_cargo(missing_read,unloading);
        assert(visits==0);
        freight.visit_cargo(read,unloading);
        assert(visits==1&&freight.carts()[0].cargo->slots[0].is_empty());
        assert(dst.slots[0].custom_name=="Prospector"&&dst.slots[0].damage==19&&dst.slots[0].enchant_efficiency==3);
        Rail_Carts passenger;assert(passenger.spawn(cell,0));
        passenger.visit_cargo(read,[&](auto,auto&){++visits;});
        assert(visits==1);
    }
    {
        const glm::ivec3 cell{0,40,-1};
        const auto loading_gate=[&](glm::ivec3 p)->std::optional<B>{
            return p==cell+glm::ivec3(0,1,0)?std::optional(B::Hopper):read(p);
        };
        assert(!Rail_Carts::track(cell,loading_gate));
        assert(Rail_Carts::track(cell,loading_gate,false,true));
        assert(!Rail_Carts::next_track({0,40,0},0,loading_gate));
        assert(Rail_Carts::next_track({0,40,0},0,loading_gate,false,Powered_Rail::No_Metadata{},true)==cell);
        assert(Rail_Carts::dispenser_track(cell,loading_gate,false,true).cell==cell);
        Rail_Carts freight;
        assert(freight.spawn(cell,0,true,false,false));
        auto source=Block_Entity::make(Block_Entity_Type::Hopper);
        source.slots[0]=Item_Stack{pickaxe,1,19,1,3,0,0,0,0,0,"Prospector"};
        unsigned visited=0;
        freight.visit_cargo(loading_gate,[&](auto p,auto& cart){
            assert(p==cell);++visited;
            assert(Hopper::insert_one(source.slots[0],*cart.cargo,0,cart.cargo->slots.size()));
        });
        assert(visited==1&&source.slots[0].is_empty()&&freight.carts()[0].cargo->slots[0].custom_name=="Prospector");
        auto* cargo=freight.cargo_at(cell,loading_gate);
        assert(cargo&&cargo==freight.carts()[0].cargo.get()&&!freight.cargo_at(cell+glm::ivec3(0,0,1),loading_gate));
        for(auto& slot:cargo->slots)slot={B::Gold_Ingot,64};
        Item_Stack pending{pickaxe,1,17};
        assert(!Hopper::insert_one(pending,*cargo,0,cargo->slots.size())&&pending.count==1&&pending.damage==17);
        cargo->slots[3]={};
        assert(Hopper::insert_one(pending,*cargo,0,cargo->slots.size())&&pending.is_empty()&&cargo->slots[3].damage==17);
    }
    {
        const glm::ivec3 start{0,40,0},step{0,0,-1},end=start+step;
        const std::array<glm::ivec3,1> sources{start};
        Rail_Carts moving;
        assert(moving.spawn(start,0,true));
        moving.carts()[0].cargo->slots[0]={B::Gold_Ingot,2};
        std::vector<Rail_Carts::Rail_Move> plan;
        const auto final_track=[&](glm::ivec3 p)->std::optional<B>{
            return p==start?std::optional(B::Piston_Head):read(p);
        };
        assert(moving.prepare_rail_move(sources,step,final_track,plan)&&plan.size()==1);
        assert(moving.carts()[0].a==start&&moving.carts()[0].cargo->slots[0].count==2);
        moving.commit_rail_move(plan);
        assert(moving.carts()[0].a==end&&moving.carts()[0].cargo->slots[0].count==2);
        Rail_Carts blocked;
        assert(blocked.spawn(start,0,true)&&blocked.spawn(end,0,true));
        plan.clear();
        assert(!blocked.prepare_rail_move(sources,step,final_track,plan)&&plan.empty());
        assert(blocked.carts()[0].a==start&&blocked.carts()[1].a==end);
        Rail_Carts passenger;assert(passenger.spawn(start,0)&&passenger.board(0,{0,0,-1}));
        assert(!passenger.prepare_rail_move(sources,step,final_track,plan));
        glm::vec3 seat{};
        const auto observe_seat=[&](glm::vec3 p){seat=p;return false;};
        assert(!passenger.prepare_rail_move(sources,step,final_track,plan,observe_seat)&&plan.empty());
        assert(glm::length(seat-(passenger.ridden()->position()+glm::vec3(step)+glm::vec3(0,Rail_Carts::seat_height,0)))<.001f);
        assert(passenger.prepare_rail_move(sources,step,final_track,plan,[&](auto p){return p==seat;}));
        assert(plan.size()==1&&plan[0].ridden&&passenger.ridden()->a==start);
        passenger.commit_rail_move(plan);
        assert(passenger.ridden()&&passenger.ridden()->a==end);
    }
    std::istringstream badHopper("OPTICRAFT_RAIL_CARTS 4\n1\n0 40 0 0 40 0 0 0 0 0 0 1 9\n");
    assert(!restoredCollector.read(badHopper)&&restoredCollector.carts()[0].hopper);
    std::istringstream oldHopper("OPTICRAFT_RAIL_CARTS 4\n1\n0 40 0 0 40 0 0 0 5 0 0 1 8\n"
                                +std::string(5,'\0')+"\n");
    assert(restoredCollector.read(oldHopper)&&restoredCollector.carts()[0].hopper);
    assert(restoredCollector.carts()[0].collect_cooldown==1);
    restoredCollector.collect(read,transfer);
    assert(restoredCollector.carts()[0].cargo->slots[0].count==1);
    std::istringstream oldEngine("OPTICRAFT_RAIL_CARTS 3\n1\n0 40 0 0 40 0 0 0 0 1 2400\n");
    assert(restoredCollector.read(oldEngine)&&restoredCollector.carts()[0].engine&&restoredCollector.carts()[0].fuel_ticks==2400);
    rails.erase(key({0,40,-3}));
    assert(!Rail_Carts::track({0,40,-3},read));
}
