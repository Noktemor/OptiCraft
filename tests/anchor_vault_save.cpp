#include "world/storage/Anchor_Vault_Save.h"
#include "world/storage/Coffer_Payload.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <cassert>
#include <iostream>
#include <sstream>

using B=Block_Types;
using Vault=std::array<Item_Stack,Anchor_Vault_Save::slots>;

Block_Registry::Block_Registry(){
    m_properties.resize(1250);
    for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="Registered "+std::to_string(i);
    auto& boots=m_properties[static_cast<unsigned>(B::Iron_Boots)];
    boots.armor_slot=Armor_Slot::Feet;boots.max_durability=100;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<Block_ID>(t));}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

static bool same(const Vault& a,const Vault& b){
    for(size_t i=0;i<a.size();++i)
        if(a[i].count!=b[i].count||!Item_Stack_Transfer::same(a[i],b[i]))return false;
    return true;
}
static std::string encode(const Vault& v){
    std::ostringstream out(std::ios::binary);
    assert(Anchor_Vault_Save::write(out,v));
    return out.str();
}
static bool decode(std::string s,Vault& v){
    std::istringstream in(std::move(s),std::ios::binary);
    return Anchor_Vault_Save::read(in,v);
}
int main(){
    Vault first{}, second{}, out{};
    first[0]={B::Iron_Boots,1,12};
    first[0].custom_name="Зимние ботинки";
    first[0].enchant_frost_step=2;first[0].enchant_mending=1;
    first[1]={k_filled_survey_map,1};first[1].survey_id=1024;
    first[2]={k_signed_book,1};
    auto pages=Player_Book::encode({"Север",{"День 1\nЗамёрзшая река.",""}});assert(pages);
    first[2].book=std::make_shared<const std::string>(*pages);
    first[3]={B::Enchanted_Book,1};
    first[3].enchant_silk_touch=1;first[3].enchant_deep_breath=3;
    first[3].enchant_frost_step=2;first[3].enchant_mending=1;
    Vault content{};
    content[0]=first[2];content[1]=first[3];content[26]=first[1];
    assert(Coffer_Payload::pack(content,first[26]));
    second[26]={B::Stone,64};
    const auto a=encode(first),b=encode(second);
    assert(a!=b&&decode(a,out)&&same(first,out));
    assert(decode(b,out)&&same(second,out));
    for(size_t i=0;i<a.size();++i)assert(!decode(a.substr(0,i),out)&&same(second,out));
    assert(!decode(a+"extra",out)&&same(second,out));
    auto invalid=a;invalid[7]='2';assert(!decode(invalid,out)&&same(second,out));
    invalid=a;invalid.replace(8,4,4,'\xff');assert(!decode(invalid,out)&&same(second,out));
    invalid=a;invalid[12]='\xff';assert(!decode(invalid,out)&&same(second,out));
    invalid=encode(Vault{});invalid[8]=28;invalid+='\0';assert(!decode(invalid,out)&&same(second,out));
    std::ostringstream rejected;
    assert(!Anchor_Vault_Save::write(rejected,std::span(first).first(26))&&rejected.str().empty());
    first[0].count=2;
    assert(!Anchor_Vault_Save::write(rejected,first)&&rejected.str().empty());
    std::istringstream wrong_size(b,std::ios::binary);
    assert(!Anchor_Vault_Save::read(wrong_size,std::span(out).first(26))&&same(second,out));
    std::cout<<"PASS: linked vault all-or-nothing, incompatible/truncated data, two saves and item metadata\n";
}
