#include "mobs/Wild_Mob_Save.h"
#include <cassert>
#include <iostream>
#include <limits>
#include <sstream>

// The production codecs are header-only. This fixture only creates records
// without equipment; a tiny empty registry supplies link dependencies.
Block_Registry::Block_Registry(){m_properties.resize(1024);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types v)const{return get_properties(static_cast<Block_ID>(v));}
const Block_Properties& Block_Registry::get_properties(Block_ID v)const{return m_properties.at(v);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

using namespace Wild_Mob_Save;
static std::string old_row(unsigned kind,int version){
    std::ostringstream out;
    out<<"3 "<<kind<<" 2 12 65 4 14 0 0 0 0 0 0 0 1 0 360 0 0 0 \"\"";
    if(version>=2)out<<" 0";               // trust
    if(version>=3)out<<" 0 0 0 0 0 0";     // equipment
    if(version>=6)out<<" 0 0 0 0 0";       // leash
    if(version>=8)out<<" 0";               // recoverable armor
    if(version>=7)out<<" -";               // extra equipment
    if(version>=9)out<<" 0";               // skeleton posture
    if(version>=10)out<<" 0";              // fleece
    return out.str();
}
int main(){
    static_assert(heathwatch_weaver_kind_id==14&&retired_guard_kind==13&&dune_worn_kind_id==16&&rime_archer_kind_id==17&&mine_spinner_kind_id==18&&bird_rider_kind_id==19&&storm_rider_kind_id==20&&storm_omen_kind_id==21&&heathwatch_guard_kind_id==23&&hostile_kind_count==24);
    for(unsigned n=0;n<13;++n)assert(valid_hostile_kind(n));
    assert(valid_hostile_kind(14)&&!valid_hostile_kind(13)&&valid_hostile_kind(15)&&valid_hostile_kind(16)&&valid_hostile_kind(17)&&valid_hostile_kind(18)&&valid_hostile_kind(19)&&valid_hostile_kind(20)&&!valid_hostile_kind(21)&&!valid_hostile_kind(22)&&valid_hostile_kind(23)&&!valid_hostile_kind(24));
    assert(!valid_hostile_kind(std::numeric_limits<unsigned>::max()));

    for(int version=1;version<=10;++version){
        std::istringstream legacy(old_row(12,version));
        Record old;
        assert(read(legacy,old,version)&&old.kind==12&&old.tier==2&&old.hp==14);
        for(unsigned invalid:{13u,21u,22u,99u,std::numeric_limits<unsigned>::max()}){
            std::istringstream tampered(old_row(invalid,version));
            assert(!read(tampered,old,version)&&old.kind==12&&old.hp==14);
        }
        if(version>=9){
            std::ostringstream rewritten;write(rewritten,old,version);
            assert(rewritten.str()==old_row(12,version)+"\n");
        }
    }

    Record weaver;
    weaver.group=Group::Hostile;weaver.kind=heathwatch_weaver_kind_id;weaver.tier=2;
    weaver.position={-3896.5f,74.f,-2311.25f};
    weaver.hp=11.25f;weaver.yaw=35.f;weaver.effects="1 0 0 0 0";
    weaver.custom_name="Дозорный";
    assert(valid(weaver)&&valid_equipment(weaver));
    for(int version:{9,10}){
        std::ostringstream out;
        out<<(version==9?v9_magic:magic)<<'\n';
        out<<old_row(0,version)<<'\n'<<old_row(13,version)<<'\n'<<old_row(21,version)<<'\n';
        write(out,weaver,version);
        std::istringstream fresh(out.str());
        Store queue;queue.load(fresh,valid_equipment);
        assert(queue.count()==2);
        auto want=queue.wake(weaver.position,8.f,8,[&](const Record& r){
            assert(r.group==Group::Hostile&&r.kind==heathwatch_weaver_kind_id&&r.tier==weaver.tier);
            assert(r.position==weaver.position&&r.hp==weaver.hp&&r.yaw==weaver.yaw);
            assert(r.custom_name==weaver.custom_name&&r.effects==weaver.effects);
            return true;
        });
        assert(want==1&&queue.count()==1);
        std::ostringstream after;queue.save(after,version);
        assert(after.str()==old_row(0,version)+"\n");
    }
    // A single OC_WILD_10 stream of records can retain all previous
    // species bytes and the appended type without changing either header.
    static_assert(std::string_view(magic)=="OC_WILD_10");
    Record desert;
    desert.group=Group::Hostile;desert.kind=dune_worn_kind_id;
    desert.position={12.5f,65.f,4.5f};desert.hp=17.25f;desert.yaw=135.f;
    desert.custom_name="Бархан";desert.effects="1 0 0 0 0";
    assert(valid(desert)&&valid_equipment(desert));
    Record frost=desert;
    frost.kind=rime_archer_kind_id;
    frost.position={10.5f,66.f,7.5f};frost.hp=19.5f;frost.yaw=237.f;
    frost.custom_name="Иней";
    assert(valid(frost)&&valid_equipment(frost));
    Record spinner=frost;
    spinner.kind=mine_spinner_kind_id;
    spinner.position={19.25f,31.f,3.5f};spinner.hp=8.5f;spinner.yaw=17.f;
    spinner.custom_name="Прядильщик";
    assert(valid(spinner)&&valid_equipment(spinner));
    for(const Record* variant:{&frost,&spinner})for(const uint8_t posture:{1,2}){
        Record invalid_posture=*variant;
        invalid_posture.skeleton_rest=posture;
        assert(!valid(invalid_posture));
        std::ostringstream encoded;write(encoded,invalid_posture);
        std::istringstream in(encoded.str());
        Record retained=desert;
        assert(!read(in,retained)&&retained.kind==dune_worn_kind_id&&retained.hp==desert.hp);
        invalid_posture.kind=skeleton_kind_id;assert(valid(invalid_posture));
    }

    for(int version:{9,10}){
        constexpr std::array<unsigned,15> previous{0,1,2,3,4,5,6,7,8,9,10,11,12,14,15};
        std::ostringstream input,expected;
        const auto* header=version==9?v9_magic:magic;
        input<<header<<'\n';
        for(auto kind:previous){
            const auto row=old_row(kind,version);
            input<<row<<'\n';
            expected<<row<<'\n';
            if(kind==12)input<<old_row(13,version)<<'\n';
            if(kind==14)input<<old_row(21,version)<<'\n';
        }
        write(input,desert,version);write(expected,desert,version);
        write(input,frost,version);write(expected,frost,version);
        write(input,spinner,version);write(expected,spinner,version);
        Store mixed;
        std::istringstream stream(input.str());mixed.load(stream,valid_equipment);
        assert(mixed.count()==18);
        std::ostringstream snapshot;mixed.save(snapshot,version);
        assert(snapshot.str()==expected.str());
        Store reopened;
        std::istringstream persisted(std::string(header)+"\n"+snapshot.str());
        reopened.load(persisted,valid_equipment);
        assert(reopened.count()==mixed.count());
        unsigned found_desert=0,found_frost=0,found_spinner=0;
        reopened.each([&](const Record& row){
            const Record* want=nullptr;
            if(row.kind==dune_worn_kind_id){++found_desert;want=&desert;}
            if(row.kind==rime_archer_kind_id){++found_frost;want=&frost;}
            if(row.kind==mine_spinner_kind_id){++found_spinner;want=&spinner;}
            if(want)assert(row.group==Group::Hostile&&row.position==want->position&&row.yaw==want->yaw&&
                           row.hp==want->hp&&row.custom_name==want->custom_name&&row.effects==want->effects);
        });
        assert(found_desert==1&&found_frost==1&&found_spinner==1);
    }

    for(int version:{9,10,11,12,13}){
        const auto old=old_row(20,version<=10?version:10);
        const auto new_suffix=version>=12?" 0 0":version==11?" 0":"";
        std::istringstream saved(old+new_suffix);
        Record storm;
        assert(read(saved,storm,version)&&storm.kind==storm_rider_kind_id&&storm.hp==14);
        std::ostringstream bytes;write(bytes,storm,version);assert(bytes.str()==old+new_suffix+"\n");
        storm.kind=storm_omen_kind_id;assert(!valid(storm)); // sole owner is the dedicated state
        storm.kind=storm_rider_kind_id;storm.skeleton_rest=1;assert(!valid(storm));
        storm.skeleton_rest=0;storm.compound_id=1;assert(!valid(storm));
    }
    Record changed=weaver;
    changed.tier=3;assert(!valid(changed));
    changed=weaver;changed.skeleton_rest=1;assert(!valid(changed));
    changed=weaver;changed.recoverable_armor=1;assert(!valid(changed));
    changed=weaver;changed.group=Group::PendingSplit;changed.hp=0.f;assert(!valid(changed));
    changed=weaver;changed.group=Group::Horse;assert(!valid(changed));

    Record fauna=weaver;fauna.group=Group::Fauna;
    assert(valid(fauna)); // fauna ID 14 is not the hostile ID 14
    std::stringstream f;write(f,fauna);
    Record revived;assert(read(f,revived)&&revived.group==Group::Fauna&&revived.kind==14);
    std::cout<<"PASS: ID14 Weaver, ID15 Borer, ID16 DuneWorn, ID17 Rime Archer and ID18 Mine Spinner coexist in unchanged OC_WILD_9/10 schema; legacy 1–10 admit stable hostiles, retired 13 and unknown IDs dropped; exact older rows, named sleeping survivor and group validation\n";
}
