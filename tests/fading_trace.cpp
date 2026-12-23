#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Anvil.h"
#include "world/enchanting/Fading_Trace.h"
#include "world/blocks/Container_Session.h"
#include "world/structures/Temple_Loot.h"
#include "world/crafting/Recipe.h"
#include "world/crafting/Smelting.h"
#include "world/storage/Inventory_Codec.h"
#include <cassert>
#include <iostream>
#include <new>
#include <vector>

using B=Block_Types;
using K=Enchanting::Kind;
constexpr K oath=K::Stone_Oath, fade=K::Fading_Trace;
constexpr std::array gear{B::Iron_Helmet,B::Iron_Chestplate,B::Iron_Leggings,B::Iron_Boots};
Block_Registry::Block_Registry(){
    m_properties.resize(1410);
    for(std::size_t i=1;i<m_properties.size();++i)m_properties[i].name="Registered "+std::to_string(i);
    for(std::size_t i=0;i<gear.size();++i){
        auto& p=m_properties[unsigned(gear[i])];
        p.armor_slot=static_cast<Armor_Slot>(i+1);
        p.armor_points=2;p.max_durability=50;
    }
    m_properties[unsigned(B::Bow)].max_durability=90;
    m_properties[unsigned(B::Fishing_Rod)].max_durability=60;
    auto& airfoil=m_properties[unsigned(B::Rift_Airfoil)];
    airfoil.armor_slot=Armor_Slot::Chest;airfoil.max_durability=100;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry reg;return reg;}
const Block_Properties& Block_Registry::get_properties(Block_ID id)const{return m_properties.at(id<m_properties.size()?id:0);}
const Block_Properties& Block_Registry::get_properties(B type)const{return get_properties(static_cast<Block_ID>(type));}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
Recipe_Registry::Recipe_Registry()=default;
Recipe_Registry& Recipe_Registry::get_instance(){static Recipe_Registry r;return r;}
const Recipe* Recipe_Registry::match(const std::array<Item_Stack,9>&)const{return nullptr;}
Smelting_Registry::Smelting_Registry()=default;
Smelting_Registry& Smelting_Registry::get_instance(){static Smelting_Registry r;return r;}
const Smelting_Recipe* Smelting_Registry::find(B)const{return nullptr;}
float Smelting_Registry::get_fuel_time(B)const{return 0.f;}

