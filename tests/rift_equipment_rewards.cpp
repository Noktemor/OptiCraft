#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/structures/Rift_Equipment_Rewards.h"
#include "world/structures/End_City_Loot.h"
#include "world/structures/Rift_Loot.h"
#include <array>
#include <cassert>
#include <iostream>
#include <tuple>

using B=Block_Types;
using Kind=Enchanting::Kind;
using namespace Rift_Equipment_Rewards;
Block_Registry::Block_Registry(){
    m_properties.resize(1257);
    for(auto id:{92u,97u})m_properties[id].tool_type=Tool_Type::Pickaxe;
    for(auto id:{94u,99u})m_properties[id].tool_type=Tool_Type::Shovel;
    for(auto id:{95u,100u})m_properties[id].tool_type=Tool_Type::Sword;
    for(const auto [i,slot]:{std::pair{102u,Armor_Slot::Head}, {103u,Armor_Slot::Chest},
                            {104u,Armor_Slot::Legs}, {105u,Armor_Slot::Feet},
                            {148u,Armor_Slot::Head}, {149u,Armor_Slot::Chest},
                            {150u,Armor_Slot::Legs}, {151u,Armor_Slot::Feet}})
        m_properties[i].armor_slot=slot;
    for(const auto& row:End_City_Loot::entries)if(primary(row.type))
        m_properties[static_cast<Block_ID>(row.type)].max_durability=100;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B type) const{return get_properties(static_cast<Block_ID>(type));}
const Block_Properties& Block_Registry::get_properties(Block_ID id) const{return m_properties.at(id);}

static auto plain_chest(){return Block_Entity::make(Block_Entity_Type::Chest);}
static auto scalar(const Item_Stack& s){
    return std::tie(s.type,s.count,s.damage,s.custom_name,s.coffer,s.survey_id,s.book);
}
int main(){
    unsigned eligible=0, quality[4]{}, types[1257]{}, kinds[Enchanting::kind_count]{};
    for(auto row:End_City_Loot::entries){
        if(const auto k=primary(row.type)){
            assert(row.lo==1&&row.hi==1&&Enchanting::supports(*k,{row.type,1}));
            ++eligible;
        }
    }
    assert(eligible==14);
    unsigned modified[2]{}, secondary=0;
    for(int domain=0;domain<2;++domain)for(uint32_t seed=0;seed<8192;++seed){
        const int x=-1631+int(seed),y=64+int(seed%32),z=7802-int(seed);
        auto before=plain_chest();
        if(domain) Rift_Loot::fill(before,seed,x,z,End_Ship::hold_kind);
        else End_City_Loot::fill(before,seed,x,y,z);
        auto actual=before, repeat=before;
        const bool available=std::any_of(before.slots.begin(),before.slots.end(),
             [](const auto& s){return s.count==1&&primary(s.type).has_value();});
        const bool applied=temper(actual,seed,x,y,z);
        assert(applied==available&&temper(repeat,seed,x,y,z)==applied);
        unsigned changes=0,airfoil=0,capsule=0;
        for(std::size_t i=0;i<actual.slots.size();++i){
            const auto& old=before.slots[i];const auto& s=actual.slots[i];const auto& copy=repeat.slots[i];
            assert(scalar(old)==scalar(s));
            airfoil+=s.type==B::Rift_Airfoil?s.count:0;
            capsule+=s.type==B::Wind_Capsule?s.count:0;
            if(enchanted(s)){
                ++changes; ++types[static_cast<Block_ID>(s.type)];
                assert(s.count==1&&primary(s.type));
            }
            unsigned enchantments=0;
            for(unsigned k=0;k<Enchanting::kind_count;++k){
                const auto kind=static_cast<Kind>(k);
                const int level=Enchanting::level(s,kind);
                assert(level==Enchanting::level(copy,kind)&&Enchanting::level(old,kind)==0);
                if(!level)continue;
                assert((kind==Kind::Unbreaking||kind==*primary(s.type))&&
                       level>=1&&level<=3&&Enchanting::supports(kind,s));
                ++quality[level];++kinds[k];++enchantments;
            }
            if(enchantments==2)++secondary;
            assert(enchantments<=2);
        }
        if(domain)assert(airfoil==1&&capsule>=4&&capsule<=6);
        assert(changes==(available?1u:0u));
        assert(!temper(actual,seed,x,y,z));
        assert(!temper(actual,seed+1,x+1,y+1,z+1));
        modified[domain]+=applied;
    }
    for(auto row:End_City_Loot::entries)if(primary(row.type))assert(types[static_cast<Block_ID>(row.type)]>0);
    assert(quality[1]&&quality[2]&&quality[3]&&secondary&&modified[0]&&modified[1]);
    for(auto kind:{Kind::Protection,Kind::Efficiency,Kind::Sharpness,Kind::Unbreaking})
        assert(kinds[static_cast<unsigned>(kind)]>0);

    auto medicine=plain_chest();Rift_Loot::fill(medicine,123,7,-11,End_Ship::medicine_kind);
    assert(!temper(medicine,123,7,70,-11));
    auto malformed=plain_chest();
    malformed.slots[0]={B::Iron_Boots,2};
    malformed.slots[1]={B::Diamond_Boots,1,-1};
    malformed.slots[2]={B::Diamond_Helmet,1};malformed.slots[2].survey_id=9;
    assert(!temper(malformed,0,0,0,0));
    malformed.slots[2]={B::Diamond_Helmet,1};
    malformed.slots[0].enchant_durability=-1;
    assert(!temper(malformed,0,0,0,0));
    malformed.slots[0]={B(94),1}; // an old enchanted chest remains unchanged
    malformed.slots[0].enchant_efficiency=3;
    assert(!temper(malformed,0,0,0,0)&&malformed.slots[2].enchant_protection==0);
    malformed.slots[0].enchant_mending=1;
    assert(!temper(malformed,0,0,0,0)&&malformed.slots[0].enchant_mending==1);
    malformed.slots.resize(1);assert(!temper(malformed,0,0,0,0));
    std::cout << modified[0] << " of 8192 city inventories; " << modified[1]
              << " of 8192 ship holds; " << secondary << " compatible secondary enhancements\n";
}
