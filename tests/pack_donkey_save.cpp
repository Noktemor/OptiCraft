#include "mobs/Owned_Animal_Save.h"
#include "world/storage/Coffer_Payload.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <cassert>
#include <iostream>
#ifndef OPTICRAFT_PACK_SAVE_REGISTRY_ONLY
#include "mobs/Wild_Mob_Save.h"
#endif

using B=Block_Types;
Block_Registry::Block_Registry(){
    m_properties.resize(1250);
    for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="Known "+std::to_string(i);
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<Block_ID>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

#ifndef OPTICRAFT_PACK_SAVE_REGISTRY_ONLY
using R=Horse_Save::Record;
static std::string encode(const R& r){
    std::ostringstream out;
    Horse_Save::write(out,r);assert(out);
    return out.str();
}
static bool decode(const std::string& s,R& r){
    std::istringstream in(s);return Horse_Save::read(in,r);
}
static bool same_cargo(const R& a,const R& b){
    if(a.cargo.size()!=b.cargo.size())return false;
    for(size_t i=0;i<a.cargo.size();++i)
        if(a.cargo[i].count!=b.cargo[i].count||!Item_Stack_Transfer::same(a.cargo[i],b.cargo[i]))return false;
    return true;
}
int main(){
    R plain,result;
    plain.position={-5,64,128};plain.hp=15;
    const std::string legacy="H -5 64 128 15 0 0 0 0 0 0 0 \"\"\n";
    assert(encode(plain)==legacy&&decode(legacy,result)&&!result.donkey&&!result.pending_death&&result.cargo.empty());
    R pack=plain;pack.donkey=true;
    const std::string no_box=encode(pack);
    assert(decode(no_box,result)&&result.donkey&&result.cargo.empty());
    pack.cargo.resize(Horse_Save::pack_slots);
    assert(decode(encode(pack),result)&&result.donkey&&result.cargo.size()==15&&result.cargo[0].is_empty());
    pack.effects="1 0 0 0 0";pack.custom_name="Дальний путь";
    auto& note=pack.cargo[0];note={k_signed_book,1};
    const auto content=Player_Book::encode({"Приключение",{"Первые заметки",""}});assert(content);
    note.book=std::make_shared<const std::string>(*content);
    auto& enchanted=pack.cargo[1];enchanted={B::Enchanted_Book,1};
    enchanted.custom_name="Four powers";enchanted.enchant_silk_touch=1;
    enchanted.enchant_deep_breath=3;enchanted.enchant_frost_step=2;enchanted.enchant_mending=1;
    pack.cargo[14]={k_filled_survey_map,1};pack.cargo[14].survey_id=235;
    std::array<Item_Stack,Coffer_Payload::slots> stash{};stash[26]=note;stash[20]=enchanted;
    assert(Coffer_Payload::pack(stash,pack.cargo[10]));
    auto charged=encode(pack);
    {
        R foal=pack;foal.breeding.make_baby();
        std::ostringstream rejected;Horse_Save::write(rejected,foal);
        assert(rejected.fail()&&rejected.str().empty());
    }
    assert(decode(charged,result)&&same_cargo(pack,result)&&result.custom_name==pack.custom_name&&result.effects==pack.effects);
    pack.hp=0;pack.pending_death=true;
    auto pending=encode(pack);
    assert(decode(pending,result)&&result.pending_death&&result.hp==0&&same_cargo(pack,result));
    assert(!decode(pending.substr(0,pending.size()-3),result)&&same_cargo(pack,result));
    assert(!decode(pending.substr(0,pending.size()-1)+"ff",result));
    for(auto meta:{"donkey 1 0","donkey 0 16 00","donkey 0 15 0","donkey 0 15 zz","donkey 2 0","donkey 0 0 trailing"}){
        assert(!decode(legacy.substr(0,legacy.size()-1)+" "+meta,result)&&result.pending_death);
    }
    pack.armor=Horse_Barding::iron;
    std::ostringstream bad;Horse_Save::write(bad,pack);assert(bad.fail()&&bad.str().empty());
    std::istringstream all(std::string(Pet_Save::magic)+"\n"+std::string(Horse_Save::max_row+1,'x')+"\nH bad\n"+pending+legacy);
    int seen=0;
    assert(Owned_Animal_Save::read_all(all,[](const auto&){assert(false);},[&](const R& r){
        ++seen;if(seen==1)assert(r.donkey&&r.pending_death&&same_cargo(r,pack));else assert(!r.donkey);
    })&&seen==2);
    Wild_Mob_Save::Record w;w.group=Wild_Mob_Save::Group::Horse;w.position={0,64,0};w.hp=12;
    assert(Wild_Mob_Save::valid(w));w.kind=1;assert(Wild_Mob_Save::valid(w));w.kind=2;assert(Wild_Mob_Save::valid(w));w.kind=3;assert(!Wild_Mob_Save::valid(w));
    std::cout<<"PASS: donkey cargo and empty chest, pending escrow, legacy rows, malformed and overlong records, wild kind\n";
}
#endif
