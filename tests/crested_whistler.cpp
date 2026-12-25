#include "Pet_Save_Test_Registry.h"
#include "mobs/Bird_Perch.h"
#include "mobs/Fauna_Spawn_Rules.h"
#include "mobs/Pet_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include <cassert>
#include <sstream>

int main(){
    using K=Aquatic::Kind;
    const auto kind=K::CrestedWhistler;
    static_assert(unsigned(K::Wolf)==11&&unsigned(K::Ocelot)==12&&unsigned(K::CrestedWhistler)==13);
    assert(Fauna::fauna_biome(kind,Biome_Id::Forest));
    assert(!Fauna::fauna_biome(kind,Biome_Id::Ocean));
    Pets::State pet;
    const auto feed=[&](Block_Types b){
        return Pets::action(Aquatic::tamable(kind),Aquatic::tame_food(kind,b),Aquatic::breed_food(kind,b),pet,false);
    };
    for(auto seed:{Block_Types::Wheat_Seeds,Block_Types::Melon_Seeds,Block_Types::Pumpkin_Seeds,Block_Types::Beetroot_Seeds})
        assert(feed(seed)==Pets::Feed::Tame);
    assert(Aquatic::toxic_food(kind,Block_Types::Cookie));
    for(unsigned k=0;k<unsigned(K::Count);++k)
        assert(Aquatic::toxic_food(K(k),Block_Types::Cookie)==(K(k)==kind));
    assert(!Aquatic::toxic_food(kind,Block_Types::Cocoa_Beans));
    assert(feed(Block_Types::Cookie)==Pets::Feed::None);
    assert(feed(Block_Types::Raw_Fish)==Pets::Feed::None);
    pet.tamed=pet.sitting=true;
    assert(feed(Block_Types::Wheat_Seeds)==Pets::Feed::None);
    std::stringstream io;
    Pet_Save::write(io,{kind,{3.5f,64.f,-4.5f},4.f,pet,""});
    Pet_Save::Record record;
    assert(Pet_Save::read(io,record));
    assert(record.kind==kind&&record.state.tamed&&record.state.sitting&&record.health==4.f);
    assert(record.position==glm::vec3(3.5f,64.f,-4.5f));
    std::stringstream unknown("14 0 64 0 3 0 0 0 0");
    assert(!Pet_Save::read(unknown,record));
    Wild_Mob_Save::Record wild;
    wild.group=Wild_Mob_Save::Group::Fauna;wild.kind=unsigned(kind);
    wild.position=record.position;wild.hp=6;
    std::stringstream wild_io;
    Wild_Mob_Save::write(wild_io,wild);
    Wild_Mob_Save::Record restored;
    assert(Wild_Mob_Save::read(wild_io,restored)&&restored.kind==wild.kind&&restored.position==wild.position);
    assert(!Pets::can_add(false,Pets::wild_budget)&&Pets::can_add(true,Pets::wild_budget));
    glm::vec3 p(1.5f,64.75f,2.5f);
    const auto solid_floor=[](glm::ivec3 b){return b.y<64?Bird_Perch::Cell::Solid:Bird_Perch::Cell::Open;};
    const auto fits=[](glm::vec3 q){return q.y>=64;};
    bool landed=false;
    for(int i=0;i<40&&!landed;++i)landed=Bird_Perch::descend(p,.05f,solid_floor,fits);
    assert(landed&&p==glm::vec3(1.5f,64.f,2.5f));
    auto before=p=glm::vec3(1.5f,65.f,2.5f);
    assert(!Bird_Perch::descend(p,.05f,[](auto){return Bird_Perch::Cell::Unknown;},fits)&&p==before);
    assert(!Bird_Perch::descend(p,.05f,solid_floor,[](auto){return false;})&&p==before);
}
