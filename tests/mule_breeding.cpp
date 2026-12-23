#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/animals/Equine_Kind.h"
#include "mobs/Horse_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include <cassert>
#include <iostream>
#include <sstream>
#include <string_view>

using namespace Equine;
using B=Block_Types;
int main(){
    unsigned examined=0,hybrids=0;
    for(auto a:{Kind::Horse,Kind::Donkey,Kind::Mule})for(auto b:{Kind::Horse,Kind::Donkey,Kind::Mule})
        for(auto fa:{B::Air,B::Golden_Carrot,B::Wheat})for(auto fb:{B::Air,B::Golden_Carrot,B::Wheat})
            for(unsigned f=0;f<64;++f){
                Parent p{a,fa,bool(f&1),bool(f&2),bool(f&4)},q{b,fb,bool(f&8),bool(f&16),bool(f&32)};
                const auto k=offspring(p,q);
                assert(k==offspring(q,p));
                const bool eligible=p.ready&&q.ready&&a!=Kind::Mule&&b!=Kind::Mule;
                const bool mixed=eligible&&a!=b&&p.tamed&&q.tamed&&!p.ridden&&!q.ridden&&
                    fa==B::Golden_Carrot&&fb==B::Golden_Carrot;
                assert(k.has_value()==(mixed||(eligible&&a==b)));
                if(k){assert(*k==(mixed?Kind::Mule:a));hybrids+=(*k==Kind::Mule);}
                ++examined;
            }
    assert(examined==5184&&hybrids==2);
    assert(pace(Kind::Donkey)<pace(Kind::Mule)&&pace(Kind::Mule)<pace(Kind::Horse));
    assert(!carries_pack(Kind::Horse)&&carries_pack(Kind::Mule)&&carries_pack(Kind::Donkey));
    assert(std::string_view(model(Kind::Mule))=="assets/mobs/pack_mule.glb");
    using Record=Horse_Save::Record;
    auto encode=[](const Record& row){
        std::ostringstream out;Horse_Save::write(out,row);assert(out.good());return out.str();
    };
    auto decode=[](const std::string& row,Record& out){std::istringstream in(row);return Horse_Save::read(in,out);};
    constexpr const char* plain="H 2 64 5 15 0 0 0 0 0 0 0 \"\"\n";
    constexpr const char* donkey="H 2 64 5 15 0 0 0 0 0 0 0 \"\" donkey 0 0\n";
    Record r;
    assert(decode(plain,r)&&r.kind()==Kind::Horse&&encode(r)==plain);
    assert(decode(donkey,r)&&r.kind()==Kind::Donkey&&encode(r)==donkey);
    r.donkey=false;r.mule=true;r.custom_name="Зольник";
    r.a=r.b=B::Golden_Carrot;
    r.breeding.make_baby();
    assert(Horse_Save::armor_state(r));
    const auto foal=encode(r);assert(foal.find(" mule 0 0\n")!=std::string::npos);
    Record got;
    assert(decode(foal,got)&&got.kind()==Kind::Mule&&got.breeding.is_baby()&&
           got.custom_name==r.custom_name&&got.a==B::Golden_Carrot&&got.b==B::Golden_Carrot&&encode(got)==foal);
    r.cargo.resize(15);
    assert(!Horse_Save::armor_state(r)); // never load panniers on a foal
    r.breeding.grow_left=0.f;r.cargo[6]={B::Stone,17};
    auto adult=encode(r);assert(adult.find(" mule 0 15 ")!=std::string::npos);
    assert(decode(adult,got)&&got.cargo.size()==15&&got.cargo[6].type==B::Stone&&got.cargo[6].count==17&&encode(got)==adult);
    r.pending_death=true;r.hp=0;
    const auto dying=encode(r);assert(dying.find(" mule 1 15 ")!=std::string::npos);
    assert(decode(dying,got)&&got.pending_death&&got.hp==0.f&&got.cargo[6].count==17);
    r.armor=Horse_Barding::iron;assert(!Horse_Save::armor_state(r));
    r.armor=B::Air;r.donkey=true;assert(!Horse_Save::armor_state(r));r.donkey=false;
    r.breeding.love_left=1;assert(!Horse_Save::armor_state(r));r.breeding.love_left=0;
    for(const auto suffix:{"mule 1 0","mule 0 15 00","mule 0 0 mule 0 0","mule 0 16 aa","mule 0 15 0","mule 2 0"}){
        std::string bad(plain);bad.back()=' ';bad+=suffix;bad+='\n';
        assert(!decode(bad,got)&&got.pending_death);
    }
    using WR=Wild_Mob_Save::Record;
    WR wild;wild.group=Wild_Mob_Save::Group::Horse;wild.kind=2;wild.hp=15;wild.position={2,64,5};
    wild.breeding.make_baby();wild.parent_a=wild.parent_b=unsigned(B::Golden_Carrot);
    assert(Wild_Mob_Save::valid(wild));
    std::ostringstream w;Wild_Mob_Save::write(w,wild);
    WR restored;std::istringstream in(w.str());
    assert(Wild_Mob_Save::read(in,restored,10)&&restored.kind==2&&restored.breeding.is_baby()&&restored.parent_b==unsigned(B::Golden_Carrot));
    restored.breeding.love_left=1.f;assert(!Wild_Mob_Save::valid(restored));
    restored.breeding.love_left=0;restored.kind=3;assert(!Wild_Mob_Save::valid(restored));
    std::cout<<"PASS "<<examined<<" pair/food/readiness cases; 2 mixed orderings; byte-exact older pets, wild foal, named mule, cargo and pending drop codec\n";
}
