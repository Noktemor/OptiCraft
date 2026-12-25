#include "mobs/Wild_Mob_Save.h"
#include <bit>
#include <chrono>
#include <iostream>
#include <random>
#include <sstream>
#include <locale>
using namespace Wild_Mob_Save;
static float randomFloat(std::mt19937& rng){
    for(;;){float x=std::bit_cast<float>(uint32_t(rng()));if(std::isfinite(x))return x;}
}
static Record make(std::mt19937& rng,int i){
    Record r;r.group=Group(i%6);r.kind=unsigned(i%23);r.tier=unsigned(i%3);
    r.position={randomFloat(rng),randomFloat(rng),randomFloat(rng)};
    r.hp=randomFloat(rng);r.yaw=randomFloat(rng);r.breeding.grow_left=randomFloat(rng);
    r.breeding.love_left=randomFloat(rng);r.breeding.cooldown_left=randomFloat(rng);
    r.pet.love=rng()%1000;r.pet.cooldown=rng()%1000;r.pet.baby=rng()%1000;
    r.wool=bool(i&1);r.wool_timer=randomFloat(rng);r.egg_timer=randomFloat(rng);
    r.last_food=rng()%500;r.parent_a=rng()%500;r.parent_b=rng()%500;r.trusted=bool(i&2);
    for(auto& id:r.equip)id=rng()%1024;
    r.leash.mode=Animal_Lead::Mode(i%3);r.leash.paid=bool(i&4);r.leash.anchor={i,-i,i*3};
    r.recoverable_armor=uint8_t(i&15);r.skeleton_rest=uint8_t(i%3);
    r.fleece_color=uint8_t(i%16);r.pig_saddle=Pig_Saddle(i%3);
    r.compound_id=(uint64_t(rng())<<32)|rng();
    if(i%4==0)r.effects=std::string("a\\\"\0b",5);
    if(i%7==0)r.custom_name="Имя \\\"";
    if(i%3==0)for(int j=0;j<24;++j)r.equipment_extra+=char(rng()%256);
    return r;
}
struct Comma:std::numpunct<char>{char do_decimal_point()const override{return ',';}};
struct CountBuf:std::streambuf{
    size_t bytes=0;
    std::streamsize xsputn(const char*,std::streamsize n)override{bytes+=n;return n;}
    int_type overflow(int_type c)override{if(!traits_type::eq_int_type(c,traits_type::eof()))++bytes;return traits_type::not_eof(c);}
};
int main(){
    std::mt19937 rng(1234);std::vector<Record> records;
    for(int k=0;k<30000;++k){
        auto r=make(rng,k);
        auto v=9+k%6;
        if(v==14)r.reinforcement_chance=uint8_t(k%13==12?255:k%11);
        std::ostringstream a,b;
        write_legacy_row(a,r,v);
        if(!write_fast_row(b,r,v)||a.str()!=b.str()){std::cerr<<"row mismatch "<<k<<"\n"<<a.str()<<"\n"<<b.str()<<"\n";return 1;}
        if(k<1500)records.push_back(std::move(r));
    }
    Record fallback;
    fallback.effects=std::string(2000,'a');
    std::ostringstream a,b;
    if(write_fast_row(a,fallback,10)||!a.str().empty())return 2;
    write_legacy_row(a,fallback,10);write(b,fallback,10);
    if(a.str()!=b.str())return 3;
    auto verifyFlags=[&](auto configure){
        std::ostringstream old,newer;configure(old);configure(newer);
        Record small;small.position={-1.25f,3.5f,4.f};
        if(write_fast_row(newer,small,10)||!newer.str().empty())return false;
        write_legacy_row(old,small,10);write(newer,small,10);return old.str()==newer.str();
    };
    if(!verifyFlags([](auto& o){o<<std::hex<<std::showbase;})||
       !verifyFlags([](auto& o){o<<std::fixed<<std::setw(8);})||
       !verifyFlags([](auto& o){o.imbue(std::locale(std::locale::classic(),new Comma));}))return 4;
    for(int mode=0;mode<2;++mode){
        std::vector<double> times;
        size_t bytes=0;
        for(int n=0;n<30;++n){CountBuf target;std::ostream out(&target);
            auto start=std::chrono::steady_clock::now();
            for(const auto& r:records)if(mode){if(!write_fast_row(out,r,13))return 5;}else write_legacy_row(out,r,13);
            times.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count());
            bytes=target.bytes;
        }
        std::sort(times.begin(),times.end());std::cout<<"BENCH "<<mode<<" rows "<<records.size()<<" median_us "<<times[15]<<" bytes "<<bytes<<"\n";
    }
    std::cout<<"30000 byte-exact rows; oversized and locale/flags fallback PASS\n";
}
