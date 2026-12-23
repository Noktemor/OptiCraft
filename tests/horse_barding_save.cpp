#include "mobs/Horse_Save.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <sstream>

using namespace Horse_Save;
static bool read_row(std::string s,Record& r){
    std::istringstream in(std::move(s));return read(in,r);
}
int main(){
    using B=Block_Types;
    using namespace Horse_Barding;
    const std::string body="H -1 64 2 ";
    const std::string rest=" 90 0 0 0 0 0 0";
    auto base=[&](auto hp){return body+std::to_string(hp)+rest;};
    Record r;
    assert(read_row(base(12),r)&&r.armor==B::Air&&r.effects.empty()&&!r.pending_death);
    assert(read_row(base(25)+" \"1 0 0 0 0\" \"Железная Лошадь\"\n",r)&&r.hp==20&&r.effects=="1 0 0 0 0"&&r.custom_name=="Железная Лошадь");
    std::ostringstream legacy;write(legacy,r);
    assert(legacy.str()==base(20)+" \"1 0 0 0 0\" \"Железная Лошадь\"\n");
    assert(!read_row(base(0)+" \"\"",r));
    for(auto b:{iron,gilded,diamond}){
        r.armor=b;r.hp=4;r.pending_death=false;
        std::ostringstream live;write(live,r);
        assert(read_row(live.str(),r)&&r.armor==b&&r.hp==4&&r.custom_name=="Железная Лошадь"&&!r.pending_death);
        r.custom_name.clear();r.hp=0;r.pending_death=true;
        std::ostringstream pending;write(pending,r);
        assert(read_row(pending.str(),r)&&r.armor==b&&r.hp==0&&r.custom_name.empty()&&r.pending_death);
        r.custom_name="Железная Лошадь";
    }
    for(auto suffix:{" barding 0 1"," barding 1237 1"," barding 1234 2"," barding 1234 01",
                    " barding 12341"," barding 1234 1 tail"," barding 1234"," barding 1234 0"}){
        assert(!read_row(base(0)+" \"\""+suffix,r));
    }
    assert(!read_row(base(-1)+" \"\" barding 1234 1",r));
    assert(!read_row(base(1)+" \"\" barding 1234 1",r));
    assert(!read_row(base(21)+" \"\" barding 1234 0",r));
    Record bad;bad.pending_death=true;
    std::ostringstream rejected;write(rejected,bad);assert(rejected.fail()&&rejected.str().empty());
    std::istringstream two(base(0)+" \"unfinished\n"+base(4)+" \"\n");
    assert(!read(two,r));
    assert(!read(two,r)); // each independent broken line
    assert(!read_row(base(4)+" \"\"" + std::string(1,'\0') + "bad",r));
    for(auto [b,scale]:{std::pair{iron,.8f},std::pair{gilded,.72f},std::pair{diamond,.56f},std::pair{B::Air,1.f}})
        assert(std::abs(damage_after(10.f,b)-10.f*scale)<.00001f);
    std::cout<<"PASS: barding damage ratios, legacy effects/names, pending escrow, invalid rows\n";
}
