#include "entities/hostile/Zombie_Fire_Contact.h"
#include "entities/hostile/Hostile_Mob.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
namespace Z=Zombie_Fire_Contact;
static void ck(bool x,const char*m){if(!x)throw std::runtime_error(m);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    Hostile_Mob z(Hostile_Kind::Zombie,"fire",{0,0,0},2,false);
    Hostile_Mob s(Hostile_Kind::Skeleton,"fire",{0,0,0},2,false);
    ck(!z.roll_burning_contact(2),"unlit zombie");ck(z.effects().ignite_ember()&&s.effects().ignite_ember(),"embers");
    unsigned rolls=0;for(int d=-1;d<=2;++d){unsigned n=0;for(unsigned j=0;j<10000;++j){n+=z.roll_burning_contact(d);++rolls;ck(!s.roll_burning_contact(d),"other species");}
      const int expected=(d+1)*1000;ck(d<0?n==0:std::abs(int(n)-expected)<250,"actual randomized chance");std::cout<<"difficulty "<<d<<" rolls "<<n<<"/10000\n";}
    Mob_Equipment gear;gear.set(Mob_Equipment_Slot::MainHand,{Block_Types(95),1});z.restore_equipment(std::move(gear));
    for(int j=0;j<1000;++j)ck(!z.roll_burning_contact(2),"armed zombie");
    std::cout<<"PASS "<<rolls<<" actual zombie rolls, unlit, armed, other species controls.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
