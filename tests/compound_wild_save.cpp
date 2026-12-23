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
static Record make(unsigned kind,uint64_t id,int x){
    Record r;r.group=Group::Hostile;r.kind=kind;r.compound_id=id;
    r.position={x,15,0};r.hp=kind==spider_kind_id?12:18;
    r.custom_name=(kind==spider_kind_id?"Паук":"Лучник");
    return r;
}
static std::string row(const Record& r,int version) {
    std::ostringstream out;write(out,r,version);assert(out);return out.str();
}
int main(){
    auto mount=make(spider_kind_id,UINT64_MAX,20);
    auto rider=make(skeleton_kind_id,UINT64_MAX,90);
    auto orphan=make(skeleton_kind_id,4,-130);
    auto old=make(skeleton_kind_id,0,0);old.skeleton_rest=2;
    auto duplicate=mount;duplicate.hp=1;duplicate.position.x=199;
    std::ostringstream bad_version;write(bad_version,mount,11);
    assert(bad_version.fail()&&bad_version.str().empty());
    const auto minus=std::string("18446744073709551615");
    const auto valid_row=row(mount,12);
    for(const std::string token:{"-1","+1","01","18446744073709551616","0x1","1.0","2abc"}){
        auto corrupted=valid_row;corrupted.replace(corrupted.find(minus),minus.size(),token);
        std::istringstream f(corrupted);Record r=old;
        assert(!read(f,r,12)&&r.compound_id==0&&r.skeleton_rest==2);
    }
    {std::istringstream f(valid_row);Record r;assert(read(f,r,12)&&r.compound_id==UINT64_MAX&&r.custom_name==mount.custom_name);}
    auto bad=rider;bad.skeleton_rest=1;assert(!valid(bad));
    bad=rider;bad.kind=3;assert(!valid(bad));
    bad=mount;bad.group=Group::Fauna;assert(!valid(bad));
    for(int v:{9,10,11}){
        const auto before=row(old,v);std::istringstream check(before);Record r;
        assert(read(check,r,v)&&r.compound_id==0&&row(r,v)==before);
    }
    for(bool poisoned:{false,true}){
        std::string all=std::string(v12_magic)+"\n"+row(mount,12)+row(rider,12)+row(orphan,12)+row(old,12);
        if(poisoned)all+=row(duplicate,12);
        std::istringstream f(all);Store s;s.load(f,valid_equipment);
        assert(s.count()==4&&s.has_compounds()!=poisoned);
        unsigned pair=0,alone=0,detached=0;
        s.each([&](const Record& r){
            if(r.position.x==old.position.x){assert(r.compound_id==0&&r.skeleton_rest==2);return;}
            if(r.position.x==orphan.position.x){++alone;assert(r.compound_id==0&&r.custom_name==orphan.custom_name);return;}
            assert((r.position==mount.position&&r.hp==mount.hp)||(r.position==rider.position&&r.hp==rider.hp));
            if(r.compound_id==UINT64_MAX)++pair;else {assert(!r.compound_id);++detached;}
        });
        assert(alone==1&&pair==(poisoned?0:2)&&detached==(poisoned?2:0));
        std::ostringstream payload;s.save(payload,12);assert(payload);
        std::istringstream f2(std::string(v12_magic)+"\n"+payload.str());Store again;again.load(f2);
        assert(again.count()==4);
        if(!poisoned){
            assert(again.has_compound_role(UINT64_MAX,spider_kind_id));
            assert(again.has_compound_role(UINT64_MAX,skeleton_kind_id));
            again.unlink_compound(UINT64_MAX);
            assert(!again.has_compounds()&&again.count()==4);
        }
    }
    Store sleep;
    auto left=make(spider_kind_id,9,63),right=make(skeleton_kind_id,9,64);
    assert(sleep.add_compound_pair(left,right)&&sleep.count()==2&&sleep.has_compounds());
    assert(!sleep.add_compound_pair(left,right)&&sleep.count()==2);
    auto wrong=right;wrong.compound_id=10;
    assert(!sleep.add_compound_pair(left,wrong)&&sleep.count()==2);
    unsigned callbacks=0;
    sleep.wake({63,15,0},8,16,[&](const Record&){++callbacks;return true;});
    assert(callbacks==0&&sleep.count()==2);
    assert(!sleep.wake_compound({63,15,0},.5f,[&](const Record&,const Record&){++callbacks;return true;}));
    assert(callbacks==0&&sleep.count()==2);
    assert(!sleep.wake_compound({63,15,0},8,[&](const Record&,const Record&){++callbacks;return false;}));
    assert(callbacks==1&&sleep.count()==2);
    assert(sleep.wake_compound({63,15,0},8,[&](const Record& a,const Record& b){
        ++callbacks;assert(a.position==left.position&&a.hp==left.hp&&b.position==right.position&&b.hp==right.hp);return true;
    }));
    assert(callbacks==2&&sleep.count()==0&&!sleep.has_compounds());
    assert(sleep.add_compound_pair(left,right));sleep.clear();assert(!sleep.has_compounds());
    assert(sleep.add_compound_pair(left,right));sleep.clear_compounds();
    assert(!sleep.has_compounds()&&sleep.count()==2);
    sleep.wake({63,15,0},8,16,[&](const Record& r){assert(!r.compound_id);++callbacks;return true;});
    assert(callbacks==4&&sleep.count()==0);
    constexpr auto bird=Compound_Family::Bird;
    constexpr auto web=Compound_Family::Web;
    auto fowl=make(chicken_kind_id,9,63); fowl.group=Group::Passive;
    auto imp=make(bird_rider_kind_id,9,64);
    assert(valid(fowl)&&valid(imp));
    auto chick=fowl;chick.breeding.grow_left=1;assert(!valid(chick));
    assert(!sleep.add_compound_pair(fowl,right)&&!sleep.add_compound_pair(left,imp));
    assert(sleep.add_compound_pair(fowl,imp)&&sleep.add_compound_pair(left,right));
    assert(sleep.count()==4&&sleep.has_compounds(bird)&&sleep.has_compounds(web));
    std::ostringstream wrong_header;write(wrong_header,fowl,12);assert(wrong_header.fail()&&wrong_header.str().empty());
    assert(row(left,12)==row(left,13)&&row(right,12)==row(right,13));
    const auto mixed_header=std::string(v13_magic)+"\n";
    const auto mixed_rows=row(fowl,13)+row(imp,13)+row(left,13)+row(right,13);
    {
        Store backwards;
        std::istringstream stated_v12(std::string(v12_magic)+"\n"+mixed_rows);
        backwards.load(stated_v12);assert(backwards.count()==2&&backwards.has_compounds(web)&&!backwards.has_compounds(bird));
    }
    {
        Store mixed;
        std::istringstream stream(mixed_header+mixed_rows);mixed.load(stream,valid_equipment);
        assert(mixed.count()==4&&mixed.has_compounds(web)&&mixed.has_compounds(bird));
        assert(mixed.wake_compound(bird,{63,15,0},4,[&](const Record& a,const Record& b){
            assert(a.group==Group::Passive&&a.kind==chicken_kind_id&&b.kind==bird_rider_kind_id);
            return true;
        }));
        assert(mixed.count()==2&&mixed.has_compounds(web)&&!mixed.has_compounds(bird));
    }
    {
        auto duplicate_bird=fowl;duplicate_bird.hp=1;
        Store mixed;
        std::istringstream stream(mixed_header+mixed_rows+row(duplicate_bird,13));mixed.load(stream,valid_equipment);
        assert(mixed.count()==4&&mixed.has_compounds(web)&&!mixed.has_compounds(bird));
        unsigned old_bird_rows=0;
        mixed.each([&](const Record& r){if(compound_family(r)==bird){assert(!r.compound_id&&r.hp>1);++old_bird_rows;}});
        assert(old_bird_rows==2);
    }
    {
        auto switched=sleep;
        switched.clear_compounds(web);
        assert(switched.count()==4&&!switched.has_compounds(web)&&switched.has_compounds(bird));
    }
    sleep.unlink_compound(bird,9);
    assert(sleep.count()==4&&sleep.has_compounds(web)&&!sleep.has_compounds(bird));
    std::cout<<"PASS: OC_WILD_13 both families with same nominal ID; v12 Web rows unchanged; exclusive scoped wake and detach; Bird duplicate never poisons Web\n";
    std::cout<<"PASS: OC_WILD_12 uint64 bounds, unchanged older row routing, role validation, cross-region live-compatible pair and orphan, duplicate role suppression without accidental binding\n";
}
