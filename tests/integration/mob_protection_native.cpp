#include "entities/hostile/Hostile_Mob.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*msg){if(!b)throw std::runtime_error(msg);}
static void near(float a,float b){if(std::abs(a-b)>.0002f)throw std::runtime_error("HP "+std::to_string(a)+" expected "+std::to_string(b));}
static Mob_Equipment gear(int rank,bool full=false){
    Mob_Equipment e;
    Item_Stack helmet{B::Diamond_Helmet,1};helmet.enchant_protection=rank;
    ck(e.equip_armor_from(helmet),"equip");
    if(full)for(auto b:{B::Diamond_Chestplate,B::Diamond_Leggings,B::Diamond_Boots}){Item_Stack a{b,1};a.enchant_protection=rank;ck(e.equip_armor_from(a),"equip full");}
    return e;
}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    unsigned n=0;
    for(auto kind:{Hostile_Kind::Zombie,Hostile_Kind::Skeleton})for(int full:{0,1})for(int rank:{0,1,2,3,4}){
        Hostile_Mob m(kind,"protection",{0,7,0},2,false);m.restore_equipment(gear(rank,full));
        const float hp=m.get_health();int admission_count=0;auto deny=[&](){++admission_count;return false;};
        const float armor=std::max(.20f,1.f-.04f*m.armor_points());
        const float extra=1.f-.04f*rank*(full?4:1);
        ck(!m.take_damage(5.f,{1,7,0},Death_Admission::from(deny)),"nonlethal");
        near(m.get_health(),hp-5.f*armor*extra);ck(admission_count==0,"no false lethal request");++n;
    }
    // A potentially lethal hit becomes nonlethal thanks to protection;
    // a real lethal hit still has to reserve the reward before mutating HP.
    {Hostile_Mob m(Hostile_Kind::Zombie,"admission",{0,7,0},2,false);m.restore_equipment(gear(4,true));m.restore_wild(2.f,0.f);
     unsigned calls=0;auto deny=[&](){++calls;return false;};
     ck(!m.take_damage(12.f,{1,7,0},Death_Admission::from(deny)),"protected hit survives");ck(calls==0,"reward not reserved on survived hit");near(m.get_health(),2.f-12.f*.20f*.36f);}
    {Hostile_Mob m(Hostile_Kind::Skeleton,"admission",{0,7,0},2,false);m.restore_equipment(gear(4));m.restore_wild(1.f,0.f);
     unsigned calls=0;auto deny=[&](){++calls;return false;};
     ck(!m.take_damage(50.f,{1,7,0},Death_Admission::from(deny)),"rejected lethal");near(m.get_health(),1.f);ck(calls==1&&m.has_recoverable_armor(),"preserved ownership");
     auto accept=[&](){++calls;return true;};ck(m.take_damage(50.f,{1,7,0},Death_Admission::from(accept))&&calls==2,"admitted lethal");}
    {Hostile_Mob m(Hostile_Kind::Zombie,"saved",{0,7,0},2,false);m.restore_equipment(gear(3));
     W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(m.kind());r.hp=m.get_health();r.position=m.get_position();W::capture_equipment(r,*m.equipment());
     std::stringstream ss;ss<<W::magic<<'\n';W::write(ss,r);W::Store store;store.load(ss);
     unsigned count=0;store.each([&](auto& rr){Mob_Equipment e;ck(W::restore_equipment(rr,e),"restore");Hostile_Mob re(m.kind(),"reloaded",rr.position,2,false);re.restore_equipment(std::move(e));
       const float hp=re.get_health();float armor=std::max(.20f,1.f-.04f*re.armor_points());re.take_damage(5.f,{1,7,0});near(re.get_health(),hp-5.f*armor*.88f);++count;});ck(count==1,"persisted protection");}
    std::cout<<"PASS "<<n<<" species/rank/armor combinations, lethal admission and exact persistence.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
