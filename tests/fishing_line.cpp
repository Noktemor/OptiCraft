#include "world/fishing/Fishing_Line.h"
#include <cassert>
#include <array>

using Cell=Fishing_Line::Cell;
using Event=Fishing_Line::Event;
using Phase=Fishing_Line::Phase;

int main(){
    const glm::vec3 eye{0,3,0};
    auto lake=[](glm::ivec3 p)->std::optional<Cell>{
        if(p.x<-32||p.x>32)return {};
        if(p.y==0)return Cell{true,false,.88f};
        if(p.y<0)return Cell{false,true,0};
        return Cell{};
    };
    auto line=Fishing_Line::cast(eye,glm::normalize(glm::vec3(1,-.5f,0)),3);
    assert(line.slot==3&&line.phase==Phase::Flying);
    using B=Block_Types;
    assert(!line.offhand()&&line.still_held(3,B::Fishing_Rod,B::Air));
    assert(!line.still_held(2,B::Fishing_Rod,B::Air));
    assert(!line.still_held(3,B::Air,B::Fishing_Rod));
    const auto off=Fishing_Line::cast(eye,{1,0,0},Fishing_Line::offhand_slot);
    assert(off.offhand()&&off.still_held(1,B::Air,B::Fishing_Rod));
    assert(off.still_held(5,B::Stone,B::Fishing_Rod));
    assert(!off.still_held(5,B::Fishing_Rod,B::Air));
    assert(Fishing_Line::can_use_offhand(B::Air,Tool_Type::None,B::Fishing_Rod));
    assert(Fishing_Line::can_use_offhand(static_cast<B>(92),Tool_Type::Pickaxe,B::Fishing_Rod));
    assert(!Fishing_Line::can_use_offhand(B::Stone,Tool_Type::None,B::Fishing_Rod));
    assert(!Fishing_Line::can_use_offhand(B::Air,Tool_Type::None,B::Air));
    auto wait=[] {return 100u;};
    for(int i=0;i<96&&line.phase==Phase::Flying;++i)
        assert(line.tick(eye,lake,wait,false).has_value());
    assert(line.phase==Phase::Floating&&line.water_cell.y==0&&line.timer==100);
    for(int i=0;i<99;++i)assert(line.tick(eye,lake,wait,false)==Event::None);
    assert(line.tick(eye,lake,wait,false)==Event::Nibble&&line.timer==24);
    for(int i=0;i<23;++i)assert(line.tick(eye,lake,wait,false)==Event::None);
    assert(line.tick(eye,lake,wait,false)==Event::Missed&&line.phase==Phase::Floating);
    auto rainy=line;
    unsigned a=0,b=0;
    while(line.phase!=Phase::Bite){assert(line.tick(eye,lake,wait,false));++a;}
    while(rainy.phase!=Phase::Bite){assert(rainy.tick(eye,lake,wait,true));++b;}
    assert(a==100&&b<a);
    assert(!line.tick(glm::vec3(100,5,0),lake,wait,false));
    assert(!rainy.tick(eye,[](glm::ivec3)->std::optional<Cell>{return {};},wait,true));
    auto dry=line;assert(!dry.tick(eye,[](glm::ivec3)->std::optional<Cell>{return Cell{};},wait,false));
    auto blocked=Fishing_Line::cast(eye,{1,0,0},0);
    assert(!blocked.tick(eye,[](glm::ivec3)->std::optional<Cell>{return Cell{false,true,0};},wait,false));
    using Fishing_Item_Hook::entry;
    const glm::vec3 start{0,.5f,0},segment{2,0,0},lo{.9f,.4f,-.1f},hi{1.1f,.6f,.1f};
    assert(entry(start,segment,lo,hi)==.45f);
    assert(!entry(start,segment,lo,hi,.4f));
    assert(!entry(start,segment,lo,hi,0.f));
    assert(!entry({0,0,0},segment,lo,hi));
    assert(entry({1,.5f,0},{},lo,hi)==0.f);
    const auto v=Fishing_Item_Hook::reel_velocity({7,0,0},{0,1,0});
    assert(v.x==-10.f&&v.y>2.f&&v.z==0.f);
    auto hooked=Fishing_Line::cast(eye,{1,0,0},0);
    const auto item_trace=[](glm::vec3 p,glm::vec3 d,float limit)->std::optional<Fishing_Item_Hook::Contact>{
        assert(limit>0.f);
        return Fishing_Item_Hook::Contact{19,p+d*.5f,.5f};
    };
    assert(hooked.tick(eye,lake,wait,false,item_trace)==Event::Item_Hooked);
    assert(hooked.phase==Phase::Item&&hooked.hooked_item==19);
    assert(hooked.follow(eye,glm::vec3(4,3,0))&&hooked.position.x==4.f);
    assert(!hooked.follow(eye,glm::vec3(40,3,0))&&!hooked.follow(eye,{}));
    auto before_wall=Fishing_Line::cast(eye,{1,0,0},0);
    int probes=0;
    assert(!before_wall.tick(eye,[](glm::ivec3)->std::optional<Cell>{return Cell{false,true,0};},
        wait,false,[&](glm::vec3 p,glm::vec3 d,float cap){++probes;return item_trace(p,d,cap);}));
    assert(probes==0);
    std::array<int,3> group{};
    for(unsigned i=0;i<100;++i) {
        auto item=Fishing_Loot::select(i,i);
        group[item==Block_Types::Raw_Fish?0:item==Block_Types::Leather||item==Block_Types::Stick||
            item==Block_Types::Bone?1:2]++;
    }
    assert(group[0]==85&&group[1]==10&&group[2]==5);
}
