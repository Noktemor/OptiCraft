#include "world/survey/Ocean_Chart.h"
#include <cassert>
#include <iostream>
using B=Block_Types;
using R=Inventory::Exchange_Result;
Block_Registry::Block_Registry(){
    m_properties.resize(1250);
    for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="Item "+std::to_string(i);
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<Block_ID>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
int main(){
    constexpr auto currency=Heathwatch_Chart::currency;
    constexpr int price=Heathwatch_Chart::price;
    Survey_Map::Store maps;
    Inventory bag;bag.set_mode(Game_Mode::Survival);
    assert(Heathwatch_Chart::buy(bag,maps,-200,95)==R::Insufficient&&maps.stage_id()==1);
    for(size_t n=0;n<bag.k_panel_slot_count;++n)*bag.get_panel_slot_mutable(n)={B::Stone,64};
    *bag.get_panel_slot_mutable(0)={currency,price+1};
    *bag.get_panel_slot_mutable(2)={Ocean_Chart::compass,2};
    assert(Heathwatch_Chart::buy(bag,maps,-200,95)==R::Full&&maps.stage_id()==1);
    assert(bag.get_panel_slot(0).count==price+1&&bag.total_xp()==0);
    *bag.get_panel_slot_mutable(1)={};
    assert(Heathwatch_Chart::buy(bag,maps,1000000000,0)==R::Rejected&&maps.stage_id()==1&&bag.get_panel_slot(0).count==price+1);
    assert(Heathwatch_Chart::buy(bag,maps,-200,95)==R::Success&&maps.stage_id()==2);
    assert(bag.get_panel_slot(0).count==1&&bag.get_panel_slot(1).survey_id==1);
    assert(maps.find(1)->landmark_kind==Survey_Map::Landmark_Kind::Heathwatch&&
        (maps.find(1)->landmark_world()==std::pair{-200,95}));
    *bag.get_panel_slot_mutable(0)={currency,Ocean_Chart::price};
    assert(Ocean_Chart::buy(bag,maps,5,15)==R::Success&&maps.find(2)->landmark_kind==Survey_Map::Landmark_Kind::Ocean);
    assert(bag.get_panel_slot(0).survey_id==2);
    while(maps.stage_id())assert(maps.try_create(0,0,0));
    *bag.get_panel_slot_mutable(0)={currency,price};
    assert(Heathwatch_Chart::buy(bag,maps,0,0)==R::Rejected&&bag.get_panel_slot(0).count==price);
    std::cout<<"PASS: separate Heathwatch map trade, full bag/capacity, no lost emeralds or map IDs\n";
}
