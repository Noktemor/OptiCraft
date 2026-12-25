#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "core/game/Hud_Item_Slot.h"
#include "world/blocks/Container_Session.h"
#include "world/crafting/Document_Copy.h"
#include "world/storage/Inventory_Codec.h"
#include <cassert>
#include <iostream>
using B=Block_Types;
Item_Stack book(Player_Book::Contents c,bool written=true){
    auto raw=Player_Book::encode(c);assert(raw);
    Item_Stack s{written?k_signed_book:k_draft_book,1};
    s.book=std::make_shared<const std::string>(*raw);return s;
}
void put(Inventory& inv,size_t slot,const Item_Stack& item){
    assert(inv.get_carried_stack().is_empty());
    *inv.get_panel_slot_mutable(0)=item;inv.click_panel_slot(0);inv.click_craft_slot(slot);
    assert(inv.get_carried_stack().is_empty());
}
bool same_content(const Item_Stack& a,const Item_Stack& b,int gen){
    return b.type==k_signed_book&&b.count==1&&b.book&&a.book&&
           Player_Book::generation(*b.book)==gen&&a.book->substr(1)==b.book->substr(1)&&
           World_Transaction::item_codec_detail::valid(b);
}
int main(){
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto original=book({"Полевой журнал",{"Первая страница","","Путь домой\nГора"}});
    const auto blank=Item_Stack{k_draft_book,1};
    const auto empty_saved=book({"",{"",""}},false);
    const auto note=book({"",{"This draft belongs to the player"}},false);
    assert(Player_Book::generation(*original.book)==0);
    const auto first=book({"Полевой журнал",{"Первая страница","","Путь домой\nГора"},1});
    const auto second=book({"Полевой журнал",{"Первая страница","","Путь домой\nГора"},2});
    assert(same_content(original,first,1)&&same_content(original,second,2));
    for(auto* source:{&original,&first}){
        const int gen=Player_Book::generation(*source->book)+1;
        for(size_t a=0;a<4;++a)for(size_t b=0;b<4;++b)if(a!=b){
            Inventory inv;inv.set_mode(Game_Mode::Survival);put(inv,a,*source);put(inv,b,blank);
            assert(same_content(original,inv.peek_craft_output(),gen));
            inv.click_craft_output();assert(same_content(original,inv.get_carried_stack(),gen));
            assert(inv.get_craft_slot(b).is_empty()&&same_book_payload(inv.get_craft_slot(a),*source));
        }
        for(size_t a=0;a<9;++a)for(size_t b=0;b<9;++b)if(a!=b){
            Inventory inv;inv.set_mode(Game_Mode::Survival);
            auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
            Container_Session craft;craft.open(table);table.slots[a]=*source;table.slots[b]=empty_saved;
            assert(same_content(original,craft.peek_crafting_output(),gen));
            craft.click_slot(craft.get_output_slot_index(),inv);
            assert(same_content(original,craft.get_carried(),gen));
            assert(table.slots[b].is_empty()&&same_book_payload(table.slots[a],*source));
        }
    }
    // Multiple outputs consume only a blank per successful insertion.
    Inventory full;full.set_mode(Game_Mode::Survival);
    auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
    Container_Session craft;craft.open(table);table.slots[0]=original;table.slots[3]=blank;table.slots[8]=blank;
    for(size_t i=0;i<full.get_panel_slot_count();++i)*full.get_panel_slot_mutable(i)={B::Stone,64};
    craft.quick_move(craft.get_output_slot_index(),full);
    assert(table.slots[3].type==k_draft_book&&table.slots[8].type==k_draft_book);
    *full.get_panel_slot_mutable(1)={};
    craft.quick_move(craft.get_output_slot_index(),full);
    assert(table.slots[3].is_empty()&&table.slots[8].type==k_draft_book&&same_book_payload(table.slots[0],original));
    assert(same_content(original,full.get_panel_slot(1),1));
    Inventory reopened;reopened.deserialize(full.serialize());
    assert(same_content(original,reopened.get_panel_slot(1),1));
    // Written drafts, mixed documents, and copies of copies stop without debit.
    for(auto denied:{note,second}){
        table.slots[0]=denied.type==k_signed_book?denied:original;
        table.slots[8]=denied.type==k_draft_book?denied:blank;
        assert(craft.peek_crafting_output().is_empty());
        craft.quick_move(craft.get_output_slot_index(),full);
        assert(!table.slots[8].is_empty());
    }
    auto invalid=*second.book;invalid[0]=char(static_cast<unsigned char>(invalid[0])+16u);
    assert(!Player_Book::valid(invalid,true)&&!Player_Book::decode(invalid));
    assert(!Player_Book::copy(*second.book));
    assert(Player_Book::title(*first.book)==Player_Book::title(*original.book));
    for(auto lang:{"ru","en"}){
        assert(Localization::get().set_language(lang));
        auto a=make_hud_slot(first),b=make_hud_slot(second),c=make_hud_slot(original);
        assert(a.name!=b.name&&a.name!=c.name&&b.name!=c.name);
    }
    std::cout<<"PASS 168 actual crafts, both generations, full destination, written draft, immutable text, save/reload and localised copy labels.\n";
}
