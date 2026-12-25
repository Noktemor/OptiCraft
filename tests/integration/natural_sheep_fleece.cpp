#include "entities/animals/Passive_Animal.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include <array>
#include <iostream>
#include <sstream>
#include <stdexcept>
static void ck(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main()try{
    using namespace Sheep_Fleece;
    std::array<unsigned,count> counts{};
    for(unsigned n=0;n<natural_roll_count;++n)++counts[natural(n)];
    ck(counts[0]==40918&&counts[15]==2500&&counts[7]==2500&&counts[8]==2500&&counts[12]==1500&&counts[6]==82,"exact 50000 roll distribution");
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    for(unsigned i=0;i<count;++i)if(counts[i]){
        Passive_Animal animal(Passive_Kind::Sheep,"natural",{0,0,0});
        ck(animal.set_initial_fleece(uint8_t(i))&&animal.load_model()&&animal.fleece_color()==i&&animal.fleece_item()==wool(uint8_t(i)),"initial selected existing coat asset");
        ck(!animal.set_initial_fleece(uint8_t((i+1)%count))&&animal.fleece_color()==i,"no reroll after model admission");
    }
    Mobs_Update mobs;Chunk_Manager chunks(1,false);
    for(int i=0;i<256;++i)ck(mobs.spawn_from_egg(Block_Types::Sheep_Spawn_Egg,{float(i%16)*2,705,float(i/16)*2},chunks),"actual egg spawn");
    std::ostringstream out;mobs.save_wild(out);std::istringstream in(out.str());Wild_Mob_Save::Store store;store.load(in);
    std::array<unsigned,count> actual{};store.each([&](const auto& r){if(r.group==Wild_Mob_Save::Group::Passive&&r.kind==unsigned(Passive_Kind::Sheep))++actual.at(r.fleece_color);});
    unsigned total=0;for(unsigned i=0;i<count;++i){total+=actual[i];if(!counts[i])ck(actual[i]==0,"only natural colors from eggs");}
    ck(total==256&&actual[0]<total&&actual[0]>128,"actual egg colors persist");
    std::cout<<"PASS exact 50000 natural rolls, six shared assets, no reroll, 256 actual colored eggs; white "<<actual[0]<<"\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