static bool same_item_bytes(const Item_Stack& a,const Item_Stack& b){
    if(a.is_empty()||b.is_empty())return a.is_empty()&&b.is_empty();
    const auto left=World_Transaction::item_bytes(a),right=World_Transaction::item_bytes(b);
    return left&&right&&*left==*right;
}
using Codec=World_Transaction::Inventory_Codec;
static Item_Stack cursed(B type=B::Bow, int damage=7){
    Item_Stack item{type,1,damage};
    item.custom_name="Belonging with a trace";
    item.anvil_work=3;
    assert(Enchanting::apply(item,fade,1));
    return item;
}
static void inventory_owners(){
    constexpr size_t craft=Inventory::k_panel_slot_count;
    constexpr size_t armor=craft+Inventory::k_craft_size;
    constexpr size_t cursor=Codec::legacy_slots-2, pending=cursor+1, offhand=pending+1;
    constexpr size_t carried_owned[]={0,Inventory::k_panel_storage_slots+2,craft+1,armor+1,cursor,pending,offhand};
    Codec::State state;
    state.mode=Game_Mode::Survival; state.selected=2; state.xp=473;
    for(auto i:carried_owned)state.items[i]=cursed();
    state.items[armor+1]=cursed(B::Iron_Chestplate);
    assert(Enchanting::apply(state.items[armor+1],oath,1));
    state.items[armor]=Item_Stack{B::Iron_Helmet,1,4};
    state.items[armor].custom_name="Keep ordinary helmet";
    state.items[armor+3]=Item_Stack{B::Iron_Boots,1,10};
    assert(Enchanting::apply(state.items[armor+3],oath,1)); auto bound=state.items[armor+3];
    state.items[1]=Item_Stack{B::Book,1};
    assert(Enchanting::apply(state.items[1],fade,1)); auto book=state.items[1];
    state.items[2]=Item_Stack{B::Dirt,64};
    state.items[offhand+1]=Item_Stack{B::Moon_Amulet,1};
    const auto saved=Codec::encode(state);assert(saved);
    Inventory inv;assert(Codec::restore(inv,*saved)); assert(Codec::capture(inv)==saved);
    const auto text=inv.serialize();
    Inventory reopen;reopen.set_mode(Game_Mode::Survival);
    reopen.deserialize(text); assert(reopen.serialize()==text);
    assert(reopen.get_armor_slot(1).type==B::Iron_Chestplate&&reopen.binding_armor_locked(1));
    assert(reopen.retire_fading_items_after_death()==std::size(carried_owned));
    for(auto i:carried_owned)state.items[i]={};
    const auto after=Codec::encode(state); assert(after&&Codec::capture(reopen)==after);
    assert(reopen.retire_fading_items_after_death()==0&&Codec::capture(reopen)==after);
    const auto release=reopen.release_bound_armor_after_death({});
    assert(release.bag==1&&!release.dropped&&!release.retained);
    assert(same_item_bytes(reopen.get_panel_slot(0),bound)&&same_item_bytes(reopen.get_panel_slot(1),book));
    assert(reopen.get_armor_slot(1).is_empty()&&reopen.get_armor_slot(3).is_empty());
    const auto ended=reopen.serialize();
    Inventory final;final.set_mode(Game_Mode::Survival);final.deserialize(ended);
    assert(final.serialize()==ended&&final.retire_fading_items_after_death()==0);
    inv.set_mode(Game_Mode::Creative);
    const auto creative=Codec::capture(inv);
    assert(creative&&inv.retire_fading_items_after_death()==0&&Codec::capture(inv)==creative);
}
static void world_owners(){
    for (const auto type:{Block_Entity_Type::Chest,Block_Entity_Type::Crafting_Table,Block_Entity_Type::Anvil})
    for (const bool detach:{false,true}) {
        auto world=Block_Entity::make(type);
        world.slots[0]=cursed();
        world.slots[1]=cursed(B::Fishing_Rod);
        Inventory inv; inv.set_mode(Game_Mode::Survival);
        Container_Session session; session.open(world);
        assert(!session.retire_fading_cursor_after_death());
        assert(same_item_bytes(world.slots[0],cursed())&&same_item_bytes(world.slots[1],cursed(B::Fishing_Rod)));
        session.click_slot(0,inv);
        assert(world.slots[0].is_empty()&&same_item_bytes(session.get_carried(),cursed()));
        if(detach)session.detach_owner();
        assert(session.has_detached_cursor()==detach);
        assert(session.retire_fading_cursor_after_death());
        assert(!session.retire_fading_cursor_after_death()&&session.close(inv));
        assert(same_item_bytes(world.slots[1],cursed(B::Fishing_Rod)));
    }
    auto world=Block_Entity::make(Block_Entity_Type::Chest);
    world.slots[0]={B::Dirt,3};
    Inventory inv; inv.set_mode(Game_Mode::Survival);
    Container_Session session; session.open(world); session.click_slot(0,inv); session.detach_owner();
    assert(session.has_detached_cursor()&&!session.retire_fading_cursor_after_death());
    assert(session.close(inv)&&!inv.has_pending_container_return());
    int saved=0;
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i){
        const auto slot=inv.get_panel_slot(i);
        if(slot.type==B::Dirt)saved+=slot.count;
    }
    assert(saved==3);
}
static void invalid_unchanged(){
    auto item=cursed();item.count=2;
    assert(!Fading_Trace::erase_owned(item)&&item.count==2);
    item=cursed();item.type=B::Dirt;
    assert(!Fading_Trace::erase_owned(item)&&item.type==B::Dirt);
    item=cursed();Enchanting::commit_level(item,fade,2);
    assert(!Fading_Trace::erase_owned(item)&&Enchanting::level(item,fade)==2);
    item=cursed();item.damage=-1;
    assert(!Fading_Trace::erase_owned(item)&&item.damage==-1);
    item={B::Book,1};assert(Enchanting::apply(item,fade,1));
    assert(!Fading_Trace::erase_owned(item)&&item.type==B::Enchanted_Book);
}
static void treasure(){
    static_assert(unsigned(fade)==27);
    for(unsigned i=0;i<241;++i){
        const auto t=[&](bool hidden,bool upper){
            auto chest=Block_Entity::make(Block_Entity_Type::Chest);
            Temple_Loot::fill_detected(chest,i,-5943+int(i),55,120,{Temple_Kind::Heathwatch,hidden,upper});
            return chest;
        };
        auto lower=t(true,false),upper=t(true,true),public_stores=t(false,false);
        const auto fade_rank=[](const auto& item){return Enchanting::level(item,fade);};
        assert(std::ranges::count_if(lower.slots,fade_rank)==1);
        assert(std::ranges::count_if(upper.slots,fade_rank)==0);
        assert(std::ranges::count_if(public_stores.slots,fade_rank)==0);
        assert(std::ranges::count_if(upper.slots,[](const auto& s){return s.type==static_cast<B>(960);})==1);
        const auto book=*std::ranges::find_if(lower.slots,fade_rank);
        assert(book.type==B::Enchanted_Book);
        auto ward=Item_Stack{B::Iron_Chestplate,1,7}; assert(Enchanting::apply(ward,oath,1));
        const auto offer=Anvil::offer(ward,book);
        assert(offer.cost==1&&offer.donor_count==1&&offer.result.damage==ward.damage&&
               Enchanting::level(offer.result,fade)==1&&Enchanting::level(offer.result,oath)==1);
        auto prior=lower.slots;
        Temple_Loot::fill_detected(lower,i+99,-5943,55,120,{Temple_Kind::Heathwatch,true,false});
        for(unsigned n=0;n<prior.size();++n)assert(same_item_bytes(prior[n],lower.slots[n]));
        assert(!Enchanting::supports(fade,{B::Dirt,1}));
        for(B type:{B::Book,B::Iron_Boots,B::Bow,B::Fishing_Rod})for(int tier=1;tier<=4;++tier)
            for(const auto& offer:Enchanting::offers({type,1},tier,i))assert(offer.kind!=fade);
    }
}
int main(){
    inventory_owners();world_owners();invalid_unchanged();treasure();
    std::cout<<"PASS Fading Trace seven physical owners, active/detached cursor, protected stations, dual curse precedence, invalid/creative gates, treasure/anvil and durable codec\n";
}
