#include "world/storage/Coffer_Payload.h"
#include "world/blocks/Block_Entity_Store.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Carrier_Save.h"
#include <array>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
using B=Block_Types;
constexpr B helmet=B::Iron_Helmet;
Block_Registry::Block_Registry(){
    m_properties.resize(1250);
    for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="Known "+std::to_string(i);
    auto& h=m_properties[static_cast<unsigned>(helmet)];
    h.armor_slot=Armor_Slot::Head;h.max_durability=100;
    auto& boots=m_properties[static_cast<unsigned>(B::Iron_Boots)];
    boots.armor_slot=Armor_Slot::Feet;boots.max_durability=100;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return get_properties(static_cast<Block_ID>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID id)const{return m_properties.at(id<m_properties.size()?id:0);}
Block_ID Block_Registry::get_block_id(const std::string& name)const{
    for(size_t i=1;i<m_properties.size();++i)if(m_properties[i].name==name)return static_cast<Block_ID>(i);
    return 0;
}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
static bool same(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}

int main(int argc,char** argv){
    assert(argc==2);
    Item_Stack old{helmet,1};old.damage=7;old.enchant_durability=2;old.enchant_protection=3;old.custom_name="Worn";
    auto plain=old;plain.enchant_durability=plain.enchant_protection=0;
    auto legacy=World_Transaction::item_bytes(plain);
    assert(legacy&&(*legacy)[0]==1);
    (*legacy)[8]=2;(*legacy)[12]=3; // actual positional stage112 row
    const auto prior_old=World_Transaction::item_state(*legacy);
    assert(prior_old&&same(*prior_old,old));

    Item_Stack helm=old, book{B::Enchanted_Book,1};
    book.enchant_silk_touch=1;
    for(int level=1;level<=3;++level){
        helm.enchant_deep_breath=book.enchant_deep_breath=level;
        const auto h=World_Transaction::item_bytes(helm), b=World_Transaction::item_bytes(book);
        assert(h&&b&&(*h)[0]==103&&(*b)[0]==103);
        auto prior=*legacy;
        prior[0]=char(4+level);
        const auto prior_helmet=World_Transaction::item_state(prior);
        assert(prior_helmet&&same(*prior_helmet,helm));
        const auto read_h=World_Transaction::item_state(*h), read_b=World_Transaction::item_state(*b);
        assert(read_h&&read_b&&same(*read_h,helm)&&same(*read_b,book));
    }
    assert(!same(old,helm)&&Item_Stack_Transfer::unnamed(helm,1).enchant_deep_breath==3);
    auto invalid=helm;
    invalid.enchant_deep_breath=4;assert(!World_Transaction::item_bytes(invalid));
    invalid=helm;invalid.count=2;assert(!World_Transaction::item_bytes(invalid));
    invalid=helm;invalid.type=B::Iron_Boots;assert(!World_Transaction::item_bytes(invalid));
    invalid=helm;invalid.enchant_silk_touch=1;assert(!World_Transaction::item_bytes(invalid));
    invalid=book;invalid.enchant_fortune=1;assert(!World_Transaction::item_bytes(invalid));
    auto bad=*legacy;bad[0]=11;assert(!World_Transaction::item_state(bad));

    const std::string id=std::to_string(static_cast<unsigned>(helmet));
    const std::string bk=std::to_string(static_cast<unsigned>(B::Enchanted_Book));
    Inventory inv, restored, restored_binary;
    inv.set_mode(Game_Mode::Survival);restored.set_mode(Game_Mode::Survival);
    inv.deserialize("sel 0\nh 0 "+id+" 1\nhd 0 7\nhe 0 2\nench h 0 0 0 0 3 0 0\nname h 0 \"Worn\"\nbreath h 0 3\nbreath h 0 4\n"
                    "a 0 "+id+"\nbreath a 0 2\n"
                    "ui_return 6 "+bk+" 1 0 0 0 0 0 0 0 0 \"\" silk breath 3\n");
    assert(same(inv.get_selected_stack(),helm)&&same(inv.offhand(),book)&&inv.get_armor_slot(0).enchant_deep_breath==2);
    restored.deserialize(inv.serialize());
    assert(same(restored.get_selected_stack(),helm)&&same(restored.offhand(),book)&&restored.get_armor_slot(0).enchant_deep_breath==2);
    const auto bag=World_Transaction::Inventory_Codec::capture(inv);
    assert(bag&&World_Transaction::Inventory_Codec::restore(restored_binary,*bag));
    assert(same(restored_binary.get_selected_stack(),helm)&&same(restored_binary.offhand(),book)&&restored_binary.get_armor_slot(0).enchant_deep_breath==2);
    Inventory malformed;
    malformed.deserialize("ui_return 6 "+bk+" 1 0 0 0 0 0 0 0 0 \"\" silk breath 30\n");
    assert(malformed.offhand().is_empty());

    std::array<Item_Stack,Coffer_Payload::slots> contents{},unpacked{};
    contents[0]=helm;contents[26]=book;
    Item_Stack coffer;
    assert(Coffer_Payload::pack(contents,coffer));
    const auto signed_wire=World_Transaction::item_bytes(coffer);
    const auto coffer_roundtrip=World_Transaction::item_state(*signed_wire);
    assert(coffer_roundtrip&&Coffer_Payload::unpack(*coffer_roundtrip,unpacked)&&same(unpacked.front(),helm)&&same(unpacked.back(),book));

    Dropped_Item dh,db,legacy_drop,temp;
    dh.stack=helm;db.stack=book;legacy_drop.stack=old;
    std::stringstream stream;
    assert(Dropped_Item_Codec::write(stream,dh)&&Dropped_Item_Codec::write(stream,db)&&Dropped_Item_Codec::write(stream,legacy_drop));
    assert(Dropped_Item_Codec::read(stream,temp)&&Dropped_Item_Codec::equal(dh,temp));
    assert(Dropped_Item_Codec::read(stream,temp)&&Dropped_Item_Codec::equal(db,temp));
    assert(Dropped_Item_Codec::read(stream,temp)&&Dropped_Item_Codec::equal(legacy_drop,temp));
    auto malformed_text=stream.str();
    auto first_end=malformed_text.find('\n');assert(first_end!=std::string::npos);
    const auto last_field=malformed_text.rfind(' ',first_end);
    assert(last_field!=std::string::npos&&last_field+1<first_end);
    malformed_text.erase(last_field+1,first_end-last_field-1);
    std::stringstream corrupted(malformed_text);
    assert(!Dropped_Item_Codec::read(corrupted,temp));
    assert(Dropped_Item_Codec::read(corrupted,temp)&&Dropped_Item_Codec::equal(db,temp)); // next row untouched

    auto cargo=Block_Entity::make(Block_Entity_Type::Chest);
    cargo.slots[0]=helm;cargo.slots[1]=book;cargo.slots[2]=old;
    std::stringstream carrier;
    Carrier_Save::write(carrier,{0,65,0},4.f,&cargo);
    Carrier_Save::Record record;
    assert(Carrier_Save::read(carrier,record,1250)&&same(record.cargo.slots[0],helm)&&same(record.cargo.slots[1],book)&&same(record.cargo.slots[2],old));

    const std::filesystem::path chest_path=argv[1];
    Block_Entity_Map stored,reloaded;
    stored.emplace(glm::ivec3{1,2,3},cargo);
    assert(Block_Entity_Store::save(chest_path,stored)&&Block_Entity_Store::load(chest_path,reloaded));
    assert(reloaded.size()==1&&same(reloaded.begin()->second.slots[0],helm)&&same(reloaded.begin()->second.slots[1],book)&&same(reloaded.begin()->second.slots[2],old));
    Player_Book::Contents draft{"",{"Привет!\nСтрока", "", "Final page."}};
    auto draft_wire=Player_Book::encode(draft);assert(draft_wire&&Player_Book::decode(*draft_wire)->pages==draft.pages);
    Item_Stack diary{k_draft_book,1};diary.book=std::make_shared<const std::string>(*draft_wire);
    assert(valid_book_payload(diary)&&!same(diary,{k_draft_book,1}));
    std::string book_title;for(int j=0;j<36;++j)book_title+="Я";
    Player_Book::Contents full{book_title,std::vector<std::string>(Player_Book::max_pages,std::string(Player_Book::max_page_bytes,'Q'))};
    auto encoded=Player_Book::encode(full);assert(encoded&&encoded->size()==Player_Book::max_bytes&&Player_Book::title(*encoded)==book_title);
    auto bad_book=full;bad_book.pages[0]+='x';assert(!Player_Book::encode(bad_book));
    bad_book=full;bad_book.pages[0]="\xc0\xaf";assert(!Player_Book::encode(bad_book));
    bad_book=full;bad_book.title="   ";assert(!Player_Book::encode(bad_book));
    Item_Stack signed_item{k_signed_book,1};signed_item.book=std::make_shared<const std::string>(*encoded);
    assert(valid_book_payload(signed_item)&&!valid_book_payload({k_signed_book,1}));
    assert(max_stack_for(k_signed_book)==1&&max_stack_for(k_draft_book)==1);
    auto fake=diary;fake.type=k_signed_book;assert(!World_Transaction::item_bytes(fake));
    contents.fill(signed_item);Item_Stack book_coffer;assert(Coffer_Payload::pack(contents,book_coffer));
    auto full_coffer=World_Transaction::item_bytes(book_coffer);assert(full_coffer&&full_coffer->size()>64000);
    auto restored_coffer=World_Transaction::item_state(*full_coffer);
    assert(restored_coffer&&Coffer_Payload::unpack(*restored_coffer,unpacked)&&same(unpacked[26],signed_item));
    Inventory i_book,i_reload;
    i_book.set_mode(Game_Mode::Survival);i_reload.set_mode(Game_Mode::Survival);
    *i_book.get_panel_slot_mutable(0)=diary;*i_book.get_panel_slot_mutable(1)=book_coffer;
    *i_book.get_panel_slot_mutable(27)=signed_item;i_book.set_carried_stack(signed_item);
    i_reload.deserialize(i_book.serialize());
    assert(same(i_reload.get_panel_slot(0),diary)&&same(i_reload.get_panel_slot(1),book_coffer));
    assert(same(i_reload.get_selected_stack(),signed_item)&&same(i_reload.get_carried_stack(),signed_item));
    auto book_inv=World_Transaction::Inventory_Codec::capture(i_book);
    assert(book_inv&&World_Transaction::Inventory_Codec::restore(i_reload,*book_inv));
    assert(same(i_reload.get_selected_stack(),signed_item));
    Dropped_Item dbk;dbk.stack=signed_item;std::stringstream book_stream;
    assert(Dropped_Item_Codec::write(book_stream,dbk)&&Dropped_Item_Codec::write(book_stream,legacy_drop));
    assert(Dropped_Item_Codec::read(book_stream,temp)&&Dropped_Item_Codec::equal(dbk,temp));
    assert(Dropped_Item_Codec::read(book_stream,temp)&&Dropped_Item_Codec::equal(legacy_drop,temp));
    cargo.slots[0]=diary;cargo.slots[1]=signed_item;cargo.slots[2]=book_coffer;
    std::stringstream carrier_books;Carrier_Save::write(carrier_books,{0,65,0},4.f,&cargo);
    assert(Carrier_Save::read(carrier_books,record,1250)&&same(record.cargo.slots[0],diary)&&same(record.cargo.slots[1],signed_item)&&same(record.cargo.slots[2],book_coffer));
    stored.begin()->second=cargo;reloaded.clear();
    assert(Block_Entity_Store::save(chest_path,stored)&&Block_Entity_Store::load(chest_path,reloaded));
    assert(same(reloaded.begin()->second.slots[0],diary)&&same(reloaded.begin()->second.slots[1],signed_item)&&same(reloaded.begin()->second.slots[2],book_coffer));
    Item_Stack frost{B::Iron_Boots,1};
    auto triple=book; // Silk Touch I + Deep Breath III.
    for(int l=1;l<=2;++l){
        frost.enchant_frost_step=triple.enchant_frost_step=l;
        for(const auto& st:{frost,triple}){
            assert(valid_frost_step(st));
            auto wire=World_Transaction::item_bytes(st);assert(wire&&(*wire)[0]==103);
            const auto back=World_Transaction::item_state(*wire);assert(back&&same(st,*back));
        }
    }
    auto illegal=frost;illegal.type=helmet;
    assert(!valid_frost_step(illegal)&&!World_Transaction::item_bytes(illegal));
    illegal=frost;illegal.enchant_frost_step=3;
    assert(!valid_frost_step(illegal)&&!World_Transaction::item_bytes(illegal));
    illegal=signed_item;illegal.enchant_frost_step=1;
    assert(!World_Transaction::item_bytes(illegal));
    Inventory i_frost,i_frost_copy;i_frost.set_mode(Game_Mode::Survival);i_frost_copy.set_mode(Game_Mode::Survival);
    i_frost.deserialize("a 3 "+std::to_string(static_cast<unsigned>(B::Iron_Boots))+"\nfrost a 3 2\n");
    assert(i_frost.equipped_frost_step()==2);
    i_frost.set_carried_stack(triple);
    i_frost_copy.deserialize(i_frost.serialize());
    assert(i_frost_copy.equipped_frost_step()==2&&same(i_frost_copy.get_carried_stack(),triple));
    const auto frost_inv=World_Transaction::Inventory_Codec::capture(i_frost);
    assert(frost_inv&&World_Transaction::Inventory_Codec::restore(i_frost_copy,*frost_inv)&&i_frost_copy.equipped_frost_step()==2);
    Dropped_Item drop_frost;drop_frost.stack=triple;std::stringstream drop_frost_s;
    assert(Dropped_Item_Codec::write(drop_frost_s,drop_frost)&&Dropped_Item_Codec::write(drop_frost_s,dbk));
    assert(Dropped_Item_Codec::read(drop_frost_s,temp)&&Dropped_Item_Codec::equal(drop_frost,temp));
    assert(Dropped_Item_Codec::read(drop_frost_s,temp)&&Dropped_Item_Codec::equal(dbk,temp));
    cargo.slots[0]=frost;cargo.slots[1]=triple;
    std::stringstream carrier_frost;Carrier_Save::write(carrier_frost,{0,65,0},4.f,&cargo);
    assert(Carrier_Save::read(carrier_frost,record,1250)&&same(record.cargo.slots[0],frost)&&same(record.cargo.slots[1],triple));
    stored.begin()->second=cargo;reloaded.clear();
    assert(Block_Entity_Store::save(chest_path,stored)&&Block_Entity_Store::load(chest_path,reloaded));
    assert(same(reloaded.begin()->second.slots[0],frost)&&same(reloaded.begin()->second.slots[1],triple));
    auto four=triple;four.enchant_mending=1;
    Item_Stack mend=frost;mend.enchant_mending=1;mend.damage=99;
    assert(valid_mending(four)&&valid_mending(mend));
    for(const auto& v:{four,mend}){
        auto w=World_Transaction::item_bytes(v);
        assert(w&&(*w)[0]==103);
        auto round=World_Transaction::item_state(*w);assert(round&&same(*round,v));
        (*w)[0]=102;assert(!World_Transaction::item_state(*w));
    }
    auto invalid_mend=mend;invalid_mend.damage=100;
    assert(!valid_mending(invalid_mend)&&!World_Transaction::item_bytes(invalid_mend));
    invalid_mend=mend;invalid_mend.count=2;assert(!valid_mending(invalid_mend));
    invalid_mend=mend;invalid_mend.enchant_mending=2;assert(!valid_mending(invalid_mend));
    invalid_mend=four;invalid_mend.type=B::Stone;
    assert(!valid_mending(invalid_mend)&&!World_Transaction::item_bytes(invalid_mend));
    Item_Stack written=signed_item;written.enchant_mending=1;assert(!World_Transaction::item_bytes(written));
    Inventory i_mend,i_mend_copy;i_mend.set_mode(Game_Mode::Survival);i_mend_copy.set_mode(Game_Mode::Survival);
    i_mend.set_carried_stack(four);
    *i_mend.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)=mend;
    *i_mend.get_panel_slot_mutable(0)=four;
    i_mend_copy.deserialize(i_mend.serialize());assert(same(i_mend_copy.get_carried_stack(),four));
    assert(same(i_mend_copy.get_selected_stack(),mend)&&same(i_mend_copy.get_panel_slot(0),four));
    const auto mend_inv=World_Transaction::Inventory_Codec::capture(i_mend);
    assert(mend_inv&&World_Transaction::Inventory_Codec::restore(i_mend_copy,*mend_inv)&&same(i_mend_copy.get_carried_stack(),four));
    auto missing=std::stringstream{" mend \n123"};
    auto same_four=four;same_four.enchant_mending=0;
    assert(!Silk_Text::read_suffix(missing,same_four)&&missing.peek()=='\n');
    Dropped_Item drop_mend;drop_mend.stack=four;std::stringstream ds;
    assert(Dropped_Item_Codec::write(ds,drop_mend)&&Dropped_Item_Codec::write(ds,dbk));
    assert(Dropped_Item_Codec::read(ds,temp)&&Dropped_Item_Codec::equal(drop_mend,temp));
    assert(Dropped_Item_Codec::read(ds,temp)&&Dropped_Item_Codec::equal(dbk,temp));
    cargo.slots[0]=four;cargo.slots[1]=mend;
    std::stringstream cs;Carrier_Save::write(cs,{0,65,0},4.f,&cargo);
    assert(Carrier_Save::read(cs,record,1250)&&same(record.cargo.slots[0],four)&&same(record.cargo.slots[1],mend));
    stored.begin()->second=cargo;reloaded.clear();
    assert(Block_Entity_Store::save(chest_path,stored)&&Block_Entity_Store::load(chest_path,reloaded));
    assert(same(reloaded.begin()->second.slots[0],four)&&same(reloaded.begin()->second.slots[1],mend));
    std::cout<<"PASS: Spark Repair with four enchantments, malformed levels/type/damage and legacy codecs\n";
    std::cout<<"PASS: Frost Step I/II, three-enchant book, malformed metadata, inventory, chest, drop and carrier.\n";
    std::cout<<"PASS: player-book persistence and limits\n";
    std::cout<<"PASS: Deep Breath I-III and legacy bytes, exact stack transfer, inventory, coffer, chest JSON, drop and carrier persistence.\n";
}
