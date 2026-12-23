#include "world/fluids/Frost_Step.h"
#include "world/enchanting/Anvil.h"
#include "world/enchanting/Silk_Mining.h"
#include <cassert>
#include <iostream>
using B=Block_Types;
using K=Enchanting::Kind;
Block_Registry::Block_Registry(){
    m_properties.resize(1250);
    for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="Fixture "+std::to_string(i);
    for(auto id:{B::Iron_Boots,B::Gold_Boots,B::Diamond_Boots,B::Leather_Boots}){
        auto& p=m_properties[static_cast<unsigned>(id)];p.max_durability=120;p.armor_slot=Armor_Slot::Feet;
    }
    auto& p=m_properties[static_cast<unsigned>(B::Iron_Helmet)];p.max_durability=100;p.armor_slot=Armor_Slot::Head;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry b;return b;}
const Block_Properties& Block_Registry::get_properties(B b) const {return get_properties(static_cast<Block_ID>(b));}
const Block_Properties& Block_Registry::get_properties(Block_ID b) const {return m_properties.at(b);}
int main(){
    int choices[3]{};
    for(unsigned i=0;i<16;++i)++choices[Frost_Step::treasure_level(i)];
    assert(choices[0]==12&&choices[1]==3&&choices[2]==1);
    for(int l:{0,1,2,3}){
        int n=0;const int r=Frost_Step::radius(l);
        Frost_Step::for_each(l,[&](int x,int z){assert(x*x+z*z<=r*r);++n;});
        assert(n==(l==1?29:l==2?49:0));
    }
    for(int x=-100;x<100;++x)for(int z=-30;z<30;++z)assert(Frost_Step::thaw_ticks(x,z)>=100&&Frost_Step::thaw_ticks(x,z)<=160);
    assert(Frost_Step::eligible(B::Water,0,B::Air,B::Stone));
    for(unsigned m=1;m<=255;++m)assert(!Frost_Step::eligible(B::Water,uint8_t(m),B::Air,B::Stone));
    for(auto above:{B::Stone,B::Water,B::Water_Bucket,B::Sea_Grass})assert(!Frost_Step::eligible(B::Water,0,above,B::Stone));
    for(auto tile:{B::Sea_Grass,B::Lava,B::Ice,B::Frost_Sheet})assert(!Frost_Step::eligible(tile,0,B::Air,B::Stone));
    assert(!Frost_Step::eligible(B::Water,0,B::Air,B::Kelp));
    auto b=Item_Stack{B::Book,1};assert(Enchanting::apply(b,K::Frost_Step,1));
    auto out=Anvil::offer({B::Iron_Boots,1},b);assert(out.result.enchant_frost_step==1&&out.cost==1&&out.donor_count==1);
    out=Anvil::offer(out.result,b);assert(out.result.enchant_frost_step==2&&out.cost==3&&out.result.anvil_work==2);
    assert(Anvil::offer(out.result,b).result.is_empty());
    assert(Anvil::offer({B::Iron_Helmet,1},b).result.is_empty());
    for(unsigned i=0;i<200;++i)for(auto o:Enchanting::offers({B::Book,1},4,i))assert(o.kind!=K::Frost_Step);
    assert(Silk_Mining::tool_for(B::Frost_Sheet)==Tool_Type::None);
    std::cout<<"PASS Frost radii 29/49 cells, source-only, treasure odds, anvil levels and Silk exclusion.\n";
}
