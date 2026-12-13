#include "world/transport/Row_Boats.h"
#include <cassert>
#include <sstream>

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
    assert(lower.boats()[0].position.y<80.f&&lower.boats()[0].position.y>79.9f);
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
}
