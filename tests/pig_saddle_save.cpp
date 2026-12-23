#ifdef NDEBUG
#undef NDEBUG
#endif
#include "mobs/Wild_Mob_Save.h"
#include <cassert>
#include <iostream>
#include <limits>
#include <sstream>
#include <string_view>

// Same minimal registry stub as the existing header-only wild codec tests.
Block_Registry::Block_Registry(){m_properties.resize(1024);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types v)const{return get_properties(static_cast<Block_ID>(v));}
const Block_Properties& Block_Registry::get_properties(Block_ID v)const{return m_properties.at(v);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

using namespace Wild_Mob_Save;
static std::string encode(const Record& r,int ver){
    std::ostringstream out;write(out,r,ver);assert(out);return out.str();
}
static bool decode(std::string_view text,Record& r,int ver){
    std::istringstream in{std::string(text)};return read(in,r,ver);
}
static std::string old_row(int version){
    std::ostringstream out;
    out<<"0 0 0 12 65 4 14 0 0 0 0 0 0 0 1 0 360 0 0 0 \"\"";
    if(version>=2)out<<" 0";                // trust
    if(version>=3)for(std::size_t i=0;i<equip_count;++i)out<<" 0";
    if(version>=6)out<<" 0 0 0 0 0";        // leash
    if(version>=8)out<<" 0";                // recoverable armor
    if(version>=7)out<<" -";                // extra equipment
    if(version>=9)out<<" 0";                // posture
    if(version>=10)out<<" 0";               // fleece
    return out.str();
}
int main(){
    static_assert(std::string_view(magic)=="OC_WILD_10"&&std::string_view(v11_magic)=="OC_WILD_11");
    static_assert(unsigned(Pig_Saddle::None)==0&&unsigned(Pig_Saddle::Worn)==1&&unsigned(Pig_Saddle::Pending_Drop)==2);
    for(int ver=1;ver<=10;++ver){
        auto line=old_row(ver);
        Record neutral;
        assert(decode(line,neutral,ver)&&neutral.group==Group::Pig&&neutral.hp==14.f&&neutral.pig_saddle==Pig_Saddle::None);
        if(ver>=9)assert(encode(neutral,ver)==line+"\n");
        Store store;
        std::istringstream in("OC_WILD_"+std::to_string(ver)+"\n"+line+"\n");
        store.load(in,valid_equipment);
        assert(store.count()==1&&!store.has_pig_saddle());
    }
    Record bare;
    bare.position={-66.f,31.f,126.f};bare.hp=8.f;bare.custom_name="Северный \"поросёнок\"";
    bare.effects="1 0 0 0 0";
    Record worn=bare;worn.pig_saddle=Pig_Saddle::Worn;
    Record pending=worn;pending.hp=0;
    pending.pig_saddle=Pig_Saddle::Pending_Drop;
    pending.leash={Animal_Lead::Mode::Fence,true,{-67,32,126}};
    assert(valid(bare)&&valid(worn)&&valid(pending)&&pending_pig_saddle(pending)&&!pending_pig_saddle(worn));
    for(int old:{9,10})for(auto r:{worn,pending}){
        std::ostringstream blocked;write(blocked,r,old);
        assert(!blocked&&blocked.str().empty());
    }

    for(const auto* src:{&bare,&worn,&pending}){
        const auto row=encode(*src,11);
        Record back;
        assert(decode(row,back,11)&&!decode(row,back,10));
        assert(back.hp==src->hp&&back.position==src->position&&back.pig_saddle==src->pig_saddle&&back.custom_name==src->custom_name&&
               back.effects==src->effects&&back.leash.mode==src->leash.mode&&back.leash.paid==src->leash.paid&&back.leash.anchor==src->leash.anchor);
        assert(encode(back,11)==row);
    }

    // Bad v11 field widths and suffixes may not partially overwrite a record.
    const auto head=old_row(10);
    for(const auto& suffix:std::array<std::string_view,11>{
        "", " \"old shape without saddle\"", " 3", " -1", " +1", " 01", " 1.0", " 1x", " 256", " 1 unquoted", " 1 \"ok\" trailing"}){
        Record kept=pending;
        assert(!decode(head+std::string(suffix),kept,11)&&kept.pig_saddle==Pig_Saddle::Pending_Drop&&kept.custom_name==pending.custom_name);
    }
    assert(!decode(head+" 0",bare,0)&&!decode(head+" 0",bare,12));
    for(const auto group:{Group::Pig,Group::Passive,Group::Horse,Group::Hostile,Group::Fauna,Group::PendingSplit})
    for(const auto saddle:{Pig_Saddle::None,Pig_Saddle::Worn,Pig_Saddle::Pending_Drop,Pig_Saddle(255)})
    for(float hp:{-1.f,0.f,.5f,10001.f})
    for(float grow:{0.f,.1f}){
        Record item;
        item.group=group;item.position={0.f,65.f,0.f};item.hp=hp;item.breeding.grow_left=grow;item.pig_saddle=saddle;
        if(group==Group::PendingSplit){item.kind=slime_kind_id;item.tier=1;}
        const bool expected=saddle==Pig_Saddle::None
            ?(group==Group::PendingSplit?hp==0.f:hp==.5f)
            :(group==Group::Pig&&grow==0.f&&((saddle==Pig_Saddle::Worn&&hp==.5f)||(saddle==Pig_Saddle::Pending_Drop&&hp==0.f)));
        Record readback;
        assert(valid(item)==expected);
        assert(decode(encode(item,11),readback,11)==expected);
    }
    auto invalid=pending;
    invalid.leash.anchor.y=std::numeric_limits<int>::max();
    assert(!valid(invalid));

    Record skeleton;
    skeleton.group=Group::Hostile;skeleton.kind=skeleton_kind_id;skeleton.position={130.f,65.f,300.f};
    skeleton.hp=10.f;skeleton.skeleton_rest=2;skeleton.custom_name="Guard";
    Record sheep;
    sheep.group=Group::Passive;sheep.kind=1;sheep.fleece_color=9;sheep.position={40.f,65.f,24.f};
    sheep.hp=5.f;
    Store mixed;
    std::istringstream load("OC_WILD_11\n"+encode(pending,11)+encode(worn,11)+encode(skeleton,11)+encode(sheep,11)+
        head+" 99\n"+head+"\n");
    mixed.load(load,valid_equipment);
    assert(mixed.count()==4&&mixed.has_pig_saddle()&&mixed.has_colored_fleece());
    int failures=0;
    assert(mixed.wake(worn.position,1.f,1,[&](const Record& r){
        assert(pending_pig_saddle(r)&&r.leash.paid);++failures;return false;
    })==1);
    assert(failures==1&&mixed.has_pig_saddle()&&mixed.count()==4);
    std::ostringstream checkpoint;checkpoint<<v11_magic<<'\n';mixed.save(checkpoint,11);
    Store reopened;std::istringstream again(checkpoint.str());reopened.load(again,valid_equipment);
    assert(reopened.count()==4&&reopened.has_pig_saddle());
    unsigned pending_drops=0,worn_wakes=0;
    assert(reopened.wake(worn.position,1.f,4,[&](const Record& r){
        assert(r.position==worn.position);
        if(pending_pig_saddle(r)){assert(r.leash.paid&&r.hp==0&&!r.breeding.is_baby());++pending_drops;}
        else{assert(r.pig_saddle==Pig_Saddle::Worn&&r.hp==8);++worn_wakes;}
        return true;
    })==2);
    assert(pending_drops==1&&worn_wakes==1&&!reopened.has_pig_saddle()&&reopened.count()==2&&reopened.has_colored_fleece());
    assert(reopened.wake(worn.position,1.f,4,[](const Record&){assert(false);return false;})==0);
    std::ostringstream recovered;recovered<<magic<<'\n';reopened.save(recovered,10);
    Store unchanged;std::istringstream stable(recovered.str());unchanged.load(stable,valid_equipment);
    assert(unchanged.count()==2&&!unchanged.has_pig_saddle()&&unchanged.has_colored_fleece());

    std::cout<<"PASS legacy v1-v10 and exact v9/v10 rows, v11 adult worn/pending hp and strict columns, named/paid-leash mixed save and retry-safe sleeping transfers.\n";
}
