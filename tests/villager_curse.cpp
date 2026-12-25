#include "mobs/village/Villager_Curse.h"
#include <cassert>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>

using namespace Villager_Curse;

int main(){
    static_assert(!lethal_turn(0,false)&&!lethal_turn(0,true));
    static_assert(!lethal_turn(1,false)&&lethal_turn(1,true));
    static_assert(lethal_turn(2,false)&&lethal_turn(2,true));
    State s;
    assert(!active(s)&&valid(s)&&!start(s,true)&&!step(s,20.f));
    assert(turn(s)&&active(s)&&!turn(s)&&!start(s,false)&&!step(s,20.f));
    assert(start(s,true)&&s.phase==Phase::Curing&&s.seconds==cure_seconds);
    assert(!start(s,true)&&!turn(s));
    for(float dt:{-1.f,0.f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()})
        assert(!step(s,dt)&&s.seconds==cure_seconds);
    for(int i=0;i<399;++i)assert(!step(s,.05f));
    assert(active(s)&&s.seconds>0.f&&s.seconds<.051f);
    assert(step(s,.05f)&&s.phase==Phase::Well&&s.seconds==0.f&&!active(s)&&!step(s,20.f));

    const std::string old_row=R"(v 0 3 5 7 8 "effects with spaces")";
    auto round_trip=[&](State phase) {
        std::ostringstream encoded;
        encoded<<old_row;
        write_suffix(encoded,phase);
        assert(encoded.good());
        std::istringstream tail(encoded.str().substr(old_row.size()));
        State decoded{Phase::Cursed,0.f};
        assert(read_suffix(tail,decoded));
        assert(decoded.phase==phase.phase&&decoded.seconds==phase.seconds&&decoded.paid==phase.paid);
        return encoded.str();
    };
    assert(round_trip({})==old_row);
    assert(round_trip({Phase::Cursed,0.f})==old_row+" curse 1 0");
    assert(round_trip({Phase::Curing,20.f})==old_row+" curse 2 20");
    State paid;
    assert(turn(paid)&&start(paid,true,true)&&paid.paid);
    assert(round_trip(paid)==old_row+" curse 2 20 paid");
    assert(step(paid,20.f)&&!paid.paid);
    const auto pos=std::nextafter(6.113f,10.f);
    round_trip({Phase::Curing,pos});
    State read_from_row{Phase::Cursed,0.f};
    std::istringstream old_effects("\"effects without suffix\"");
    std::string effects;
    assert(old_effects>>std::quoted(effects));
    assert(read_suffix(old_effects,read_from_row)&&!active(read_from_row));

    for(const char* input:{" curse"," curse 1"," curse 0 0"," curse 3 5"," curse 1 2",
                          " curse 2 -1"," curse 2 0"," curse 2 21"," curse 2 2x"," curse 2 nan",
                          " curse 2 inf"," curse 2 20 trailing"," curse 2 20 curse 2 20",
                          " curse 22 20"," curse 220"," curse 10"," curse 2 20.00001"," other 2 5",
                          " curse 2 1e100"," curse 2 1e-100"," curse 1 0 paid"," curse 2 10 paid paid"," curse 2 10paid"," curse 2 10 paidx"}){
        std::istringstream tail(input);
        State before{Phase::Curing,9.5f};
        assert(!read_suffix(tail,before));
        assert(before.phase==Phase::Curing&&before.seconds==9.5f);
    }
    std::istringstream resume(" curse 2 6.125 ");
    State cure;
    assert(read_suffix(resume,cure)&&active(cure));
    assert(!step(cure,6.f)&&cure.seconds==.125f);
    assert(step(cure,.125f)&&!active(cure)&&!step(cure,.125f));

    std::ostringstream invalid;
    write_suffix(invalid,{Phase::Curing,21.f});
    assert(invalid.fail()&&invalid.str().empty());
    std::cout<<"PASS: weak-only cure, 20 s completion once, healthy row compatibility, partial cure roundtrip and strict invalid-tail rejection\n";
}
