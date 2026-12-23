#include "world/storage/Silk_Text.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Carrier_Save.h"
#include <cassert>
#include <iostream>
#include <sstream>

using B=Block_Types;
constexpr auto gate_button=static_cast<B>(410);
Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    for(unsigned i=1;i<m_properties.size();++i)m_properties[i].name="item";
    m_properties[unsigned(B::Bow)].max_durability=240;
    m_properties[unsigned(B::Fishing_Rod)].max_durability=90;
    m_properties[unsigned(gate_button)].shape=Block_Shape::Button;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B id)const{return get_properties(Block_ID(id));}
const Block_Properties& Block_Registry::get_properties(Block_ID id)const{return m_properties.at(id<m_properties.size()?id:0);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

int main(){
    Item_Stack book{B::Enchanted_Book,1};
    book.enchant_silk_touch=1;book.enchant_bow_force=5;book.enchant_water_call=2;
    {
        std::ostringstream out;
        Silk_Text::write_suffix(out,book);
        assert(out.str()==" e2 3 7 1 12 5 13 2");
        Item_Stack roundtrip{B::Enchanted_Book,1};
        std::istringstream in(out.str());
        assert(Silk_Text::read_suffix(in,roundtrip)&&Enchanting::same_ranks(roundtrip,book));
        std::istringstream legacy(" silk bowforce 5 watercall 2");
        roundtrip={B::Enchanted_Book,1};
        assert(Silk_Text::read_suffix(legacy,roundtrip)&&Enchanting::same_ranks(roundtrip,book));
        for(const char* src:{" e2 0"," e2 32"," e2 1 255 1"," e2 2 12 5 7 1"," e2 2 12 5 12 4",
                            " e2 1 12 6"," e2 1 12 5 junk"," silk e2 1 12 5"," e2 1 12 5 watercall 1",
                            " e2 1 12 5 e2 1 13 1"," e2 1 12\n5"," e2 113 2"," e2 1 12 5frost 1"}){
            Item_Stack empty{B::Enchanted_Book,1};
            std::istringstream bad(src);
            assert(!Silk_Text::read_suffix(bad,empty)&&!Enchanting::has_rank_data(empty));
        }
        std::istringstream old_position(" e2 1 12 5");
        Item_Stack mixed{B::Enchanted_Book,1};
        mixed.enchant_durability=1;
        assert(!Silk_Text::read_suffix(old_position,mixed)&&mixed.enchant_durability==1&&mixed.enchant_bow_force==0);
    }
    const auto bow=std::to_string(unsigned(B::Bow)),rod=std::to_string(unsigned(B::Fishing_Rod)),bk=std::to_string(unsigned(B::Enchanted_Book));
    const auto text="sel 0\nh 0 "+bow+" 1\nhd 0 7\nname h 0 \"North\"\nench2 h 0 2 0 1 12 5\n"
                    "h 1 "+rod+" 1\nench2 h 1 1 200 1\nh 2 "+rod+" 1\nench2 h 2 1 13 3\n"
                    "h 3 "+bow+" 1\nench2 h 3 1 12 5\nhe 3 1\n"
                    "h 4 "+bow+" 1\nhe 4 2\nench2 h 4 1 12 4\n"
                    "h 5 "+rod+" 1\nench2 h 5 1 13\nh 6 "+rod+" 1\nench2 h 6 1 13 2\n"
                    "ui_return 6 "+bk+" 1 0 0 0 0 0 0 0 0 \"\" e2 3 7 1 12 5 13 2\n";
    Inventory a,b;
    a.set_mode(Game_Mode::Survival);b.set_mode(Game_Mode::Survival);
    a.deserialize(text);
    const auto base=a.get_hotbar_slot(0);
    assert(base.damage==7&&base.custom_name=="North"&&base.enchant_durability==1&&base.enchant_bow_force==5);
    assert(a.get_hotbar_slot(1).type==B::Fishing_Rod&&a.get_hotbar_slot(1).enchant_water_call==0);
    assert(a.get_hotbar_slot(2).enchant_water_call==3);
    assert(a.get_hotbar_slot(3).enchant_durability==1&&a.get_hotbar_slot(3).enchant_bow_force==0);
    assert(a.get_hotbar_slot(4).enchant_durability==2&&a.get_hotbar_slot(4).enchant_bow_force==0);
    assert(a.get_hotbar_slot(5).enchant_water_call==0&&a.get_hotbar_slot(6).enchant_water_call==2);
    assert(Enchanting::same_ranks(a.offhand(),book));
    const auto re=a.serialize();
    assert(re.find("ench2 h 0 2 0 1 12 5")!=std::string::npos&&re.find("\nhe ")==std::string::npos);
    assert(re.find(" 1 0 0 0 0 0 0 0 0 \"\" e2 3 7 1 12 5 13 2")!=std::string::npos);
    b.deserialize(re);assert(b.serialize()==re);

    Dropped_Item enchanted,arrow,back;
    enchanted.stack=base;enchanted.position={1.5f,64.f,2.5f};enchanted.velocity={.5f,0.f,-.25f};
    Dropped_Item malformed_gear=enchanted;
    malformed_gear.stack.enchant_bow_force=6;
    std::ostringstream refused;assert(!Dropped_Item_Codec::write(refused,malformed_gear)&&refused.str().empty());
    arrow.stack={B::Arrow,1};arrow.position={3.5f,64.25f,4.5f};
    arrow.button_anchor=Arrow_Button_Anchor{{3,64,4},gate_button,2};
    std::stringstream ground;
    assert(Dropped_Item_Codec::write(ground,enchanted)&&Dropped_Item_Codec::write(ground,arrow));
    assert(ground.str().find(" e2 2 0 1 12 5")!=std::string::npos&&
           ground.str().find(" pin 3 64 4 410 2")!=std::string::npos);
    assert(Dropped_Item_Codec::read(ground,back)&&Dropped_Item_Codec::equal(enchanted,back));
    assert(Dropped_Item_Codec::read(ground,back)&&Dropped_Item_Codec::equal(arrow,back));
    auto fractured=ground.str();
    const auto x=fractured.find(" e2 2 0 1 12 5");
    fractured.erase(x+13,1); // remove rank, not the following arrow row
    std::stringstream resync(fractured);
    assert(!Dropped_Item_Codec::read(resync,back)&&Dropped_Item_Codec::equal(arrow,back));
    assert(Dropped_Item_Codec::read(resync,back)&&Dropped_Item_Codec::equal(arrow,back));

    auto cargo=Block_Entity::make(Block_Entity_Type::Chest);
    cargo.slots[0]=book;cargo.slots[1]=base;
    std::stringstream carrier;
    Carrier_Save::write(carrier,{0,65,0},5.f,&cargo,"fx","Runner");
    Carrier_Save::Record reread;
    assert(Carrier_Save::read(carrier,reread,1300)&&reread.custom_name=="Runner"&&reread.effects=="fx");
    assert(Enchanting::same_ranks(reread.cargo.slots[0],book)&&Enchanting::same_ranks(reread.cargo.slots[1],base));
    assert(reread.cargo.slots[1].damage==7&&reread.cargo.slots[1].custom_name=="North");
    std::cout<<"PASS: counted registry text inventory/drop/carrier, genuine pinned arrow, old rank suffix, mixed/unknown/order/level guards, bounded rows and unaffected neighbors\n";
}
