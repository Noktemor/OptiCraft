#include "world/decoration/Armor_Stands.h"
#include "mobs/Wild_Mob_Save.h"
#include <cassert>
#include <sstream>
#include <string_view>

Block_Registry::Block_Registry(){
    m_properties.resize(1024);
    for(unsigned i=0;i<4;++i){
        auto& b=m_properties[unsigned(Block_Types::Iron_Helmet)+i];b.name="Armor";
        b.armor_slot=Armor_Slot(i+1);b.max_durability=220;
    }
    m_properties[unsigned(Block_Types::Armor_Display)].name="Stand";
    m_properties[unsigned(Block_Types::Stone)].is_solid=true;
    m_properties[unsigned(Block_Types::Stone)].shape=Block_Shape::None;

}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties.at(unsigned(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

int main(){
    using B=Block_Types;
    {
        using Slot=Mob_Equipment_Slot;
        Mob_Equipment gear;
        Item_Stack boots{B::Iron_Boots,1,17};
        boots.custom_name="Дозор";boots.enchant_protection=2;
        Item_Stack block{B::Stone,1};
        assert(!gear.equip_armor_from(block)&&block.count==1);
        assert(gear.equip_armor_from(boots)&&boots.is_empty());
        Item_Stack other{B::Iron_Boots,1};
        assert(!gear.equip_armor_from(other)&&other.count==1);
        Wild_Mob_Save::Record r;
        r.group=Wild_Mob_Save::Group::Hostile;r.hp=14;r.position={12,65,4};r.custom_name="Сторож";
        Wild_Mob_Save::capture_equipment(r,gear);
        assert(Wild_Mob_Save::valid(r)&&!r.equipment_extra.empty());
        std::stringstream file;file<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(file,r);
        Wild_Mob_Save::Store records;records.load(file,Wild_Mob_Save::valid_equipment);
        assert(records.count()==1);
        records.each([&](const auto& row){
            Mob_Equipment restored;assert(Wild_Mob_Save::restore_equipment(row,restored));
            const auto& saved=restored.get(Slot::Boots);
            assert(saved.type==B::Iron_Boots&&saved.damage==17&&saved.enchant_protection==2&&
                   saved.custom_name=="Дозор"&&row.custom_name=="Сторож"&&restored.recoverable_armor==8);
        });
        // Special-only armor used to be omitted with no damage, name, or
        // original scalar enchant. Registered ranks alone now persist.
        Mob_Equipment rank_only;
        Item_Stack frost{B::Iron_Boots,1};frost.enchant_frost_step=2;
        assert(rank_only.equip_armor_from(frost));
        auto enchant_only=r;
        Wild_Mob_Save::capture_equipment(enchant_only,rank_only);
        Mob_Equipment rank_restored;
        assert(!enchant_only.equipment_extra.empty()&&Wild_Mob_Save::restore_equipment(enchant_only,rank_restored));
        assert(rank_restored.get(Slot::Boots).enchant_frost_step==2);
        auto malformed=r;malformed.equipment_extra.pop_back();
        assert(!Wild_Mob_Save::valid_equipment(malformed));
        malformed=r;malformed.equip[std::size_t(Slot::Boots)]=unsigned(B::Iron_Helmet);
        assert(!Wild_Mob_Save::valid_equipment(malformed));
        malformed=r;malformed.recoverable_armor=2;
        assert(!Wild_Mob_Save::valid(malformed));
        malformed=r;malformed.equipment_extra.clear();
        malformed.equip[std::size_t(Slot::Boots)]=unsigned(B::Iron_Helmet);
        assert(!Wild_Mob_Save::valid_equipment(malformed));
        unsigned recovered_count=0;
        gear.for_each_recoverable_armor([&](const auto& item){assert(item.count==1&&item.damage==17);++recovered_count;});
        assert(recovered_count==1);
        // Old saves are inputs in their original wire formats. Do not make
        // them by trimming a row from the current writer: v7, v8, and v9
        // introduced different suffix fields in addition to the optional name.
        static_assert(unsigned(B::Iron_Boots)==105);
        constexpr std::string_view v6_row=
            "3 0 0 12 65 4 14 0 "       // group/kind/tier, position, hp/yaw
            "0 0 0 0 0 0 1 0 360 "    // breeding, pet, wool, egg timer
            "0 0 0 \"\" 0 "              // food/parents, effects, trusted
            "0 0 0 0 0 105 "           // equipment IDs, boots last
            "0 0 0 0 0";               // leash
        struct Legacy {
            const char* header;
            const char* suffix;
            const char* name;
            unsigned recoverable;
        };
        constexpr Legacy legacy[]{
            {"OC_WILD_6","",                      "",      0},
            {"OC_WILD_6"," \"Старый\"",          "Старый",  0},
            {"OC_WILD_7"," - \"Дозорный\"",       "Дозорный",0},
            {"OC_WILD_8"," 8 - \"Часовой\"",      "Часовой", 8},
        };
        for(const auto& sample:legacy){
            std::stringstream old;
            old<<sample.header<<'\n'<<v6_row<<sample.suffix<<'\n';
            records.load(old,Wild_Mob_Save::valid_equipment);
            assert(records.count()==1);
            records.each([&](const auto& row){
                Mob_Equipment restored;
                assert(Wild_Mob_Save::restore_equipment(row,restored));
                const auto& saved=restored.get(Slot::Boots);
                assert(saved.type==B::Iron_Boots&&saved.count==1&&saved.damage==0);
                assert(row.custom_name==sample.name&&row.skeleton_rest==0);
                assert(restored.recoverable_armor==sample.recoverable);
            });
        }
        // The current format must keep the posture and the full gear intact.
        auto skeleton=r;
        skeleton.kind=Wild_Mob_Save::skeleton_kind_id;
        skeleton.skeleton_rest=2;
        std::stringstream current;current<<Wild_Mob_Save::magic<<'\n';
        Wild_Mob_Save::write(current,skeleton);
        records.load(current,Wild_Mob_Save::valid_equipment);
        assert(records.count()==1);
        records.each([&](const auto& row){
            Mob_Equipment restored;
            assert(row.skeleton_rest==2&&row.custom_name==r.custom_name);
            assert(Wild_Mob_Save::restore_equipment(row,restored));
            assert(restored.get(Slot::Boots).damage==17&&restored.recoverable_armor==8);
        });
        // A row labeled v9 but missing its posture is not a valid modern save.
        std::stringstream wrong_version;
        wrong_version<<"OC_WILD_9\n"<<v6_row<<" 8 - \"Часовой\"\n";
        records.load(wrong_version,Wild_Mob_Save::valid_equipment);
        assert(records.count()==0);
    }
    Armor_Stands s;
    assert(s.place({0,65,0},Armor_Stands::facing_for({0,0,-1})));
    assert(!s.place({0,65,0},0)&&!s.place({0,66,0},0));
    assert(s.stands()[0].facing==2);
    for(unsigned i=0;i<4;++i){
        Item_Stack gear{B(unsigned(B::Iron_Helmet)+i),1,int(22+i)};
        gear.custom_name="Set";gear.enchant_protection=2;
        assert(!s.equip(0,(i+1)%4,gear));
        assert(s.equip(0,i,gear));
        assert(!s.equip(0,i,gear));
    }
    const auto trace=[&](float h){return s.aim({.5f,65.f+h,2.5f},{0,0,-1},4.f);};
    assert(trace(1.60f)->region==0&&trace(1.15f)->region==1&&trace(.6f)->region==2&&trace(.19f)->region==3);
    assert(!s.aim({3.5f,66.f,2.5f},{0,0,-1},4.f));
    assert(!s.take(0,3,[](const Item_Stack&){return false;}));
    assert(s.stands()[0].gear[3].damage==25);
    std::stringstream wire;s.write(wire);Armor_Stands copy;
    assert(copy.read(wire)&&copy.stands().size()==1);
    auto& item=copy.stands()[0].gear[0];
    assert(item.type==B::Iron_Helmet&&item.damage==22&&item.enchant_protection==2&&item.custom_name=="Set");
    std::stringstream invalid("OPTICRAFT_ARMOR_STANDS 1\n1\n0 65 0 2 000000 - - -\n");
    assert(!copy.read(invalid)&&copy.stands()[0].gear[0].custom_name=="Set");
    assert(copy.take(0,0,[](const Item_Stack& item){return item.damage==22;}));
    assert(copy.stands()[0].gear[0].is_empty());
    Item_Stack dispensed{B::Iron_Helmet,1,17};dispensed.custom_name="Copper";
    dispensed.enchant_protection=2;
    assert(!copy.equip_in_cell({1,65,0},dispensed)&&!copy.equip_in_cell({0,67,0},dispensed));
    assert(dispensed.damage==17&&dispensed.count==1);
    assert(copy.equip_in_cell({0,66,0},dispensed)&&dispensed.is_empty());
    assert(copy.stands()[0].gear[0].damage==17&&copy.stands()[0].gear[0].custom_name=="Copper");
    assert(copy.stands()[0].gear[0].enchant_protection==2);
    Item_Stack spare{B::Iron_Helmet,1};
    assert(!copy.equip_in_cell({0,65,0},spare)&&spare.count==1);
    assert(copy.erase(0)&&copy.stands().empty());

    using Placement=Armor_Stands::Placement;
    const glm::ivec3 p{4,65,7};
    B head=B::Air,feet=B::Air,floor=B::Stone;
    bool loaded=true,player_present=false;
    auto read=[&](glm::ivec3 q)->std::optional<B>{
        if(q.y==p.y+1)return loaded?std::optional(head):std::nullopt;
        return q.y==p.y ? feet:floor;
    };
    auto body=[&](glm::ivec3 q){return player_present&&q.y==p.y+1;};
    assert(copy.check_placement(p,read,body)==Placement::Ready);
    head=B::Stone;
    assert(copy.check_placement(p,read,body)==Placement::Blocked);
    head=B::Air;floor=B::Air;
    assert(copy.check_placement(p,read,body)==Placement::Blocked);
    floor=B::Stone;feet=B::Water;
    assert(copy.check_placement(p,read,body)==Placement::Blocked);
    feet=B::Air;loaded=false;
    assert(copy.check_placement(p,read,body)==Placement::Waiting);
    loaded=true;player_present=true;
    assert(copy.check_placement(p,read,body)==Placement::Blocked);
    player_present=false;
    assert(copy.check_placement(p,read,body)==Placement::Ready);
    assert(copy.place(p,Armor_Stands::outlet_facing(9))&&copy.stands()[0].facing==1);
    assert(copy.check_placement(p,read,body)==Placement::Blocked);
    assert(Armor_Stands::outlet_facing(5)==0);
}
