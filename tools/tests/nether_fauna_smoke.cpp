#include "mobs/Nether_Fauna_Rules.h"
#include "mobs/Wild_Mob_Save.h"
#include <cassert>
#include <sstream>
#include <iostream>
#include <set>

int main(){
    static_assert(static_cast<unsigned>(Hostile_Kind::Emberback)==8);
    static_assert(static_cast<unsigned>(Hostile_Kind::BasaltHopper)==12);
    static_assert(static_cast<unsigned>(Hostile_Kind::Count)==Wild_Mob_Save::hostile_kind_count);
    std::set<int> habitats;
    for(auto kind:Nether_Fauna::kinds){
        const int biome=Nether_Fauna::habitat(kind);
        assert(biome>=0&&biome<5);
        assert(habitats.insert(biome).second);
        for(int other=0;other<5;++other)
            assert(Nether_Fauna::habitat_allows(kind,other)==(other==biome));
        Wild_Mob_Save::Record r;
        r.group=Wild_Mob_Save::Group::Hostile;
        r.position={100.f,64.f,-90.f};r.hp=18.f;
        r.kind=static_cast<unsigned>(kind);
        r.tier=2;
        assert(Wild_Mob_Save::valid(r));
        std::ostringstream out;Wild_Mob_Save::write(out,r);
        std::istringstream in(out.str());
        Wild_Mob_Save::Record next;
        assert(Wild_Mob_Save::read(in,next));
        assert(next.kind==r.kind && next.group==r.group && next.hp==r.hp);
    }
    assert(habitats.size()==5);
    for(unsigned old=0;old<8;++old){
        const auto kind=Hostile_Kind(old);
        assert(!Nether_Fauna::is_native(kind));
        assert(Nether_Fauna::habitat(kind)<0);
        Wild_Mob_Save::Record r;
        r.group=Wild_Mob_Save::Group::Hostile;r.kind=old;
        r.position={0,64,0};r.hp=20;
        assert(Wild_Mob_Save::valid(r));
    }
    Wild_Mob_Save::Record bad;
    bad.group=Wild_Mob_Save::Group::Hostile;
    bad.kind=static_cast<unsigned>(Hostile_Kind::Count);
    bad.position={0,64,0};bad.hp=20;
    assert(!Wild_Mob_Save::valid(bad));
    assert(Nether_Fauna::territorial(Hostile_Kind::BloodrootFang));
    assert(Nether_Fauna::ranged(Hostile_Kind::EchoWailer));
    assert(Nether_Fauna::evasive(Hostile_Kind::AzurePhantom));
    assert(Nether_Fauna::leaper(Hostile_Kind::BasaltHopper));
    std::cout<<"Nether fauna: 5 unique habitats, combat profiles and OC_WILD_3 compatibility PASS\n";
}
