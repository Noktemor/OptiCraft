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
    auto covered=line,covered_rain=line;
    unsigned shade_ticks=0,shade_rain_ticks=0;
    while(covered.phase!=Phase::Bite){assert(covered.tick(eye,lake,wait,false,Fishing_Line::No_Item_Trace{},true));++shade_ticks;}
    while(covered_rain.phase!=Phase::Bite){assert(covered_rain.tick(eye,lake,wait,true,Fishing_Line::No_Item_Trace{},true));++shade_rain_ticks;}
    assert(shade_ticks>=199&&shade_ticks<=201&&shade_ticks==shade_rain_ticks);
    for(int i=0;i<23;++i)assert(covered.tick(eye,lake,wait,false,Fishing_Line::No_Item_Trace{},true)==Event::None);
    assert(covered.tick(eye,lake,wait,false,Fishing_Line::No_Item_Trace{},true)==Event::Missed);
    auto rainy=line;
    unsigned a=0,b=0;
    while(line.phase!=Phase::Bite){assert(line.tick(eye,lake,wait,false));++a;}
    while(rainy.phase!=Phase::Bite){assert(rainy.tick(eye,lake,wait,true));++b;}
    assert(a==100&&b<a);
    assert(!line.tick(glm::vec3(100,5,0),lake,wait,false));
    assert(!rainy.tick(eye,[](glm::ivec3)->std::optional<Cell>{return {};},wait,true));
    auto dry=line;assert(!dry.tick(eye,[](glm::ivec3)->std::optional<Cell>{return Cell{};},wait,false));
    auto blocked=Fishing_Line::cast(eye,{1,0,0},0);
    assert(blocked.tick(eye,[](glm::ivec3)->std::optional<Cell>{return Cell{false,true,0};},wait,false)==Event::Grounded);
    {
        Fishing_Line wall;wall.position={.8f,2.5f,.5f};wall.velocity={10.f,0,0};
        auto stone=[](glm::ivec3 p)->std::optional<Cell>{return p.x>=1?Cell{false,true,0.f,false,true,B::Stone}:Cell{};};
        assert(wall.tick(eye,stone,wait,false)==Event::Grounded);
        assert(wall.ground_cell==glm::ivec3(1,2,0)&&wall.position.x<1.f&&wall.position.x>.999f);
        const auto held=wall.position;
        for(int i=0;i<120;++i)assert(wall.tick(eye,stone,wait,false)==Event::None&&wall.position==held);
        assert(wall.grounded_at(eye,stone)&&!wall.grounded_at({100,0,0},stone));
        auto missing=[](glm::ivec3)->std::optional<Cell>{return {};};
        auto removed=[](glm::ivec3)->std::optional<Cell>{return Cell{};};
        auto unknown=wall;assert(!unknown.tick(eye,missing,wait,false)&&!wall.grounded_at(eye,missing));
        assert(!wall.grounded_at(eye,removed));assert(wall.tick(eye,removed,wait,false)==Event::None);
        assert(wall.phase==Phase::Flying&&wall.position.y<held.y&&wall.flight_age==1);
        auto lava=Fishing_Line::cast(eye,{1,0,0},0);
        assert(!lava.tick(eye,[](glm::ivec3)->std::optional<Cell>{return Cell{false,true,0.f,false,false,B::Lava};},wait,false));
    }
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
    auto living=Fishing_Line::cast(eye,{1,0,0},0);
    auto living_trace=[](glm::vec3,glm::vec3,float cap)->std::optional<Fishing_Item_Hook::Contact>{
        if(cap<=0.f)return {};
        return Fishing_Item_Hook::Contact{88,{2,3,0},.25f,true};
    };
    assert(living.tick(eye,lake,wait,false,living_trace)==Event::Living_Hooked);
    assert(living.phase==Phase::Living&&living.hooked_living==88&&living.hooked_item==0);
    assert(living.follow(eye,glm::vec3(3,3,0))&&!living.follow(eye,{}));
    // An arriving surface swimmer can meet a line at the first water
    // sample; a similar contact behind a hard cube remains impossible.
    Fishing_Line surface_line;surface_line.position={.5f,.94f,.5f};surface_line.velocity={0,-2.f,0};
    const auto surface_hook=[](glm::vec3 p,glm::vec3 d,float cap)->std::optional<Fishing_Item_Hook::Contact>{
        if(cap<.5f)return {};
        return Fishing_Item_Hook::Contact{99,p+d*.5f,.5f,true};
    };
    assert(surface_line.tick(eye,lake,wait,false,surface_hook)==Event::Living_Hooked);
    assert(surface_line.hooked_living==99);
    auto before_wall=Fishing_Line::cast(eye,{1,0,0},0);
    int probes=0;
    assert(before_wall.tick(eye,[](glm::ivec3)->std::optional<Cell>{return Cell{false,true,0};},
        wait,false,[&](glm::vec3 p,glm::vec3 d,float cap){++probes;return item_trace(p,d,cap);})==Event::Grounded);
    assert(probes==0);
    {
        auto deep=[](glm::ivec3 p)->std::optional<Cell>{
            if(p.y==0||p.y==-1)return Cell{true,false,.952f,true};
            return Cell{};
        };
        const glm::ivec3 center{-31,0,10};
        assert(Fishing_Line::open_water(center,deep));
        assert(!Fishing_Line::open_water(center,lake));
        assert(!Fishing_Line::open_water(center,[&](glm::ivec3 p)->std::optional<Cell>{
            if(p==center+glm::ivec3{1,0,0})return Cell{true,false,.71f,false};
            return deep(p);
        }));
        assert(!Fishing_Line::open_water(center,[&](glm::ivec3 p)->std::optional<Cell>{
            if(p==center+glm::ivec3{1,1,0})return {};
            return deep(p);
        }));
        assert(!Fishing_Line::open_water(center,[&](glm::ivec3 p)->std::optional<Cell>{
            if(p==center+glm::ivec3{0,1,1})return Cell{false,true,0.f};
            return deep(p);
        }));
        Fishing_Line float_line;float_line.phase=Phase::Floating;float_line.position=glm::vec3(center)+glm::vec3(.5f,1.f,.5f);
        float_line.water_cell=center;float_line.timer=1;
        assert(float_line.tick(float_line.position,deep,wait,false)==Event::Nibble&&float_line.open_at_bite);
        float_line.timer=1;assert(float_line.tick(float_line.position,deep,wait,false)==Event::Missed);
        float_line.timer=1;
        assert(float_line.tick(float_line.position,[&](glm::ivec3 p)->std::optional<Cell>{
            if(p.y<0)return Cell{false,true,0.f};
            return deep(p);
        },wait,false)==Event::Nibble&&!float_line.open_at_bite);
        using Fishing_Loot::Habitat;
        assert(Fishing_Loot::select(95,0,true,Habitat::Ocean)==B::Coral_Tube);
        assert(Fishing_Loot::select(95,0,true,Habitat::Marsh)==B::Slimeball);
        assert(Fishing_Loot::select(95,1,true,Habitat::Marsh)==B::Woven_Cord);
        assert(Fishing_Loot::select(95,0,true,Habitat::Inland)==B::Lapis_Lazuli);
        for(auto habitat:{Habitat::Inland,Habitat::Ocean,Habitat::Marsh})
            for(unsigned i=0;i<100;++i){
                const auto item=Fishing_Loot::select(i,i,false,habitat);
                assert(Fish_Food::raw(item)||(i>=85&&i<95&&Fishing_Loot::group(i,false)==Fishing_Loot::Group::Junk));
            }
    }
    std::array<int,3> group{};
    for(unsigned i=0;i<100;++i) {
        const auto item=Fishing_Loot::select(i,i);
        assert(Fish_Food::raw(item)==(i<85));
        group[static_cast<unsigned>(Fishing_Loot::group(i,true))]++;
    }
    assert(group[0]==85&&group[1]==10&&group[2]==5);
    using Fishing_Loot::Habitat;
    for(auto habitat:{Habitat::Inland,Habitat::Ocean,Habitat::Marsh})for(bool open:{false,true}){
        unsigned ordinary=0,silver=0,copper=0,puffer=0,junk=0,treasure=0;
        for(unsigned probability=0;probability<100;++probability)for(unsigned variant=0;variant<30;++variant){
            const auto t=Fishing_Loot::select(probability,variant,open,habitat);
            if(Fish_Food::raw(t)){
                ++ordinary;
                silver+=t==Fish_Food::silverfin;copper+=t==Fish_Food::copperfin;puffer+=t==Puffer_Fish::item;
            }else if(probability<95)++junk;
            else ++treasure;
        }
        const unsigned rolls=open?85u:90u;
        assert(ordinary==30*rolls && junk==300 && treasure==(open?150u:0u));
        assert(silver==rolls*(habitat==Habitat::Inland?12u:habitat==Habitat::Marsh?6u:0u));
        assert(copper==rolls*(habitat==Habitat::Ocean?15u:0u));
        assert(puffer==rolls*(habitat==Habitat::Ocean?5u:0u));
    }

}
