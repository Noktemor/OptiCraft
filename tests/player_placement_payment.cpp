#define main transfer_regression_main
#include "inventory_transfer_transaction.cpp"
#undef main
#ifndef NEW_PLACEMENT
#define NEW_PLACEMENT 1
#endif
static bool placement(Inventory& inv, B expected, auto&& edit) {
#if NEW_PLACEMENT
    return inv.use_selected_after_commit(expected,edit);
#else
    if(inv.get_mode()==Game_Mode::Survival&&!inv.has_resource(expected,1))return false;
    if(!edit())return false;
    if(inv.get_mode()==Game_Mode::Survival)inv.remove_resource(expected,1);
    return true;
#endif
}
int main(){
    (void)Block_Registry::get_instance();
    int passed=0,total=0;
    const auto check=[&](bool ok,const char* label){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
    for(int count_selected: {1,3,64})for(int select=1;select<9;++select){
        Inventory inv;inv.set_mode(Game_Mode::Survival);inv.select_index(select);
        *inv.get_panel_slot_mutable(27)=named(7);
        *inv.get_panel_slot_mutable(27+select)=named(count_selected);
        bool world=false;fail_after=0;
        const bool ok=placement(inv,B::Stone,[&]{world=true;return true;});fail_after=-1;
        check(ok&&world&&equal(inv.get_hotbar_slot(0),named(7))&&inv.get_hotbar_slot(select).count==count_selected-1,"charge exact selected stack without allocation");
    }
    for(int select=1;select<9;++select){
        Inventory inv;inv.set_mode(Game_Mode::Survival);inv.select_index(select);*inv.get_panel_slot_mutable(27)=named(3);
        *inv.get_panel_slot_mutable(27+select)={B::Dirt,1};const auto before=inv.serialize();bool called=false;
        bool ok=placement(inv,B::Stone,[&]{called=true;return true;});
        check(!ok&&!called&&before==inv.serialize(),"stale expected type rejected");
    }
    for(bool throws:{false,true}){
        Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(27)=named(2);const auto before=inv.serialize();bool ok=false,threw=false;
        try{ok=placement(inv,B::Stone,[&]()->bool{if(throws)throw std::bad_alloc();return false;});}catch(const std::bad_alloc&){threw=true;}
        check(!ok&&threw==throws&&before==inv.serialize(),"precommit rejection leaves payment unchanged");
    }
    {Inventory inv;inv.set_mode(Game_Mode::Creative);const auto before=inv.serialize();check(placement(inv,B::Stone,[]{return true;})&&before==inv.serialize(),"creative free placement");}
    std::cout<<"TOTAL "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
