#include <set>
#include <tuple>
#include "world/transport/Row_Boats.h"
#include <cassert>
#include <sstream>
#include <iostream>

int main(){
    using B=Block_Types;
    using Cell=Row_Boats::Cell;
    bool offshore_loaded=true;
    const auto read=[&](glm::ivec3 p)->std::optional<Cell>{
        if(!offshore_loaded&&p.z<-2)return {};
        if(p.y<=79||(p.z<=-7&&p.y<=81))return Cell{B::Stone,0,true};
        if(p.y==80&&p.x>=-5&&p.x<=5)return Cell{B::Water,0,false};
        return Cell{B::Air,0,false};
    };
    const auto room=[](glm::vec3){return true;};
    Row_Boats boats;
    assert(boats.spawn({0,80,0},{0,0,-1},read));
    assert(!boats.spawn({0,80,0},{0,0,-1},read));
    assert(!boats.spawn({0,79,0},{0,0,-1},read));
    assert(!boats.spawn({0,80,-7},{0,0,-1},read));
    auto hit=boats.aim({.5f,81.4f,2.6f},glm::normalize(glm::vec3(0,-.15f,-1)),5.f);
    assert(hit&&hit->index==0);
    assert(!boats.aim({3.f,81.4f,2.6f},glm::normalize(glm::vec3(0,-.15f,-1)),5.f));
    assert(boats.board(hit->index)&&!boats.erase(0));
    for(int i=0;i<110;++i)boats.tick({},1,0,read,room);
    const auto stop=boats.ridden()->position;
    assert(stop.z<-4.f&&stop.z>-6.23f);
    assert(boats.ridden()->velocity==glm::vec3(0));
    const auto before=boats.ridden()->heading;
    for(int i=0;i<10;++i)boats.tick({},0,1,read,room);
    assert(boats.ridden()->heading>before+.5f);
    std::stringstream snapshot;boats.write(snapshot);Row_Boats restored;
    assert(restored.read(snapshot)&&restored.boats().size()==1&&!restored.ridden());
    assert(glm::distance(restored.boats().front().position,stop)<.005f);
    std::stringstream bad("OPTICRAFT_ROW_BOATS 1\n1\n10 nan 0 0\n");
    assert(!restored.read(bad)&&restored.boats().size()==1);
    assert(restored.erase(0));
    assert(Row_Boats::water_height(0)>Row_Boats::water_height(5));
    assert(Row_Boats::water_height(Block_Meta::fluid_falling_bit)==1.f);
    Row_Boats cold;offshore_loaded=false;
    assert(cold.spawn({0,80,-1},{0,0,-1},read));assert(cold.board(0));
    for(int i=0;i<110;++i)cold.tick({},1,0,read,room);
    assert(cold.ridden()->position.z>-2.23f);

    using Launch=Row_Boats::Launch;
    const glm::ivec3 dispenser{0,80,0},east{1,0,0};
    int water_y=80;
    bool solid_front=false,water_loaded=true,wet=true,lava=false;
    const auto pool=[&](glm::ivec3 q)->std::optional<Cell>{
        if(q==dispenser)return Cell{B::Copper_Dispenser,0,true};
        if(solid_front&&q==dispenser+east)return Cell{B::Stone,0,true};
        if(q.y==water_y&&wet){
            if(!water_loaded)return {};
            return Cell{lava?B::Lava:B::Water};
        }
        if(q.y<water_y)return Cell{B::Stone,0,true};
        return Cell{B::Air};
    };
    Row_Boats front;
    assert(front.launch(dispenser,east,pool)==Launch::Spawned);
    assert(front.boats().size()==1&&front.boats()[0].position.x==1.875f&&
        front.boats()[0].forward().x>.99f&&Row_Boats::clear_hull(front.boats()[0].position,pool));
    assert(front.launch(dispenser,east,pool)==Launch::Blocked&&front.boats().size()==1);
    Row_Boats lower;
    water_y=79;
    assert(lower.launch(dispenser,east,pool)==Launch::Spawned);
    assert(std::abs(lower.boats()[0].position.y-79.875f)<.001f);
    Row_Boats down;
    assert(down.launch(dispenser,{0,-1,0},pool)==Launch::Spawned);
    const auto beneath=down.boats()[0].position;
    assert(beneath.y>79.5f&&beneath.y<79.6f&&Row_Boats::clear_hull(beneath,pool));
    for(int i=0;i<40;++i)down.tick({0,79,0},0,0,pool,room);
    assert(down.boats()[0].position==beneath);
    Row_Boats dry;
    wet=false;
    assert(dry.launch(dispenser,east,pool)==Launch::No_Water);
    wet=true;lava=true;
    assert(dry.launch(dispenser,east,pool)==Launch::No_Water);
    lava=false;solid_front=true;
    assert(dry.launch(dispenser,east,pool)==Launch::No_Water);
    solid_front=false;water_loaded=false;
    assert(dry.launch(dispenser,east,pool)==Launch::Waiting&&dry.boats().empty());

    // An actual ice road has fast coasting but cannot tunnel into a wall or
    // unloaded section. Existing dispenser/water behavior above stays intact.
    bool wall=false,unknown=false,dryEnd=false;
    auto road=[&](glm::ivec3 q)->std::optional<Cell>{
        if(unknown&&q.z < -180)return {};
        if(wall&&q.z<=-220&&q.y>=81&&q.y<=84)return Cell{B::Stone,0,true};
        if(q.y<80)return Cell{B::Stone,0,true};
        if(q.y==80)return Cell{dryEnd&&q.z<-80?B::Stone:Packed_Ice::block,0,true};
        return Cell{B::Air,0,false};
    };
    Row_Boats glide;
    assert(glide.spawn({0,80,0},{0,0,-1},road)&&glide.board(0));
    for(int i=0;i<200;++i)glide.tick({},1,0,road,room);
    const auto peak=glm::length(glide.ridden()->velocity);const auto start=glide.ridden()->position;
    assert(peak>35.f&&peak<=Row_Boats::ice_limit+.001f);
    assert(start.z < -180.f);
    for(int i=0;i<20;++i)glide.tick({},0,0,road,room);
    assert(glide.ridden()->position.z<start.z-25.f);
    // Water-only dispenser behavior, despite hand placement on ice.
    Row_Boats noIceDispense;assert(noIceDispense.launch({0,81,0},{1,0,0},road)==Launch::No_Water);
    wall=true;Row_Boats stopWall;assert(stopWall.spawn({0,80,0},{0,0,-1},road)&&stopWall.board(0));
    for(int i=0;i<400;++i)stopWall.tick({},1,0,road,room);
    assert(stopWall.ridden()->position.z>-219.f&&stopWall.ridden()->position.z<-215.f&&glm::length(stopWall.ridden()->velocity)<.01f);
    wall=false;unknown=true;Row_Boats stopUnknown;assert(stopUnknown.spawn({0,80,0},{0,0,-1},road)&&stopUnknown.board(0));
    for(int i=0;i<400;++i)stopUnknown.tick({},1,0,road,room);
    assert(stopUnknown.ridden()->position.z>-180.f&&stopUnknown.ridden()->position.z<-176.f);
    unknown=false;dryEnd=true;Row_Boats transition;assert(transition.spawn({0,80,0},{0,0,-1},road)&&transition.board(0));
    bool entered=false;
    for(int i=0;i<400&&!entered;++i){transition.tick({},1,0,road,room);if(transition.ridden()->position.z<=-80){entered=true;assert(glm::length(transition.ridden()->velocity)<=1.251f);}}
    assert(entered);
    std::cout<<"PASS ice boat peak "<<peak<<" blocks/s, coast "<<start.z-glide.ridden()->position.z
             <<" blocks in one second, wall stop "<<stopWall.ridden()->position.z
             <<", unknown stop "<<stopUnknown.ridden()->position.z<<"\n";

    // A boat may be placed by hand on a dry full block; the identical
    // fixture must reject the dispenser, partial tops, blocked hulls and unknowns.
    bool partial=false,ceiling=false,missing=false;
    auto land=[&](glm::ivec3 q)->std::optional<Cell>{
        if(missing&&q==glm::ivec3(0,81,0))return {};
        if(q.y<=80)return Cell{partial?B::Stone_Slab:B::Stone,0,true,!partial};
        if(ceiling&&q.y==81&&q.x==1&&q.z==0)return Cell{B::Stone,0,true};
        return Cell{B::Air,0,false};
    };
    Row_Boats dryHand;
    partial=true;assert(!dryHand.spawn({0,80,0},{0,0,-1},land));partial=false;
    ceiling=true;assert(!dryHand.spawn({0,80,0},{0,0,-1},land));ceiling=false;
    missing=true;assert(!dryHand.spawn({0,80,0},{0,0,-1},land));missing=false;
    assert(!dryHand.spawn({0,80,0},{0,0,-1},land,0.f,false,false));
    assert(dryHand.spawn({0,80,0},{0,0,-1},land)&&!dryHand.spawn({0,80,0},{0,0,-1},land));
    assert(dryHand.board(0));auto dryStart=dryHand.ridden()->position;
    for(int i=0;i<200;++i)dryHand.tick({},1,0,land,room);
    assert(dryHand.ridden()->position.z<dryStart.z-1.f&&dryHand.ridden()->position.y==dryStart.y);
    assert(glm::length(dryHand.ridden()->velocity)<=1.25f);
    assert(dryHand.launch({0,81,0},{1,0,0},land)==Launch::No_Water);
    std::cout<<"PASS dry hand placement, slow ground motion, partial/blocked/unknown and water-only launch gates\n";

    // Source heights match the rendered free waterline. Submerged flora is
    // navigable, while a solid leaf is removed only by a successful owner edit.
    assert(std::abs(Row_Boats::water_height(0)-.875f)<1e-6f);
    assert(std::abs(Row_Boats::water_height(5)-3.f/9.f)<1e-6f);
    std::set<std::tuple<int,int,int>> pads{{0,80,-3},{0,80,-5},{0,80,-7},{1,80,-12}};
    auto pond=[&](glm::ivec3 q)->std::optional<Cell>{
        if(q.y<80)return Cell{B::Stone,0,true};
        if(q.y==80){
            if(pads.contains({q.x,q.y,q.z}))return Cell{Lily_Pad::block,0,true};
            if(q.z==-2)return Cell{B::Sea_Grass,0,false};
            return Cell{B::Water,0,false};
        }
        if(q.z<=-12&&q.x==0&&q.y<=83)return Cell{B::Stone,0,true};
        return Cell{B::Air,0,false};
    };
    Row_Boats leafBoat;
    assert(leafBoat.spawn({0,80,0},{0,0,-1},pond)&&leafBoat.board(0));
    bool rejectLeaf=true;unsigned attempts=0,cleared=0;
    const auto breakLeaves=[&](std::span<const glm::ivec3> cells){
        ++attempts;if(rejectLeaf)return false;
        for(auto q:cells)assert(pads.erase({q.x,q.y,q.z})==1);
        cleared+=unsigned(cells.size());return true;
    };
    for(int i=0;i<90;++i)leafBoat.tick({},1,0,pond,room,breakLeaves);
    assert(attempts>0&&cleared==0&&pads.size()==4&&leafBoat.ridden()->position.z>-3.5f);
    rejectLeaf=false;
    for(int i=0;i<200;++i)leafBoat.tick({},1,0,pond,room,breakLeaves);
    assert(cleared==3&&pads.size()==1&&pads.contains({1,80,-12})&&leafBoat.ridden()->position.z>-12.f);
    std::cout<<"PASS exact leaf commits, failed edit preserves leaves, kelp waterline, wall retains blocked leaf\n";
    // Durable passenger identity is distinct from the transient player rider.
    Row_Boats two;
    assert(two.spawn({0,80,0},{0,0,-1},read));
    assert(two.spawn({3,80,0},{0,0,-1},read));
    assert(two.board_resident(0,42)&&!two.board_resident(1,42)&&!two.board_resident(0,43)&&!two.erase(0));
    assert(two.board(0)&&two.player_rides(0));
    assert(glm::distance(Row_Boats::player_seat(two.boats()[0]),Row_Boats::resident_seat(two.boats()[0]))>.83f);
    unsigned admission=0;bool free_seat=false;
    const auto passenger=[&](uint64_t id,glm::vec3 seat,float heading){
        assert(id==42&&std::isfinite(seat.y)&&std::isfinite(heading));++admission;return free_seat;
    };
    const auto stationary=two.ridden()->position;
    for(int i=0;i<15;++i)two.tick({},1,1,read,room,Row_Boats::NoLeafBreak{},passenger);
    assert(admission&&two.ridden()->position==stationary&&two.ridden()->heading==0.f);
    offshore_loaded=true;free_seat=true;
    for(int i=0;i<35;++i)two.tick({},1,0,read,room,Row_Boats::NoLeafBreak{},passenger);
    assert(glm::distance(two.ridden()->position,stationary)>2.f&&two.ridden()->resident==42);
    std::stringstream saved;two.write(saved);Row_Boats again;
    assert(again.read(saved)&&again.boats()[0].resident==42&&!again.ridden());
    const auto position=again.boats()[0].position;
    std::istringstream duplicate("OPTICRAFT_ROW_BOATS 2\n2\n0 81 0 0 42\n3 81 0 0 42\n");
    assert(!again.read(duplicate)&&again.boats()[0].position==position);
    std::istringstream old("OPTICRAFT_ROW_BOATS 1\n1\n0 81 0 0\n");
    Row_Boats legacy;assert(legacy.read(old)&&!legacy.boats()[0].resident);
    std::istringstream prior("OPTICRAFT_ROW_BOATS 2\n1\n0 81 0 0 42\n");
    Row_Boats earlier;assert(earlier.read(prior)&&earlier.boats()[0].resident==42&&!earlier.boats()[0].animal);
    assert(!again.release_resident(0,43)&&again.release_resident(0,42)&&again.erase(0));
    std::cout<<"PASS two seats, exact resident identity, blocked sweep/turn, V1/V2 and duplicate rejection\n";

    Row_Boats animals;assert(animals.spawn({0,80,0},{0,0,-1},read));
    assert(animals.spawn({3,80,0},{0,0,-1},read));
    const auto aid=animals.board_animal(0);
    assert(aid==1&&animals.has_animal(aid)&&!animals.board_resident(0,42)&&!animals.erase(0));
    assert(animals.board(0)&&glm::distance(Row_Boats::player_seat(animals.boats()[0]),Row_Boats::animal_seat(animals.boats()[0]))>.53f);
    unsigned probes=0;
    auto obstruction=[&](uint64_t id,glm::vec3,float){assert(id==aid);++probes;return false;};
    const auto initial=animals.ridden()->position;
    for(int i=0;i<20;++i)animals.tick({},1,1,read,room,Row_Boats::NoLeafBreak{},Row_Boats::NoPassengerFit{},obstruction);
    assert(probes&&animals.ridden()->position==initial);
    std::stringstream animals_saved;animals.write(animals_saved);Row_Boats again_animals;
    assert(again_animals.read(animals_saved)&&again_animals.boats()[0].animal==aid);
    assert(again_animals.release_animal(0,aid)&&again_animals.board_animal(1)==2);
    std::istringstream mixed("OPTICRAFT_ROW_BOATS 3\n1 3\n0 81 0 0 42 1\n");
    assert(!again_animals.read(mixed)&&again_animals.boats()[1].animal==2);
    std::cout<<"PASS V3 typed unique seat, monotonic token and animal sweep gate\n";

    // A supported nearby idle boat must start falling immediately when its
    // support is removed; multiple simultaneous hulls cannot share a budget.
    bool ledges=true,known=true;
    const auto cliff=[&](glm::ivec3 q)->std::optional<Cell>{
        if(!known&&q.x<=7&&q.y<=15)return {};
        if(q.y<=6)return Cell{B::Stone,0,true};
        if(q.y==7&&q.x>=10&&q.x<=14)return Cell{B::Water,0,false};
        if(ledges&&q.y==15&&q.z==5&&(q.x==5||q.x==11||q.x==17))return Cell{B::Stone,0,true};
        return Cell{B::Air,0,false};
    };
    std::istringstream old_falls("OPTICRAFT_ROW_BOATS 3\n3 2\n5.5 16.18 5.5 0 0 0\n11.5 16.18 5.5 0 0 0\n17.5 16.18 5.5 0 0 1\n");
    Row_Boats falling;assert(falling.read(old_falls));falling.clean();
    falling.tick({11,12,5},0,0,cliff,room);
    assert(!falling.dirty()&&falling.boats()[0].fall_speed==0);
    ledges=false;
    for(int n=0;n<5;++n)falling.tick({11,12,5},0,0,cliff,room);
    assert(falling.dirty());
    for(const auto& boat:falling.boats())assert(boat.fall_speed==-5.f&&std::abs(boat.position.y-15.43f)<.001f);
    std::stringstream midair;falling.write(midair);Row_Boats continue_fall;
    assert(continue_fall.read(midair)&&continue_fall.boats()[2].animal==1);
    assert(continue_fall.boats()[1].fall_speed==-5.f&&std::abs(continue_fall.boats()[1].fall_distance-.75f)<.001f);
    known=false;const float stopped=continue_fall.boats()[0].position.y;
    continue_fall.tick({11,12,5},0,0,cliff,room);
    assert(continue_fall.boats()[0].position.y==stopped);
    known=true;
    for(int n=0;n<50;++n)continue_fall.tick({11,12,5},0,0,cliff,room);
    auto& end=continue_fall.boats();
    assert(std::abs(end[0].position.y-7.18f)<.001f&&end[0].fall_speed==0&&end[0].pending_impact);
    assert(std::abs(end[1].position.y-7.875f)<.001f&&end[1].fall_speed==0&&!end[1].pending_impact);
    assert(std::abs(end[2].position.y-7.18f)<.001f&&end[2].fall_speed==0&&end[2].animal==1&&end[2].pending_impact);
    continue_fall.clean();for(int n=0;n<30;++n)continue_fall.tick({11,12,5},0,0,cliff,room);
    assert(!continue_fall.dirty());
    assert(!continue_fall.board(0)&&!continue_fall.board_resident(0,99)&&!continue_fall.board_animal(0));
    std::stringstream impact;continue_fall.write(impact);Row_Boats pending;
    assert(pending.read(impact)&&pending.boats()[2].pending_impact&&pending.boats()[2].animal==1);
    assert(!pending.erase(2)&&pending.release_animal(2,1)&&pending.erase(2));
    std::istringstream v4("OPTICRAFT_ROW_BOATS 4\n1 1\n5.5 10.18 5.5 0 0 0 -2\n");Row_Boats previous_fall;
    assert(previous_fall.read(v4)&&previous_fall.boats()[0].fall_speed==-2.f&&!previous_fall.boats()[0].pending_impact);
    std::istringstream bad_speed("OPTICRAFT_ROW_BOATS 4\n1 1\n0 8 0 0 0 0 -30\n");
    assert(!continue_fall.read(bad_speed)&&continue_fall.boats().size()==3);
    std::cout<<"PASS gravity, simultaneous hulls, V3/V4/V5 midair, unknown cell, dry crash vs wet landing, pending save, passenger ownership\n";


}
