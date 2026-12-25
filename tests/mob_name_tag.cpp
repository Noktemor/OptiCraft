#include "mobs/Owned_Animal_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Carrier_Save.h"
#include "world/structures/Dungeon_Loot.h"
#include <cassert>

// Registry functions are only reached by metadata checks in generic item codecs.
Block_Registry::Block_Registry() = default;
Block_Registry& Block_Registry::get_instance(){static Block_Registry instance;return instance;}
const Block_Properties& Block_Registry::get_properties(Block_Types) const {static const Block_Properties p{};return p;}
bool Block_Registry::is_reserved(Block_ID) const {return false;}

int main() {
    using B=Block_Types;
    const std::string title="Рыжик 7";
    Item_Stack item{B::Mob_Name_Tag,1};
    std::string name;
    int spent=0;
    auto pay=[&](auto edit) { if (!edit())return false; ++spent;return true; };
    assert(!Mob_Name_Tag::apply(&name,item,pay));
    item.custom_name=" unsupported trailing space ";
    assert(!Mob_Name_Tag::apply(&name,item,pay));
    item.custom_name=title;
    assert(max_stack_for(B::Mob_Name_Tag)==1);
    assert(!Mob_Name_Tag::apply(nullptr,item,pay));
    assert(!Mob_Name_Tag::apply(&name,item,[](auto){return false;}));
    assert(name.empty()&&spent==0);
    assert(Mob_Name_Tag::apply(&name,item,pay)&&name==title&&spent==1);
    assert(!Mob_Name_Tag::apply(&name,item,pay)&&spent==1);
    item.custom_name="Echo";
    assert(Mob_Name_Tag::apply(&name,item,pay)&&name=="Echo"&&spent==2);

    // Wild autosave and asleep/wake use the same current record.
    Wild_Mob_Save::Record wild; wild.group=Wild_Mob_Save::Group::Passive;
    wild.hp=6;wild.position={-3,65,9};wild.custom_name=title;
    Wild_Mob_Save::Store asleep;
    asleep.add(wild);
    std::stringstream file;file<<Wild_Mob_Save::magic<<'\n';asleep.save(file);
    Wild_Mob_Save::Store loaded;loaded.load(file);
    assert(loaded.wake(wild.position,2,1,[&](const auto& row){return row.custom_name==title&&row.position==wild.position;})==1);
    assert(loaded.count()==0);
    wild.kind=1;wild.fleece_color=14;wild.wool=false;wild.wool_timer=80;
    assert(Wild_Mob_Save::valid(wild));
    assert(Sheep_Fleece::wool(14)==B(262)&&Sheep_Fleece::dye_color(B(461))==14);
    std::stringstream dyed;dyed<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(dyed,wild);
    loaded.load(dyed);
    assert(loaded.has_colored_fleece()&&loaded.count()==1);
    loaded.each([&](auto& r){assert(r.fleece_color==14&&!r.wool&&r.custom_name==title);});
    std::stringstream white;white<<Wild_Mob_Save::v9_magic<<'\n';Wild_Mob_Save::write(white,wild,9);
    loaded.load(white);assert(!loaded.has_colored_fleece()&&loaded.count()==1);
    wild.kind=2;assert(!Wild_Mob_Save::valid(wild));
    wild.kind=1;wild.fleece_color=16;assert(!Wild_Mob_Save::valid(wild));

    std::stringstream old;old<<Wild_Mob_Save::v4_magic<<'\n'
        <<"1 0 0 -3 65 9 6 0 0 0 0 0 0 0 1 0 360 0 0 0 \"\" 0 0 0 0 0 0 0\n";
    loaded.load(old);assert(loaded.count()==1);
    loaded.each([](const auto& row){assert(row.custom_name.empty());});

    for(auto kind:{Aquatic::Kind::Dog,Aquatic::Kind::Wolf})for(unsigned color=0;color<16;++color){
        Pet_Save::Record pet;pet.kind=kind;pet.health=8;pet.position={1,65,1};pet.collar=uint8_t(color);
        std::stringstream stream;Pet_Save::write(stream,pet);assert(bool(stream));
        Pet_Save::Record back;assert(Pet_Save::read(stream,back)&&back.kind==kind&&back.collar==color);
        assert(Pet_Collar::dye(B(447+color))==int(color));
    }
    {Pet_Save::Record pet;pet.kind=Aquatic::Kind::Cat;pet.health=8;pet.position={1,65,1};pet.collar=1;
     std::stringstream stream;Pet_Save::write(stream,pet);assert(!stream);
     pet.kind=Aquatic::Kind::Wolf;pet.collar=255;std::stringstream invalid;Pet_Save::write(invalid,pet);assert(!invalid);}
    std::stringstream pets; pets<<Pet_Save::magic<<'\n';
    Pet_Save::Record cat;cat.position={0,65,1};cat.health=8;cat.custom_name=title;cat.state.sitting=true;
    Pet_Save::write(pets,cat);
    Horse_Save::Record horse;horse.position={4,64,2};horse.hp=12;horse.custom_name="Copper";Horse_Save::write(pets,horse);
    pets<<"6 20 64 20 6 0 0 0 0\n"; // legacy untagged cat without effects
    pets<<"6 20 64 20 6 0 0 0 0 \"\" \"bad name \"\n"; // malformed row skipped
    int cats=0,horses=0;
    assert(Owned_Animal_Save::read_all(pets,[&](const auto& r){
        assert(r.custom_name==(cats==0?title:""));++cats;
    },[&](const auto& r){assert(r.custom_name=="Copper");++horses;}));
    assert(cats==2&&horses==1);

    std::stringstream carrier;Carrier_Save::write(carrier,{1,62,1},5,nullptr,{},title);
    Carrier_Save::Record jelly;
    assert(Carrier_Save::read(carrier,jelly,1024)&&jelly.custom_name==title);
    std::stringstream carrier_old("1 62 1 5 0\n");
    assert(Carrier_Save::read(carrier_old,jelly,1024)&&jelly.custom_name.empty());

    constexpr auto slots=Block_Entity_Slots::chest;
    int tags=0,both=0;
    for(int x=-256;x<256;++x){
        Block_Entity e;e.type=Block_Entity_Type::Chest;e.slots.resize(slots);
        Dungeon_Loot::fill(e,19,x,64,9);
        int count=0,tag=0,disc=0,beet=0,barding=0;
        for(const auto& st:e.slots) if(!st.is_empty()){
            if(st.type==B::Mob_Name_Tag){++tag;assert(st.count==1);}
            else if(st.type==B::Dawn_Disc||st.type==B::Rift_Disc||st.type==B::Cinder_Disc)++disc;
            else if(st.type==B::Beetroot_Seeds){++beet;assert(st.count>=2&&st.count<=4);}
            else if(Horse_Barding::is(st.type)){++barding;assert(st.count==1);}
            else ++count;
        }
        assert(tag<=1&&disc<=1&&beet<=1&&barding<=1&&count>=3&&count<=7);
        tags+=tag;both+=tag&&disc;
    }
    assert(tags>75&&tags<180&&both>0);
}
