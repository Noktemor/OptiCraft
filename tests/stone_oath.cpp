#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Anvil.h"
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
constexpr K oath=K::Stone_Oath;
constexpr std::array gear{B::Iron_Helmet,B::Iron_Chestplate,B::Iron_Leggings,B::Iron_Boots};
Block_Registry::Block_Registry(){
    m_properties.resize(1410);
    for(std::size_t i=1;i<m_properties.size();++i)m_properties[i].name="Registered "+std::to_string(i);
    for(std::size_t i=0;i<gear.size();++i){
        auto& p=m_properties[unsigned(gear[i])];
        p.armor_slot=static_cast<Armor_Slot>(i+1);
        p.armor_points=2;p.max_durability=50;
    }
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

static bool same(const Item_Stack& a,const Item_Stack& b){
    if(a.is_empty()||b.is_empty())return a.is_empty()&&b.is_empty();
    const auto left=World_Transaction::item_bytes(a),right=World_Transaction::item_bytes(b);
    return left&&right&&*left==*right;
}
static Item_Stack make(unsigned index){
    Item_Stack item{gear[index],1,8+int(index)};
    item.custom_name="Named ward from vault";
    item.anvil_work=2;
    assert(Enchanting::apply(item,oath,1));
    return item;
}
static void equip(Inventory& inv,unsigned index,const Item_Stack& item){
    auto staged=item;
    assert(inv.equip_armor_from(staged)&&staged.is_empty());
    assert(same(item,inv.get_armor_slot(index)));
}
static void worn(){
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto bound=make(1);inv.set_carried_stack(bound);inv.click_armor_slot(1);
    assert(inv.binding_armor_locked(1)&&inv.get_carried_stack().is_empty());
    auto before=inv.serialize();
    inv.click_armor_slot(1,false);inv.click_armor_slot(1,true);
    assert(inv.serialize()==before);
    Item_Stack spare{B::Iron_Chestplate,1};spare.custom_name="Unbound swap";
    inv.set_carried_stack(spare);before=inv.serialize();
    inv.click_armor_slot(1);assert(inv.serialize()==before&&same(inv.get_carried_stack(),spare));
    inv.set_carried_stack({});
    Inventory reopen;reopen.set_mode(Game_Mode::Survival);reopen.deserialize(inv.serialize());
    assert(reopen.binding_armor_locked(1)&&same(reopen.get_armor_slot(1),bound));
    reopen.set_mode(Game_Mode::Creative);
    reopen.click_armor_slot(1,true);
    assert(reopen.get_armor_slot(1).is_empty()&&same(reopen.get_carried_stack(),bound));
    reopen.set_mode(Game_Mode::Survival);
    reopen.click_armor_slot(1);
    assert(reopen.binding_armor_locked(1));
    reopen.damage_armor(70);
    assert(!reopen.binding_armor_locked(1)&&reopen.get_armor_slot(1).is_empty());
    equip(reopen,1,spare);reopen.click_armor_slot(1);
    assert(reopen.get_armor_slot(1).is_empty()&&same(reopen.get_carried_stack(),spare));
}
struct Staged {
    std::array<Item_Stack,4> slots{};
    unsigned received=0,committed=0,called=0;
    int stop=0;
    static bool prep(void* p,std::span<const Item_Stack> stacks,std::function<void()>& commit){
        auto& t=*static_cast<Staged*>(p);
        ++t.called;
        if(t.stop==1)return false;
        if(t.stop==2)throw std::bad_alloc();
        if(t.stop==3)return true; // missing commit must also preserve original state
        for(auto& s:stacks)t.slots[t.received++]=s;
        commit=[&t]()noexcept{++t.committed;};
        return true;
    }
};
static void death(){
    for(unsigned free=0;free<=4;++free)for(int failure=0;failure<=3;++failure){
        Inventory inv;inv.set_mode(Game_Mode::Survival);
        for(unsigned i=0;i<4;++i)equip(inv,i,make(i));
        for(unsigned i=free;i<Inventory::k_panel_slot_count;++i)
            *inv.get_panel_slot_mutable(i)={B::Dirt,64};
        inv.set_carried_stack({B::Stone,1});
        const auto before=inv.serialize();
        Staged staged;staged.stop=failure;
        const auto result=inv.release_bound_armor_after_death({&staged,Staged::prep});
        if(failure&&free<4){
            assert(result.retained&&!result.bag&&!result.dropped&&staged.called==1&&
                   !staged.committed&&inv.serialize()==before);
            continue;
        }
        assert(!result.retained&&result.bag==free&&result.dropped==4-free);
        assert(staged.called==unsigned(free<4)&&staged.committed==unsigned(free<4)&&staged.received==4-free);
        for(unsigned i=0;i<4;++i){
            assert(inv.get_armor_slot(i).is_empty());
            assert(i<free?same(inv.get_panel_slot(i),make(i)):same(staged.slots[i-free],make(i)));
        }
        assert(inv.get_carried_stack().type==B::Stone);
        for(unsigned i=free;i<Inventory::k_panel_slot_count;++i)
            assert(inv.get_panel_slot(i).type==B::Dirt&&inv.get_panel_slot(i).count==64);
        const auto again=inv.release_bound_armor_after_death({&staged,Staged::prep});
        assert(!again.bag&&!again.dropped&&!again.retained&&staged.called==unsigned(free<4));
    }
    Inventory indestructible;indestructible.set_mode(Game_Mode::Creative);
    equip(indestructible,0,make(0));Staged s;
    const auto preserved=indestructible.release_bound_armor_after_death({&s,Staged::prep});
    assert(!preserved.bag&&!preserved.dropped&&!preserved.retained&&!s.called&&
           same(indestructible.get_armor_slot(0),make(0)));
}
static void discovery(){
    static_assert(unsigned(oath)==26&&Enchanting::maximum(oath)==1&&!Enchanting::definition(oath)->table);
    assert(!Enchanting::supports(oath,{B::Rift_Airfoil,1})&&!Enchanting::supports(oath,{B::Stone,1}));
    assert(!Enchanting::supports(oath,{B::Iron_Chestplate,2}));
    for(std::uint32_t seed=0;seed<128;++seed){
        auto box=Block_Entity::make(Block_Entity_Type::Chest);
        Temple_Loot::fill_detected(box,seed,235,95,-1265,{Temple_Kind::DryCistern,true});
        auto rank=[](const Item_Stack& i){return Enchanting::level(i,oath);};
        assert(std::ranges::count_if(box.slots,rank)==1&&std::ranges::count_if(box.slots,
               [](const Item_Stack& s){return !s.is_empty();})==6);
        const auto book=*std::ranges::find_if(box.slots,rank);
        assert(book.type==B::Enchanted_Book&&book.count==1);
        const auto applied=Anvil::offer({B::Iron_Boots,1,4},book);
        assert(applied.cost==1&&applied.donor_count==1&&Enchanting::level(applied.result,oath)==1&&applied.result.damage==4);
        auto prior=box.slots;
        Temple_Loot::fill_detected(box,seed+1,239,96,-1261,{Temple_Kind::DryCistern,true});
        for(unsigned i=0;i<box.slots.size();++i)assert(same(prior[i],box.slots[i]));
        auto plain=Block_Entity::make(Block_Entity_Type::Chest);
        Temple_Loot::fill_detected(plain,seed,235,95,-1265,{Temple_Kind::DryCistern,false});
        assert(std::ranges::count_if(plain.slots,rank)==0);
        for(B type:{B::Book,B::Iron_Chestplate})for(const auto& o:Enchanting::offers({type,1},4,seed))
            assert(o.kind!=oath);
    }
}
int main(){
    discovery();worn();death();
    std::cout<<"PASS Stone Oath treasure/anvil, worn-only lock, creative/break gates, 20 death/rollback cases\n";
}
