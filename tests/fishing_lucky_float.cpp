#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/fishing/Fishing_Line.h"
#include <array>
#include <cassert>
#include <iostream>
#include <limits>

using B=Block_Types;
using Fishing_Loot::Habitat;

// Independent frozen stage-113 outcomes.
static constexpr B previous(unsigned roll,unsigned variant,bool open,Habitat habitat){
    if(roll<85||(!open&&roll>=95)){
        if(habitat==Habitat::Ocean&&variant%10<5)return Fish_Food::copperfin;
        if(habitat==Habitat::Inland&&variant%10<4)return Fish_Food::silverfin;
        if(habitat==Habitat::Marsh&&variant%10<2)return Fish_Food::silverfin;
        return B::Raw_Fish;
    }
    if(roll<95)return std::array{B::Leather,B::Bone,B::Stick}[variant%3];
    if(habitat==Habitat::Ocean)return std::array{B::Coral_Tube,B::Gold_Ingot,B::Enchanted_Book}[variant%3];
    if(habitat==Habitat::Marsh)return std::array{B::Slimeball,B::Woven_Cord,B::Enchanted_Book}[variant%3];
    return std::array{B::Lapis_Lazuli,B::Gold_Ingot,B::Enchanted_Book}[variant%3];
}
static bool junk(B type){return type==B::Leather||type==B::Bone||type==B::Stick;}
int main(){
    unsigned cases=0;
    for(const auto habitat:{Habitat::Inland,Habitat::Ocean,Habitat::Marsh})
    for(bool open:{false,true})
    for(unsigned variant=0;variant<30;++variant)
    for(int rank=0;rank<=3;++rank){
        std::array<unsigned,3> counts{};
        for(unsigned raw=0;raw<100;++raw){
            const unsigned mapped=Lucky_Float::loot_roll(raw,rank,open);
            const auto type=Fishing_Loot::select(mapped,variant,open,habitat);
            const auto original=previous(raw,variant,open,habitat);
            const bool change=open&&raw>=95u-2u*unsigned(rank)&&raw<95;
            if(change){
                assert(type==previous(95,variant,true,habitat)&&junk(original));
                assert(!Fish_Food::raw(type)&&!junk(type));
            }else assert(type==original);
            ++counts[Fish_Food::raw(type)?0:junk(type)?1:2];
            ++cases;
        }
        if(open){assert(counts[0]==85&&counts[1]==10-2*unsigned(rank)&&counts[2]==5+2*unsigned(rank));}
        else {assert(counts[0]==90&&counts[1]==10&&counts[2]==0);}
    }
    assert(cases==72000);
    for(int invalid:{-1,4,std::numeric_limits<int>::max(),std::numeric_limits<int>::min()})
        for(unsigned i=0;i<100;++i)assert(Lucky_Float::loot_roll(i,invalid,true)==i);
    assert(Lucky_Float::loot_roll(90,2,true)==90&&Lucky_Float::loot_roll(90,3,true)==95);
    assert(Lucky_Float::loot_roll(90,3,false)==90);

    for(bool off:{false,true})for(int grade=0;grade<=3;++grade){
        const int slot=off?Fishing_Line::offhand_slot:0;
        const auto initial=Fishing_Line::cast({0,4,0},{0,0,-1},slot,2,grade);
        auto cast=initial,same_wait=initial;
        same_wait.lucky_float_level=0;
        auto still=[](glm::ivec3 p)->std::optional<Fishing_Line::Cell>{
            return p.y<=0?Fishing_Line::Cell{true,false,.95f,true}:Fishing_Line::Cell{};
        };
        int waits=0;
        for(int i=0;i<100;++i) {
            const auto a=cast.tick(glm::vec3(0,4,0),still,[&]{++waits;return 120u;},false);
            const auto b=same_wait.tick(glm::vec3(0,4,0),still,[]{return 120u;},false);
            assert(a==b&&cast.timer==same_wait.timer);
            if(a==Fishing_Line::Event::Landed)break;
        }
        assert(waits==1&&cast.timer==78);
        assert(cast.still_held(0,off?B::Air:B::Fishing_Rod,off?B::Fishing_Rod:B::Air,2,grade));
        assert(!cast.still_held(0,off?B::Air:B::Fishing_Rod,off?B::Fishing_Rod:B::Air,2,(grade+1)%4));
        assert(!cast.still_held(0,off?B::Air:B::Fishing_Rod,off?B::Fishing_Rod:B::Air,1,grade));
    }
    std::cout<<"PASS 72000 paired loot cases; rank/water gates and exact unchanged bite clock\n";
}
