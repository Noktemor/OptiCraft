#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Enchant_Catalog.h"
#include <cassert>
#include <iostream>

using namespace Enchanting;
static_assert(kind_count==28&&static_cast<uint8_t>(Kind::Fading_Trace)==27&&static_cast<uint8_t>(Kind::Bristle_Ward)==23&&static_cast<uint8_t>(Kind::Blade_Ember)==22&&static_cast<uint8_t>(Kind::Silk_Touch)==7&&
              static_cast<uint8_t>(Kind::Wide_Swing)==14&&static_cast<uint8_t>(Kind::Lucky_Float)==15&&static_cast<uint8_t>(Kind::Second_Flight)==16&&static_cast<uint8_t>(Kind::Tide_Tread)==17&&static_cast<uint8_t>(Kind::Ember_Trail)==18&&
              static_cast<uint8_t>(Kind::Heat_Ward)==19&&static_cast<uint8_t>(Kind::Shaft_Ward)==20&&static_cast<uint8_t>(Kind::Shock_Ward)==21);
static_assert(maximum(Kind::Strong_Draw)==5&&!definition(Kind::Frost_Step)->table&&
              !definition(Kind::Mending)->table&&definition(Kind::Wide_Swing)->table);
static_assert(hud_order[7]==Kind::Mending&&hud_order[11]==Kind::Water_Call&&
              hud_order[12]==Kind::Wide_Swing&&hud_order[14]==Kind::Silk_Touch);

static_assert(maximum(Kind::Tide_Tread)==3&&definition(Kind::Tide_Tread)->eligible==Eligible::Feet);
static_assert(definition(Kind::Tide_Tread)->conflicts==Kind::Frost_Step&&
              definition(Kind::Frost_Step)->conflicts==Kind::Tide_Tread);
static_assert(Tide_Tread::horizontal_drag(.45f,0,true)==.45f&&
              Tide_Tread::horizontal_drag(.45f,3,true)==1.f&&
              Tide_Tread::horizontal_drag(.45f,3,false)>.7249f&&
              Tide_Tread::horizontal_drag(.45f,3,false)<.7251f);
static_assert(Tide_Tread::horizontal_drag(.45f,99,false)==Tide_Tread::horizontal_drag(.45f,3,false));

int main(){
    Item_Stack source;source.enchant_water_call=3;source.enchant_sweep=2;
    Item_Stack target;target.custom_name="unrelated label";target.damage=9;
    assert(has_rank_data(source)&&!has_rank_data(target)&&!same_ranks(source,target));
    copy_rank_data(target,source);
    assert(same_ranks(target,source)&&target.custom_name=="unrelated label"&&target.damage==9);
    assert(hud_rank_total(source)==5);
    source.future_enchants[kind_count-legacy_rank_count]=2; // unregistered is noticeable; never a plain item
    assert(has_rank_data(source)&&!same_ranks(source,target));
    assert(level(source,Kind::Invalid)==0&&maximum(Kind::Invalid)==5);
    copy_rank_data(target,source);
    assert(same_ranks(source,target)&&hud_rank_total(target)==5);
    target.enchant_fortune=1;
    assert(conflicts(Kind::Silk_Touch,target)&&!conflicts(Kind::Wide_Swing,target));
    assert(rank_caption(Number_Style::Water,4)=="III"&&rank_caption(Number_Style::Three,4)=="I"&&
           rank_caption(Number_Style::Bow,5)=="V"&&rank_caption(Number_Style::Omit,1).empty());
    std::cout<<"PASS stable IDs, registry without format hooks, copy and labels\n";
}
