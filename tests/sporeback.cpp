#include "Pet_Save_Test_Registry.h"
#include "mobs/Fauna_Spawn_Rules.h"
#include "mobs/Pet_Save.h"
#include "mobs/Sporeback_Forage.h"
#include "mobs/Wild_Mob_Save.h"
#include <cassert>
#include <sstream>
#include <iostream>
int main(){
    using K=Aquatic::Kind;
    static_assert(unsigned(K::CrestedWhistler)==13&&unsigned(K::Sporeback)==14&&unsigned(K::Bat)==15&&unsigned(K::Llama)==16&&unsigned(K::Count)==17);
    static_assert(Wild_Mob_Save::fauna_kind_count==17);
    constexpr auto kind=K::Sporeback;
    for(unsigned i=0;i<unsigned(Biome_Id::Count);++i){
        const auto b=static_cast<Biome_Id>(i);
        assert(Fauna::fauna_biome(kind,b)==(b==Biome_Id::Mushroom_Fields));
    }
    const auto st=Aquatic::get(kind);
    assert(st.habitat==Aquatic::Habitat::Land && st.cap==4 && st.school==2);
    assert(!Aquatic::tamable(kind) && !Aquatic::breed_food(kind,Block_Types::Mushroom));
    Wild_Mob_Save::Record spore;
    spore.group=Wild_Mob_Save::Group::Fauna;spore.kind=14;spore.position={-13.5f,65.f,5.5f};
    spore.hp=7;spore.yaw=72;spore.custom_name="Moss";
    assert(Wild_Mob_Save::valid(spore));
    std::stringstream io;Wild_Mob_Save::write(io,spore);
    Wild_Mob_Save::Record revived;
    assert(Wild_Mob_Save::read(io,revived));
    assert(revived.kind==14 && revived.hp==7 && revived.position==spore.position && revived.custom_name=="Moss");
    spore.kind=15;assert(Wild_Mob_Save::valid(spore));spore.kind=16;assert(Wild_Mob_Save::valid(spore));spore.kind=17;assert(!Wild_Mob_Save::valid(spore));
    std::stringstream pet("14 0 64 0 3 0 0 0 0");Pet_Save::Record p;
    assert(!Pet_Save::read(pet,p));
    const glm::vec3 grazer(-3.5f,64.f,2.5f);
    auto sample=[](glm::ivec3 cell)->std::optional<Block_Types>{
        if(cell==glm::ivec3(-5,64,2)||cell==glm::ivec3(-6,64,2))return Block_Types::Mushroom;
        return std::nullopt;
    };
    const auto forage=Sporeback_Forage::target(grazer,grazer,sample);
    assert(forage && *forage==glm::vec3(-4.5f,64.f,2.5f));
    assert(!Sporeback_Forage::target(grazer,glm::vec3(20.f,64.f,0.f),sample));
    unsigned reads=0;
    assert(!Sporeback_Forage::target(grazer,grazer,[&](glm::ivec3)->std::optional<Block_Types>{++reads;return {};}));
    assert(reads<=Sporeback_Forage::offsets.size()*3);
    std::cout<<"PASS biome restriction, bounded mushroom browsing, wild round-trip, unchanged pet boundary\n";
}
