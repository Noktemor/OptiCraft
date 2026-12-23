#ifdef NDEBUG
#undef NDEBUG
#endif

#include "world/progression/Advancement_Ledger.h"
#include "world/progression/Rift_Advancement.h"
#include <cassert>
#include <bit>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <iostream>
#include <limits>
#include <sstream>

namespace {
using namespace Advancements;
using Days=std::array<int,20>;
constexpr std::array<std::size_t,4> width={11,13,14,20};
std::string record(unsigned version,const Days& d) {
    std::ostringstream out;
    out<<"OPTICRAFT_ADVANCEMENTS "<<version<<'\n';
    for(std::size_t i=0;i<width[version-1];++i)out<<d[i]<<' ';
    out<<'\n';
    return out.str();
}
std::string snapshot(const Ledger& ledger) {
    std::ostringstream out;
    ledger.write(out);
    return out.str();
}
bool load(Ledger& ledger,const std::string& value) {
    std::istringstream in(value);
    return ledger.read(in);
}
bool authorized(const Days& d) {
    return (d[11]<0||d[10]>=0)&&(d[12]<0||d[11]>=0)&&(d[13]<0||d[10]>=0)&&
           (d[15]<0||d[14]>=0)&&(d[17]<0||d[16]>=0)&&(d[19]<0||d[18]>=0);
}
unsigned old_version(const Days& d) {
    return d[13]>=0?3u:d[11]>=0?2u:1u;
}
void same_state(const Ledger& ledger,const Days& d) {
    for(unsigned i=0;i<d.size();++i){
        auto v=ledger.day(static_cast<Id>(i));
        const bool active=visible(static_cast<Id>(i));
        assert(v.has_value()==(active&&d[i]>=0)&&(!v||*v==d[i]));
    }
    assert(ledger.count()==std::ranges::count_if(visible_ids,[&](Id id){return d[static_cast<unsigned>(id)]>=0;}));
    assert(!ledger.dirty()&&ledger.available());
}
void progression_versions(){
    static_assert(static_cast<unsigned>(Id::Alchemy_Brew)==14&&static_cast<unsigned>(Id::Alchemy_Cure)==15&&
                  static_cast<unsigned>(Id::Market_Sale)==16&&static_cast<unsigned>(Id::Market_Supply)==17&&
                  static_cast<unsigned>(Id::Knight_Seal)==18&&static_cast<unsigned>(Id::Knight_Crown)==19);
    constexpr std::array<std::string_view,6> names={"alchemy_brew","alchemy_cure",
        "market_sale","market_supply","knight_seal","knight_crown"};
    for(unsigned i=0;i<names.size();++i){
        assert(entries[14+i].key==names[i]);
        assert(entries[14+i].prerequisite==(i%2?static_cast<Id>(13+i):Id::Count));
    }

    // Enumerate every status mask representable in each old encoding using
    // the old prerequisite and serializer oracle. Values include day 0.
    for(unsigned version=1;version<=3;++version)
    for(unsigned mask=0;mask<(1u<<width[version-1]);++mask){
        Days d;d.fill(-1);
        for(unsigned i=0;i<width[version-1];++i)if(mask&(1u<<i))d[i]=int(i)*13;
        Ledger read;
        const bool legal=authorized(d);
        assert(load(read,record(version,d))==legal);
        if(legal){
            same_state(read,d);
            assert(snapshot(read)==record(old_version(d),d));
        }
    }

    // Exhaust all six new flags x all Rift flags x independently mixed days.
    // Day order is not chronology (older worlds can change their day counter).
    unsigned actual_new=0;
    for(unsigned fresh=0;fresh<64;++fresh)for(unsigned rift=0;rift<16;++rift)
    for(unsigned scenario=0;scenario<3;++scenario){
        Days d;d.fill(-1);
        if(scenario==1)d[7]=86;
        if(scenario==2)d[0]=100'000'000;
        for(unsigned i=0;i<4;++i)if(rift&(1u<<i))d[10+i]=i%2?1:100'000'000;
        for(unsigned i=0;i<6;++i)if(fresh&(1u<<i))d[14+i]=scenario?int(7-i):0;
        Ledger read;
        const bool legal=authorized(d);
        assert(load(read,record(4,d))==legal);
        if(!legal)continue;
        same_state(read,d);
        const auto version=fresh?4u:old_version(d);
        const auto bytes=record(version,d);
        assert(snapshot(read)==bytes);
        Ledger reopened;assert(load(reopened,bytes));
        same_state(reopened,d);
        if(fresh)++actual_new;
    }
    assert(actual_new>0);

    static_assert(visible_ids.size()==18&&visible_ids.back()==Id::Market_Supply&&
                  !visible(Id::Knight_Seal)&&!visible(Id::Knight_Crown));
    {
        Days old;old.fill(-1);old[0]=12;old[10]=15;old[18]=20;old[19]=21;
        Ledger archive;assert(load(archive,record(4,old)));
        assert(archive.count()==2&&snapshot(archive)==record(4,old));
        assert(!archive.day(Id::Knight_Seal)&&!archive.day(Id::Knight_Crown));
        assert(!archive.eligible(Id::Knight_Seal)&&!archive.eligible(Id::Knight_Crown)&&
               !archive.earn(Id::Knight_Seal,13)&&!archive.earn(Id::Knight_Crown,13)&&!archive.dirty());
        assert(archive.earn(Id::Market_Sale,22)&&archive.count()==3);
        old[16]=22;assert(snapshot(archive)==record(4,old));
    }
    Ledger author;
    assert(!author.eligible(Id::Knight_Seal)&&!author.eligible(Id::Knight_Crown)&&
           !author.earn(Id::Knight_Seal,7)&&!author.earn(Id::Knight_Crown,7)&&!author.dirty());
    constexpr std::array<Id,2> roots={Id::Alchemy_Brew,Id::Market_Sale};
    constexpr std::array<Id,2> children={Id::Alchemy_Cure,Id::Market_Supply};
    for(auto child:children)assert(!author.eligible(child)&&!author.earn(child,7)&&!author.dirty());
    assert(!author.earn(Id::Count,1)&&!author.earn(static_cast<Id>(0xFFFFFFFFu),1));
    for(unsigned i=0;i<roots.size();++i){
        assert(author.eligible(roots[i])&&author.earn(roots[i],i?int(i)*91:-6));
        assert(author.eligible(children[i])&&author.earn(children[i],100'000'001));
        assert(!author.earn(roots[i],7)&&!author.earn(children[i],42));
        assert(author.day(roots[i])==int(i)*91&&author.day(children[i])==100'000'000);
    }
    assert(!author.day(Id::Rift)&&author.count()==4);
    const auto stable=snapshot(author);
    const std::string prefix="OPTICRAFT_ADVANCEMENTS 4\n";
    for(const auto& bad:std::array<std::string,5>{
        stable+"42",stable.substr(0,stable.find_last_of(' ',stable.size()-3)+1),
        prefix+"0+1 "+stable.substr(prefix.size()),
        "OPTICRAFT_ADVANCEMENTS 5\n"+stable.substr(prefix.size()),
        prefix+"100000001 "+stable.substr(prefix.size())}){
        assert(!load(author,bad)&&snapshot(author)==stable&&author.dirty());
    }
    {
        Days d;d.fill(-1);d[0]=0;
        auto malformed=record(4,d);malformed.replace(prefix.size(),1,"-2");
        assert(!load(author,malformed)&&snapshot(author)==stable);
    }

    namespace fs=std::filesystem;
    const auto tmp=fs::temp_directory_path()/("oc-advancement137-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(tmp));
    const auto path=tmp/"advancements.txt";
    Ledger file;
    assert(file.open(path)&&file.available()&&file.count()==0);
    {std::ofstream out(path);out<<stable;}
    assert(file.open(path)&&file.count()==4&&!file.dirty()&&snapshot(file)==stable);
    {std::ofstream out(path);out<<stable<<" trailing";}
    assert(!file.open(path)&&!file.available()&&!file.dirty()&&!file.earn(Id::Scout,3));
    {std::ofstream out(path);out<<std::string(4097,' ');}
    assert(!file.open(path)&&!file.available());
    fs::remove_all(tmp);
}
}

int main(){
    using namespace Advancements;
    using namespace Rift_Advancement;
    progression_versions();
    Ledger l;
    constexpr const char* old="OPTICRAFT_ADVANCEMENTS 1\n9 -1 3 -1 -1 -1 -1 -1 -1 -1 4 \n";
    std::istringstream one(old);
    assert(l.read(one)&&l.count()==3&&!l.dirty()&&l.day(Id::Rift)==4);
    assert(!l.day(Id::Rift_Expedition)&&!l.day(Id::Rift_Glide));
    std::ostringstream preserved;l.write(preserved);
    assert(preserved.str()==old);
    assert(l.eligible(Id::Rift_Expedition)&&!l.eligible(Id::Rift_Glide));
    assert(!l.earn(Id::Rift_Glide,3)&&!l.earn(Id::Count,3));
    assert(l.earn(Id::Rift_Expedition,5)&&!l.earn(Id::Rift_Expedition,6));
    assert(l.eligible(Id::Rift_Glide)&&l.dirty());
    std::ostringstream interim;l.write(interim);
    assert(interim.str()=="OPTICRAFT_ADVANCEMENTS 2\n9 -1 3 -1 -1 -1 -1 -1 -1 -1 4 5 -1 \n");
    assert(l.earn(Id::Rift_Glide,7)&&!l.earn(Id::Rift_Glide,8)&&l.count()==5);
    std::ostringstream saved;l.write(saved);
    Ledger reopen;std::istringstream two(saved.str());
    assert(reopen.read(two)&&reopen.day(Id::Rift_Expedition)==5&&reopen.day(Id::Rift_Glide)==7&&!reopen.dirty());
    assert(reopen.day(Id::Scout)==9&&reopen.day(Id::Craft)==3&&reopen.count()==5);
    for(const char* bad:{
        "OPTICRAFT_ADVANCEMENTS 2\n9 -1 3 -1 -1 -1 -1 -1 -1 -1 4 -1 7 \n",
        "OPTICRAFT_ADVANCEMENTS 2\n9 -1 3 -1 -1 -1 -1 -1 -1 -1 -1 5 -1 \n",
        "OPTICRAFT_ADVANCEMENTS 2\n9 -1 3 -1 -1 -1 -1 -1 -1 -1 4 5 \n",
        "OPTICRAFT_ADVANCEMENTS 1\n9 -1 3 -1 -1 -1 -1 -1 -1 -1 4 5 \n",
        "OPTICRAFT_ADVANCEMENTS 2\n9 -1 3 -1 -1 -1 -1 -1 -1 -1 4 5 7 extra \n",
        "OPTICRAFT_ADVANCEMENTS 2\n9 -1 3 -1 -1 -1 -1 -1 -1 -1 4 5 100000001 \n",
        "OPTICRAFT_ADVANCEMENTS 3\n9 -1 3 -1 -1 -1 -1 -1 -1 -1 4 5 7 \n"}){
        std::istringstream in(bad);
        assert(!reopen.read(in)&&reopen.day(Id::Rift_Glide)==7);
    }
    reopen.reset();
    assert(!reopen.eligible(Id::Rift_Expedition)&&!reopen.earn(Id::Rift_Glide,7));
    assert(reopen.earn(Id::Rift,1)&&reopen.eligible(Id::Rift_Expedition));

    for(unsigned flags=0;flags<32;++flags)for(Site s:{Site::None,Site::Ship_Hold,Site::City_Treasury}){
        const bool survival=flags&1,alive=flags&2,spectator=flags&4,rift=flags&8,bound=flags&16;
        const bool valid=survival&&alive&&!spectator&&rift&&bound&&s!=Site::None;
        const auto deck=s==Site::City_Treasury?B::Purpur_Block:B::End_Stone_Bricks;
        assert(visit(survival,alive,spectator,rift,bound,B::Chest,deck,s)==valid);
        assert(!visit(survival,alive,spectator,rift,bound,B::Signal_Chest,deck,s));
        assert(!visit(survival,alive,spectator,rift,bound,B::Chest,B::Air,s));
    }
    Glide_Run run;
    for(int i=0;i<50;++i)assert(!run.observe(true,.05f,0.f,0.f));
    assert(!run.observe(false,.05f,0.f,0.f)&&run.distance==0&&run.seconds==0);
    for(int i=0;i<45;++i)assert(!run.observe(true,.05f,.4f,0.f)); // under 20 blocks
    assert(!run.observe(false,.05f,0.f,0.f));
    for(int i=0;i<12;++i)assert(!run.observe(true,.05f,2.f,0.f)); // over 20 but too short
    assert(!run.observe(true,.05f,300.f,0.f)&&run.distance==0&&run.seconds==0);
    assert(!run.observe(true,.35f,0.f,0.f));
    assert(!run.observe(true,.05f,std::numeric_limits<float>::infinity(),0.f));
    for(int i=0;i<39;++i)assert(!run.observe(true,.05f,0.f,.51f));
    assert(run.observe(true,.05f,0.f,.51f));
    std::cout<<"PASS 18 active + 2 archived badge slots, exhaustive v1-v4 masks and old canonical bytes, append-only roots/children, fail-closed files, 96 Rift visit gates and flight policy\n";
}
