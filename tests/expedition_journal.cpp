#include "core/game/Expedition_Journal.h"
#include <cassert>
#include <iostream>
#include <sstream>

int main() {
    Expedition_Journal j;
    assert(!j.available());
    assert(j.observe("overworld","Birch Forest",{1,2,3},0)==nullptr);
    std::istringstream empty("OPTICRAFT_EXPEDITION 1\n");
    assert(j.read(empty) && !j.dirty());
    const std::array<int,3> first{-12,93,411};
    assert(!j.observe("overworld","Birch Forest",first,2));
    auto* one=j.observe("overworld","Birch Forest",{-8,92,410},3);
    assert(one && one->block==first && one->day==2 && j.dirty());
    j.snapshot_written();assert(!j.dirty());
    assert(!j.observe("overworld","Birch Forest",{7,4,2},4));
    assert(!j.observe("overworld","Desert",{1,2,3},4));
    j.break_continuity();
    assert(!j.observe("overworld","Desert",{2,2,3},4));
    assert(j.observe("overworld","Desert",{3,2,3},4));
    assert(!j.observe("overworld","Birch Forest",{8,1,2},7));
    assert(!j.observe("overworld","Birch Forest",{9,1,2},7));
    j.change_dimension();
    assert(!j.observe("nether","Birch Forest",{1,2,3},-10));
    auto* other=j.observe("nether","Birch Forest",{8,2,3},2);
    assert(other && other->dimension=="nether" && other->day==-10);
    assert(!j.find(0) && j.find(1) && !j.find(4));
    assert(!j.observe("invalid/path","Bad",{0,0,0},7));
    assert(!j.observe("end","Bad",{100000001,0,0},7));
    const std::array<int,3> nowhere{0,0,0};
    assert(!j.observe("end","A \"quoted\" place",nowhere,3));
    assert(j.observe("end","A \"quoted\" place",nowhere,3));
    std::stringstream persisted;
    j.write(persisted);
    Expedition_Journal recovered;
    assert(recovered.read(persisted));
    assert(recovered.entries()==j.entries() && !recovered.dirty());
    for(const char* malformed:{
        "OPTICRAFT_EXPEDITION 2\n",
        "OPTICRAFT_EXPEDITION 1\n\"nether\" \"Bad\" 2\n",
        "OPTICRAFT_EXPEDITION 1\n\"../dim\" \"Bad\" 1 2 3 4\n",
        "OPTICRAFT_EXPEDITION 1\n\"end\" \"Rift\" 1 2 3 4\n\"end\" \"Rift\" 5 6 7 8\n",
        "OPTICRAFT_EXPEDITION 1\n\"end\" \"Rift\" 100000001 2 3 4\n"
    }) {
        std::istringstream invalid(malformed);
        assert(!recovered.read(invalid));
        assert(!recovered.available() && !recovered.dirty() && recovered.entries().empty());
    }
    std::stringstream full;
    full<<"OPTICRAFT_EXPEDITION 1\n";
    for(std::size_t i=0;i<Expedition_Journal::capacity;++i)
        full<<"\"end\" "<<std::quoted("Place "+std::to_string(i))<<" 0 0 0 0\n";
    assert(recovered.read(full));
    assert(!recovered.observe("end","Overflow",nowhere,0));
    assert(!recovered.observe("end","Overflow",nowhere,0));
    assert(recovered.entries().size()==Expedition_Journal::capacity && !recovered.dirty());
    std::istringstream too_many(full.str()+"\"end\" \"Overflow\" 0 0 0 0\n");
    assert(!recovered.read(too_many) && recovered.entries().empty());
    std::cout<<"PASS expedition: stable sampling, per-dimension IDs, first position, round-trip, corruption and cap\n";
}
