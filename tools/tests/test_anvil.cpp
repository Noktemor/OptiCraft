#include "world/blocks/Container_Session.h"
#include "world/blocks/Block_Entity_Store.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/player/Player_Model.h"
#include <cassert>
#include "mobs/Carrier_Save.h"
#include <iostream>
using B=Block_Types;
using K=Enchanting::Kind;
int main(){
    static_assert(!Player_Model::enabled);
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    auto& reg=Block_Registry::get_instance();
    assert(reg.is_known(678)&&reg.is_known(679)&&max_stack_for(B::Enchanted_Book)==1);
    const B ironSword=static_cast<B>(reg.get_block_id("Iron Sword"));assert(ironSword!=B::Air);
    const B tables[]={B::Enchanting_Table_I,B::Enchanting_Table_II,B::Enchanting_Table_III,B::Enchanting_Table_IV};
    unsigned checks=0;
    for(int tier=1;tier<=4;++tier){
        assert(reg.is_known(static_cast<Block_ID>(tables[tier-1]))&&Enchanting::tier_of(tables[tier-1])==tier);
        assert(block_entity_type_for(tables[tier-1])==Block_Entity_Type::Enchanting_Table);
        for(B type:{B::Book,ironSword,B::Iron_Helmet,B::Bow})for(int prev=0;prev<=5;++prev)for(unsigned seed=0;seed<256;++seed){
            Item_Stack s{type,1}; for(int k=0;k<7;++k)if(prev)Enchanting::apply(s,static_cast<K>(k),prev);
            for(auto o:Enchanting::offers(s,tier,seed))if(o.available){assert(o.level<=tier+1&&o.level<=Enchanting::maximum(o.kind)&&o.level>Enchanting::level(s,o.kind)&&Enchanting::supports(o.kind,s));}
            ++checks;
        }
    }
    Item_Stack book{B::Book,1};assert(Enchanting::apply(book,K::Sharpness,2)&&book.type==B::Enchanted_Book);
    Item_Stack multiple{B::Book,2};assert(!Enchanting::apply(multiple,K::Sharpness,2));
    Item_Stack sword{ironSword,1};sword.enchant_sharpness=2;
    auto combined=Anvil::offer(sword,book);assert(combined.result.enchant_sharpness==3&&combined.cost==3);
    assert(Anvil::offer({B::Iron_Helmet,1},book).result.is_empty());
    assert(Anvil::offer(book,book).result.enchant_sharpness==3);
    const int max=effective_max_durability(sword);unsigned repairs=0;
    for(int a=0;a<max;a+=3)for(int b=0;b<max;b+=3){Item_Stack x{ironSword,1,a},y{ironSword,1,b};auto o=Anvil::offer(x,y);const int expected=std::max(0,a+b-max-max/20);if(expected<a){assert(!o.result.is_empty()&&o.result.damage==expected&&o.cost==2);}else assert(o.result.is_empty());++repairs;}
    auto entity=Block_Entity::make(Block_Entity_Type::Anvil);assert(entity.slots.size()==2);entity.slots={sword,book};
    Inventory inv;inv.set_mode(Game_Mode::Survival);Container_Session session;session.open(entity);
    assert(!session.take_anvil_output(inv,false)&&!entity.slots[1].is_empty());
    inv.add_xp(10000);int level=inv.xp_level();
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i)*inv.get_panel_slot_mutable(i)={B::Book,64};
    assert(!session.take_anvil_output(inv,true)&&inv.xp_level()==level&&!entity.slots[0].is_empty());
    *inv.get_panel_slot_mutable(0)={};assert(session.take_anvil_output(inv,true)&&inv.xp_level()==level-3&&entity.slots[0].is_empty()&&entity.slots[1].is_empty());assert(inv.get_panel_slot(0).enchant_sharpness==3);assert(!session.take_anvil_output(inv,true));
    entity.slots={sword,book};assert(session.take_anvil_output(inv,false)&&session.get_carried().enchant_sharpness==3);entity.slots={sword,book};assert(!session.take_anvil_output(inv,false)&&!entity.slots[1].is_empty());
    Block_Entity_Map map;map[{1,2,3}]=entity;auto path=std::filesystem::temp_directory_path()/"opticraft_anvil_roundtrip.json";
    assert(Block_Entity_Store::save(path,map));Block_Entity_Map restored;assert(Block_Entity_Store::load(path,restored));std::filesystem::remove(path);assert(restored.at({1,2,3}).slots[1].enchant_sharpness==2&&restored.at({1,2,3}).type==Block_Entity_Type::Anvil);
    Inventory bookInv;bookInv.try_add(B::Book,64);auto table=Block_Entity::make(Block_Entity_Type::Enchanting_Table);Container_Session tab;tab.open(table);
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i)if(bookInv.get_panel_slot(i).type==B::Book){tab.quick_move(2+i,bookInv);assert(bookInv.get_panel_slot(i).count==63);break;}assert(table.slots[0].count==1);
    assert(Enchanting::apply(table.slots[0],K::Unbreaking,3));assert(bookInv.try_add_stack(table.slots[0])==1);Inventory restoredInv;restoredInv.deserialize(bookInv.serialize());bool found=false;for(size_t i=0;i<Inventory::k_panel_slot_count;++i){auto s=restoredInv.get_panel_slot(i);if(s.type==B::Enchanted_Book){assert(s.enchant_durability==3&&s.count==1);found=true;}}assert(found);
    auto recipe=[&](std::initializer_list<const char*> names,B output){std::array<Item_Stack,9> grid{};size_t i=0;for(auto n:names){if(*n){auto id=reg.get_block_id(n);assert(id);grid[i]={static_cast<B>(id),1};}++i;}auto* r=Recipe_Registry::get_instance().match(grid);assert(r&&r->output_type==output);};
    recipe({"","Lapis Lazuli","","Gold Block","Enchanting Table I","Gold Block","","Obsidian",""},tables[1]);
    recipe({"","Lapis Lazuli","","Diamond","Enchanting Table II","Diamond","","Obsidian",""},tables[2]);
    recipe({"","Lapis Lazuli","","Rare Mineral","Enchanting Table III","Rare Mineral","","Obsidian",""},tables[3]);
    recipe({"Iron Block","Iron Block","Iron Block","","Iron Ingot","","Iron Ingot","Iron Ingot","Iron Ingot"},B::Anvil);

    // Real catalogue: every durable equipment item must have at least one repair material.
    unsigned material_checks=0, repairable=0;
    for(unsigned id=1;id<reg.id_capacity();++id){
        if(!reg.is_known(id))continue;
        auto type=static_cast<B>(id);const int base=get_block_props(type).max_durability;
        if(base<=0)continue;
        unsigned matches=0;
        for(const char* n:{"Iron Ingot","Gold Ingot","Diamond","Leather","Cobblestone","Oak Planks","White Wool"}){
            auto d=static_cast<B>(reg.get_block_id(n));assert(d!=B::Air);
            const bool valid=Anvil::matches_material(type,d);matches+=valid;
            for(int count:{1,2,3,4,64})for(int damage:{0,1,base/2,base-1}){
                Item_Stack a{type,1,damage};a.enchant_durability=2;a.custom_name="Меч";
                auto o=Anvil::offer(a,{d,count});++material_checks;
                if(!valid||damage==0){assert(o.result.is_empty());continue;}
                int step=std::max(1,base/4);int used=std::min(count,(damage+step-1)/step);
                assert(o.donor_count==used&&o.cost==used&&o.result.damage==std::max(0,damage-step*used));
                assert(o.result.enchant_durability==2&&o.result.custom_name==a.custom_name);
            }
        }
        assert(matches==1);++repairable;
    }
    auto a=Item_Stack{ironSword,1,125};a.enchant_sharpness=2;
    auto mat=Item_Stack{B::Iron_Ingot,64};
    auto rename=Anvil::offer(a,{},std::string("  Клинок \\\"Севера\\\"  "));
    assert(rename.cost==1&&rename.donor_count==0&&rename.result.custom_name=="Клинок \\\"Севера\\\"");
    assert(Anvil::offer(rename.result,{},std::string("")).result.custom_name.empty());
    assert(Anvil::offer(rename.result,{},rename.result.custom_name).result.is_empty());
    assert(sanitize_item_name("\n\t  ").empty());assert(Utf8::length(sanitize_item_name(std::string(100,'a')))==24);
    auto e2=Block_Entity::make(Block_Entity_Type::Anvil);e2.slots={a,mat};
    Inventory inv2;inv2.set_mode(Game_Mode::Survival);Container_Session ss;ss.open(e2);ss.set_anvil_name("Клинок Севера");
    assert(!ss.take_anvil_output(inv2,false)&&e2.slots[1].count==64);
    inv2.add_xp(10000);int lv=inv2.xp_level();auto preview=ss.anvil_offer();
    assert(preview.cost==4&&preview.donor_count==3);assert(ss.take_anvil_output(inv2,true));
    assert(e2.slots[1].count==61&&e2.slots[0].is_empty()&&inv2.xp_level()==lv-4&&!ss.anvil_name());
    Item_Stack named;size_t idx=0;
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i)if(inv2.get_panel_slot(i).type==ironSword){named=inv2.get_panel_slot(i);idx=i;break;}
    assert(named.custom_name=="Клинок Севера"&&named.damage==0&&named.enchant_sharpness==2);
    Inventory reloaded;reloaded.deserialize(inv2.serialize());assert(reloaded.get_panel_slot(idx).custom_name==named.custom_name);
    e2.slots[0]=rename.result;Block_Entity_Map named_map;named_map[{4,5,6}]=e2;
    assert(Block_Entity_Store::save(path,named_map));assert(Block_Entity_Store::load(path,restored));std::filesystem::remove(path);
    assert(restored.at({4,5,6}).slots[0].custom_name==rename.result.custom_name);
    Block_Entity cargo;cargo.slots.resize(27);cargo.slots[26]=rename.result;
    std::stringstream record;Carrier_Save::write(record,{0,80,0},35,&cargo);Carrier_Save::Record carrier;
    assert(Carrier_Save::read(record,carrier,1024)&&carrier.cargo.slots[26].custom_name==rename.result.custom_name);
    std::stringstream legacy;legacy<<"0 80 0 35 27\n";for(int i=0;i<27;++i)legacy<<"0 0 0 0 0 0 0 0 0 0\n";
    assert(Carrier_Save::read(legacy,carrier,1024)&&carrier.cargo.slots[26].custom_name.empty());
    std::cout<<material_checks<<" material scenarios, "<<repairable<<" durable items, name/XP/leftovers/save tests PASS\n";
    std::cout<<checks<<" tier scenarios, "<<repairs<<" repairs, book/save and transaction tests, four recipes PASS\n";
}
