#include "world/crafting/Banner_Wash.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr size_t hot=Inventory::k_panel_hotbar_start;
static bool eq(const Item_Stack&a,const Item_Stack&b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
static int count(const Inventory& i,const Item_Stack& desired){
    int n=0;for(size_t k=0;k<i.get_panel_slot_count();++k){auto s=i.get_panel_slot(k);if(Item_Stack_Transfer::same(s,desired))n+=s.count;}return n;
}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    unsigned cases=0;
    for(unsigned d=1;d<Banner_Rules::designs;++d)for(unsigned c=0;c<Banner_Rules::colors;++c)
    for(uint8_t level=0;level<8;++level)for(int amount:{1,4}){
        Inventory inv;inv.set_mode(Game_Mode::Survival);
        Item_Stack patterned{B(Banner_Rules::first+d*Banner_Rules::colors+c),amount};patterned.custom_name="Guild name";
        Item_Stack blank{B(Banner_Rules::first+c),1};blank.custom_name=patterned.custom_name;
        *inv.get_panel_slot_mutable(hot)=patterned;
        unsigned calls=0;uint8_t next=255;bool wet=level>=1&&level<=3;
        ck(!Banner_Wash::commit(inv,hot,level,[&](uint8_t n){++calls;next=n;return false;})&&eq(inv.get_panel_slot(hot),patterned)&&count(inv,blank)==0&&calls==unsigned(wet),"failed edit exact inventory");
        calls=0;
        ck(Banner_Wash::commit(inv,hot,level,[&](uint8_t n){++calls;next=n;return true;})==wet,"water only");
        ck(calls==unsigned(wet)&&count(inv,patterned)==amount-int(wet)&&count(inv,blank)==int(wet),"exact one conversion");
        if(wet)ck(next==level-1,"one water level");
        if(wet&&amount==1)ck(eq(inv.get_panel_slot(hot),blank),"single selected transformed in place");
        ++cases;
    }
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    Item_Stack src{B(860),3};src.custom_name="Preserve";Item_Stack dst{B(844),1};dst.custom_name=src.custom_name;
    for(size_t i=0;i<inv.get_panel_slot_count();++i)*inv.get_panel_slot_mutable(i)={B::Stone,64};
    *inv.get_panel_slot_mutable(hot)=src;unsigned writes=0;
    auto edit=[&](uint8_t){++writes;return true;};
    ck(!Banner_Wash::commit(inv,hot,3,edit)&&writes==0&&eq(inv.get_panel_slot(hot),src),"no room no water use");
    *inv.get_panel_slot_mutable(hot+1)=dst;
    ck(Banner_Wash::commit(inv,hot,3,edit)&&writes==1&&inv.get_panel_slot(hot).count==2&&inv.get_panel_slot(hot+1).count==2,"merge even full");
    Inventory reload;reload.deserialize(inv.serialize());
    ck(eq(reload.get_panel_slot(hot),inv.get_panel_slot(hot))&&eq(reload.get_panel_slot(hot+1),inv.get_panel_slot(hot+1)),"stacked saved output");
    ck(!Banner_Wash::commit(inv,hot+1,3,edit)&&writes==1,"blank never uses water");
    std::cout<<"PASS "<<cases<<" color/design/level/stack cases; full inventory, merge, name, rollback, save.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
