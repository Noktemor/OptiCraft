#define main inventory_transfer_regression_main
#include "inventory_transfer_transaction.cpp"
#undef main

static void fill_inventory(Inventory& inv) {
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i)*inv.get_panel_slot_mutable(i)={B::Dirt,64};
}
static Item_Stack special(int n) {
    Item_Stack s{B::Stone,n};s.custom_name="Saved loot";s.damage=2;s.enchant_durability=1;
    s.enchant_efficiency=2;s.enchant_fortune=3;s.enchant_sharpness=4;
    s.enchant_protection=2;s.enchant_looting=1;s.enchant_feather_falling=3;return s;
}
int main(){
    (void)Block_Registry::get_instance();(void)Recipe_Registry::get_instance();
    int passed=0,total=0;
    const auto check=[&](bool ok,const char* label){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
    for(int room=0;room<=8;++room){
        Inventory inv;inv.set_mode(Game_Mode::Survival);fill_inventory(inv);
        *inv.get_panel_slot_mutable(27)={B::Stone,64-room};
        inv.set_carried_stack({B::Stone,8});inv.click_craft_slot(0);
        inv.set_carried_stack({B::Stone,7});
        inv.drop_carried_into_inventory();
        check(count(inv,B::Stone)+inv.get_craft_slot(0).count+inv.get_carried_stack().count==79-room,"personal close conserves both sources");
        Inventory loaded;loaded.deserialize(inv.serialize());
        check(count(loaded,B::Stone)+loaded.get_craft_slot(0).count+loaded.get_carried_stack().count==79-room,"personal close survives save/reload");
        *inv.get_panel_slot_mutable(1)={};inv.drop_carried_into_inventory();
        check(inv.get_craft_slot(0).is_empty()&&inv.get_carried_stack().is_empty()&&count(inv,B::Stone)==79-room,"personal overflow returns when space opens");
    }
    for(int f=0;f<8;++f){
        Inventory inv;inv.set_mode(Game_Mode::Survival);fill_inventory(inv);*inv.get_panel_slot_mutable(0)={};
        auto v=special(5);inv.set_carried_stack(v);inv.click_craft_slot(0);inv.set_carried_stack(v);
        fail_after=f;try{inv.drop_carried_into_inventory();}catch(const std::bad_alloc&){}fail_after=-1;
        check(count(inv,B::Stone)+inv.get_craft_slot(0).count+inv.get_carried_stack().count==10,"close under allocation failure retains ownership");
        inv.drop_carried_into_inventory();
        check(inv.get_craft_slot(0).is_empty()&&inv.get_carried_stack().is_empty()&&count(inv,B::Stone)==10&&equal(inv.get_panel_slot(0),special(10)),"retry neither duplicates nor loses named loot");
    }
#ifndef BASELINE_CLOSE
    for(int f=0;f<8;++f){
        Inventory inv;inv.set_mode(Game_Mode::Survival);fill_inventory(inv);auto chest=Block_Entity::make(Block_Entity_Type::Chest);chest.slots[0]=special(5);Container_Session session;session.open(chest);session.click_slot(0,inv);
        fail_after=f;bool ok=session.close(inv);fail_after=-1;
        check(ok&&!session.is_open()&&inv.has_pending_container_return()&&session.get_carried().is_empty(),"container closure escrow under allocation failure");
        Inventory loaded;loaded.deserialize(inv.serialize());loaded.reveal_container_return();
        check(!loaded.has_pending_container_return()&&equal(loaded.get_carried_stack(),special(5)),"persisted escrow metadata and count");
        loaded.reveal_container_return();check(equal(loaded.get_carried_stack(),special(5)),"repeat reveal no duplication");
        *loaded.get_panel_slot_mutable(0)={};loaded.drop_carried_into_inventory();
        check(loaded.get_carried_stack().is_empty()&&equal(loaded.get_panel_slot(0),special(5)),"recovered cursor returns to free slot");
    }
    {
        Inventory inv;fill_inventory(inv);auto a=special(2),b=special(3);
        check(inv.return_container_cursor(a)&&a.is_empty()&&!inv.return_container_cursor(b)&&equal(b,special(3)),"single reserve never overwrites source");
        inv.reveal_container_return();check(equal(inv.get_carried_stack(),special(2))&&inv.return_container_cursor(b)&&b.is_empty(),"reserve can be recovered manually");
        Inventory loaded;loaded.deserialize(inv.serialize());loaded.reveal_container_return();check(equal(loaded.get_carried_stack(),special(2))&&loaded.has_pending_container_return(),"two real cursors remain distinct across reload");
        *loaded.get_panel_slot_mutable(0)={};loaded.drop_carried_into_inventory();check(!loaded.has_pending_container_return()&&loaded.get_carried_stack().is_empty()&&equal(loaded.get_panel_slot(0),special(5)),"both cursors restored without duplicates");
    }
    {
        Inventory inv;fill_inventory(inv);*inv.get_panel_slot_mutable(0)=special(63);auto chest=Block_Entity::make(Block_Entity_Type::Chest);chest.slots[0]=special(5);Container_Session s;s.open(chest);s.click_slot(0,inv);
        check(s.close(inv)&&equal(inv.get_panel_slot(0),special(64))&&inv.has_pending_container_return(),"partial container return");
        inv.reveal_container_return();check(equal(inv.get_carried_stack(),special(4)),"only unaccepted remainder retained");
    }
    {
        Inventory inv;fill_inventory(inv);auto first=special(2);
        inv.return_container_cursor(first);
        auto chest=Block_Entity::make(Block_Entity_Type::Chest);chest.slots[0]=special(3);
        Container_Session session;session.open(chest);session.click_slot(0,inv);
        check(!session.close(inv)&&session.is_open()&&equal(session.get_carried(),special(3)),"full reserve refuses close without losing session cursor");
        inv.reveal_container_return();
        check(session.close(inv)&&inv.has_pending_container_return()&&equal(inv.get_carried_stack(),special(2)),"retry close after reserve recovery");
    }
    {
        Inventory inv;fill_inventory(inv);auto reserved=special(2);
        check(inv.return_container_cursor(reserved),"reserve arranged before external owner loss");
        Container_Session session;
        {
            auto chest=Block_Entity::make(Block_Entity_Type::Signal_Chest);
            chest.slots[0]=special(3);session.open(chest);session.click_slot(0,inv);
        }
        session.detach_owner();
        check(!session.is_open()&&session.has_detached_cursor()&&equal(session.get_carried(),special(3)),
              "destroyed owner detaches while preserving its independent cursor");
        check(!session.close(inv)&&session.has_detached_cursor()&&equal(session.get_carried(),special(3)),
              "occupied reserve rejects retry without destroying a detached cursor");
        inv.reveal_container_return();
        check(session.close(inv)&&!session.has_detached_cursor()&&inv.has_pending_container_return()&&
              equal(inv.get_carried_stack(),special(2)),"detached cursor retries without reviving the obsolete panel");
        Inventory loaded;loaded.deserialize(inv.serialize());
        *loaded.get_panel_slot_mutable(0)={};loaded.drop_carried_into_inventory();
        check(!loaded.has_pending_container_return()&&loaded.get_carried_stack().is_empty()&&
              equal(loaded.get_panel_slot(0),special(5)),"both stacks survive save without duplicate or lost items");
    }
#endif
    std::cout<<"RESULT_INVENTORY_CLOSE "<<passed<<"/"<<total<<'\n';return passed==total?0:1;
}
