#include "world/crafting/Furnace.h"
#include "world/logic/Hopper.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <stdexcept>
#include <array>
using B=Block_Types;using E=Block_Entity_Type;
struct Pair{B in,out;unsigned xp;};
constexpr std::array<Pair,4> list={{{B::Red_Sand,static_cast<B>(260),10},{B::Coal_Ore,B::Coal,10},{B::Diamond_Ore,B::Diamond,100},{B::Lapis_Ore,B::Lapis_Lazuli,20}}};
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    auto& r=Smelting_Registry::get_instance();
    for(const auto& p:list){
        const auto* recipe=r.find(p.in);ck(recipe&&recipe->output==p.out&&recipe->output_count==1&&recipe->time_seconds==10.f&&recipe->xp_hundredths==p.xp,"data");
        auto f=Block_Entity::make(E::Furnace);
        f.slots[0]={p.in,8};f.slots[1]={B::Coal,1};f.slots[2]={B::Stone,64};
        ck(!Furnace::tick(f,10.f,r).completed&&f.slots[0].count==8&&f.slots[1].count==1&&f.furnace_xp_hundredths==0,"blocked output untouched");
        f.slots[2]={};auto h=Block_Entity::make(E::Hopper);
        for(unsigned i=0;i<8;++i){
            ck(!Furnace::tick(f,5.f,r).completed&&f.furnace_xp_hundredths==p.xp*i,"not premature");
            ck(Furnace::tick(f,5.f,r).completed&&f.slots[2].type==p.out&&f.slots[2].count==1,"exact output");
            ck(Hopper::pull(f,h)&&h.slots[0].type==p.out&&h.slots[0].count==int(i+1)&&f.furnace_xp_hundredths==p.xp*(i+1),"real transfer and credit");
        }
        ck(f.slots[0].is_empty()&&f.slots[1].is_empty()&&f.slots[2].is_empty()&&!f.is_burning(),"one coal, eight inputs");
    }
    std::cout<<"PASS four real recipes, 32 completed smelts/32 hopper pulls, 32 exact XP credits, blocked cases.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
