// Production offer, purchase and Inventory, with a minimal item registry.
#include "world/enchanting/Enchanting.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <cassert>
#include <cstdint>
using B=Block_Types;
using S=Shelf_Circle::Snapshot;

Block_Registry::Block_Registry(){
    m_properties.resize(1280);
    m_properties[unsigned(B::Book)].name="Book";
    m_properties[unsigned(B::Enchanted_Book)].name="Enchanted Book";
    m_properties[unsigned(B::Lapis_Lazuli)].name="Lapis Lazuli";
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(unsigned(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

int main(){
    using namespace Enchanting;
    auto same=[](const Item_Stack& a,const Item_Stack& b){
        return a.count==b.count&&Item_Stack_Transfer::same(a,b);
    };
    struct State { S shown, current; bool same_offer; };
    for(int tier=1;tier<=4;++tier)for(const State state:{
        State{{1},{2},true},State{{0x7fff},{0xffff},true},State{{0},{0x1f},false},State{{0},{1},true}}){
        Inventory payer;
        payer.set_mode(Game_Mode::Survival);
        payer.add_xp(Inventory::xp_required_for_level(60));
        Item_Stack book{B::Book,1},lapis{B::Lapis_Lazuli,3};
        book.custom_name="Prepared book";
        const auto old=book,old_lapis=lapis;
        const auto player=payer.serialize();
        constexpr std::uint32_t initial=0x8fed23a1;
        auto seed=initial;
        const auto offer=offers(book,tier,seed,state.shown)[1];
        assert((offer==offers(book,tier,seed,state.current)[1])==state.same_offer);
        assert(!purchase(book,lapis,payer,tier,seed,1,initial,offer,state.shown,state.current));
        assert(seed==initial&&same(book,old)&&same(lapis,old_lapis)&&payer.serialize()==player);
        const auto accepted=purchase(book,lapis,payer,tier,seed,1,initial,offer,state.shown,state.shown);
        assert(accepted==offer&&book.type==B::Enchanted_Book&&book.custom_name==old.custom_name);
        assert(lapis.count==1&&payer.xp_level()==58);
        assert(!purchase(book,lapis,payer,tier,seed,1,initial,offer,state.shown,state.shown));
        assert(lapis.count==1&&payer.xp_level()==58);
    }
}
