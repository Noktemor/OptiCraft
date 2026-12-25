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
    for(unsigned grade=1;grade<=5;++grade){
        Record horse;horse.position={1,64,2};horse.hp=20;horse.jump_grade=uint8_t(grade);
        std::ostringstream encoded;write(encoded,horse);Record result;
        assert(encoded&&read_row(encoded.str(),result)&&result.jump_grade==grade);
        auto duplicate=encoded.str();duplicate.pop_back();duplicate+=" jump 1";assert(!read_row(duplicate,result));
        horse.jump_grade=6;std::ostringstream bad;write(bad,horse);assert(!bad);
    }
    assert(Equine_Jump_Profile::maximum_speed(12.5f,0)==12.5f&&Equine_Jump_Profile::maximum_speed(12.5f,1)==10.5f&&Equine_Jump_Profile::maximum_speed(12.5f,5)==14.5f);
    std::mt19937 profile_rng(31337);unsigned lo=0,hi=0;
    for(int n=0;n<10000;++n){const auto a=Equine_Jump_Profile::inherit(1,1,profile_rng),b=Equine_Jump_Profile::inherit(5,5,profile_rng);assert(a<=2&&b>=4);lo+=a;hi+=b;}
    assert(hi>lo*2);
    for(unsigned speed=1;speed<=5;++speed)for(unsigned health=1;health<=5;++health){
        const auto profile=Equine_Attribute_Profile::pack(speed,health);
        assert(Equine_Attribute_Profile::speed_grade(profile)==speed&&Equine_Attribute_Profile::health_grade(profile)==health);
        Record horse;horse.position={1,64,2};horse.attributes=profile;horse.jump_grade=4;
        horse.hp=Equine_Attribute_Profile::maximum_health(Config::horse_max_health,profile);
        std::ostringstream encoded;write(encoded,horse);Record result;
        assert(encoded&&read_row(encoded.str(),result)&&result.attributes==profile&&result.hp==horse.hp);
        auto duplicate=encoded.str();duplicate.pop_back();duplicate+=" traits 1";assert(!read_row(duplicate,result));
        horse.hp+=1.f;std::ostringstream invalid;write(invalid,horse);assert(!invalid);
    }
    assert(Equine_Attribute_Profile::speed_scale(0)==1.f&&Equine_Attribute_Profile::maximum_health(20.f,0)==20.f);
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
