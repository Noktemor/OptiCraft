#include "world/survey/Survey_Enlarge.h"
#include "world/survey/Survey_Copy.h"
#include <cassert>
#include <iostream>
#include <sstream>
#include <stdexcept>

using B=Block_Types;
using Map=Survey_Map::Map;
using Store=Survey_Map::Store;
Block_Registry::Block_Registry(){m_properties.resize(k_max_block_types);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry value;return value;}
const Block_Properties& Block_Registry::get_properties(Block_Types type) const {
    return m_properties.at(static_cast<Block_ID>(type));
}
const Block_Properties& Block_Registry::get_properties(Block_ID type) const {return m_properties.at(type);}
bool Block_Registry::is_reserved(Block_ID) const {return false;}

static std::array<Item_Stack,9> grid(uint32_t id,int paper=1){
    std::array<Item_Stack,9> out;
    for(auto& item:out)item={B::Paper,paper};
    out[4]={k_filled_survey_map,1};
    out[4].survey_id=id;out[4].custom_name="Береговой лист";
    return out;
}
static std::string snapshot(const Store& maps){
    std::ostringstream out;assert(maps.save(out));return out.str();
}
static void restore(Store& maps,const std::string& bytes){
    std::istringstream in(bytes);assert(maps.open(in)&&snapshot(maps)==bytes);
}
int main(){
    using namespace Survey_Map;
    Store maps;
    auto* prior=maps.try_create(0,122,491);
    assert(prior&&prior->id==1&&prior->span()==192&&prior->world_origin_x()==0&&prior->world_origin_z()==384);
    constexpr size_t at=20*side+12;
    prior->colors[at]=0xff110011u;prior->colors[at+1]=0xff220022u;
    prior->colors[at+side]=0xff330033u;prior->colors[at+side+1]=0xff440044u;
    prior->colors[at+2]=0xff123456u; // only one of four: enlarged remains fog
    const auto first=prior->colors;
    const auto normal=snapshot(maps);assert(normal.starts_with("MAP1"));
    Store old;restore(old,normal);assert(old.find(1)->colors==first);
    assert(maps.try_create_landmark(2,15,-117));
    const auto with_chart=snapshot(maps);assert(with_chart.starts_with("MAP2"));
    restore(old,with_chart);assert(old.find(2)->landmark_world()==std::pair(15,-117));
    assert(maps.try_create_landmark(3,-192,64,Landmark_Kind::Heathwatch));
    const auto with_both=snapshot(maps);assert(with_both.starts_with("MAP3"));
    restore(old,with_both);
    assert(old.find(3)->landmark_world()==std::pair(-192,64)&&
           old.find(3)->landmark_kind==Landmark_Kind::Heathwatch);
    assert(!maps.can_enlarge(2,0)&&!maps.can_enlarge(3,0)&&!maps.can_enlarge(1,1));
    assert(!maps.try_enlarge(3,1,0,[]{return true;}));
    assert(!maps.try_enlarge(4,1,0,[]{return false;}));
    try{maps.try_enlarge(4,1,0,[]()->bool{throw std::bad_alloc();});assert(false);}
    catch(const std::bad_alloc&){}
    assert(snapshot(maps)==with_both&&maps.stage_id()==4);

    Inventory player,busy;
    Item_Stack cursor;
    Survey_Enlarge::Displayed_Offer shown;
    auto ingredients=grid(1,2);
    auto preview=Survey_Enlarge::preview(ingredients,maps,0);
    assert(preview.survey_id==4&&preview.custom_name==ingredients[4].custom_name&&snapshot(maps)==with_both);
    const auto token=shown.remember(ingredients,maps,0);
    assert(token&&token==shown.remember(ingredients,maps,0));
    assert(!shown.take(ingredients,maps,0,cursor,player,false,token+1));
    const auto untouched=ingredients;
    ingredients[0].count=3;
    assert(!shown.take(ingredients,maps,0,cursor,player,false,token));
    ingredients=untouched;ingredients[4].custom_name="Подменённое";
    assert(!shown.take(ingredients,maps,0,cursor,player,false,token));
    ingredients=untouched;
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i)*busy.get_panel_slot_mutable(i)={B::Stone,64};
    assert(!shown.take(ingredients,maps,0,cursor,busy,true,token));
    cursor={B::Stone,1};
    assert(!shown.take(ingredients,maps,0,cursor,player,false,token));
    assert(maps.stage_id()==4&&ingredients[0].count==2&&ingredients[4].survey_id==1&&snapshot(maps)==with_both);
    cursor={};
    assert(shown.take(ingredients,maps,0,cursor,player,false,token)==4);
    assert(!shown.take(ingredients,maps,0,cursor,player,false,token));
    assert(cursor.survey_id==4&&cursor.custom_name==untouched[4].custom_name&&ingredients[4].is_empty());
    for(size_t i=0;i<ingredients.size();++i)if(i!=4)assert(ingredients[i].type==B::Paper&&ingredients[i].count==1);
    const auto* larger=maps.find(4);
    assert(larger&&larger->zoom==1&&larger->stride()==8&&larger->span()==384&&
           larger->world_origin_x()==0&&larger->world_origin_z()==384&&!larger->landmark);
    assert(larger->colors[10*side+6]==0xff440044u&&larger->colors[10*side+7]==0u);
    assert(std::count_if(larger->colors.begin(),larger->colors.end(),[](uint32_t c){return c!=0;})==1);
    assert(prior->colors==first&&maps.stage_id()==5);
    assert(maps.can_enlarge(larger->id,0));
    auto marked=grid(3);assert(Survey_Enlarge::preview(marked,maps,0).is_empty());
    marked=grid(4);assert(shown.remember(marked,maps,0)&&!shown.take(marked,maps,0,cursor,player,false,token));
    std::array<Item_Stack,4> personal{};personal[0]=cursor;personal[1]={k_blank_survey_map,1};
    assert(Survey_Copy::plan(personal)&&!Survey_Enlarge::ingredients(personal));
    marked=grid(1);std::swap(marked[0],marked[4]);assert(!Survey_Enlarge::ingredients(marked));
    marked=grid(1);marked[6]={B::Stone,1};assert(!Survey_Enlarge::ingredients(marked));

    unsigned calls=0;
    assert(Store::survey(*maps.find(4),0,220,502,1000,[&](int x,int z){
        assert(x%2!=0&&z%2!=0);
        ++calls;return x==55&&z==125?0xffab7899u:0u;
    }));
    assert(calls==49&&maps.find(4)->colors[14*side+27]==0xffab7899u);
    assert(!prior->contains(220/4,502/4)&&prior->colors==first);
    assert(!Store::survey(*maps.find(4),1,220,502,36,[](int,int){return 1u;}));
    const auto scaled=snapshot(maps);assert(scaled.starts_with("MAP4"));
    restore(old,scaled);
    assert(old.find(1)->zoom==0&&old.find(1)->colors==first&&old.find(4)->colors==maps.find(4)->colors);
    assert(old.find(2)->landmark_world()==std::pair(15,-117)&&old.find(3)->landmark_world()==std::pair(-192,64));
    auto corrupt=scaled;
    constexpr auto row_bytes=7*4+pixel_count*4;
    corrupt[3*4+3*row_bytes+6*4]=char(5);
    std::istringstream bad(corrupt);
    assert(!old.open(bad)&&snapshot(old)==scaled);
    std::istringstream tail(scaled+"x");assert(!old.open(tail)&&snapshot(old)==scaled);

    // Shift insertion honours the offered destination without touching the
    // unrelated cursor, and even the retained original still has its own ID.
    Store shift_maps;assert(shift_maps.try_create(0,122,491));
    auto shift_inputs=grid(1);
    const auto shift_token=shown.remember(shift_inputs,shift_maps,0);
    auto* empty=busy.get_panel_slot_mutable(9);*empty={};
    assert(shown.take(shift_inputs,shift_maps,0,cursor,busy,true,shift_token)==2);
    assert(busy.get_panel_slot(9).survey_id==2&&busy.get_panel_slot(9).custom_name=="Береговой лист"&&cursor.survey_id==4);
    assert(std::ranges::all_of(shift_inputs,[](const auto& item){return item.is_empty();}));
    assert(shift_maps.find(1)->zoom==0&&shift_maps.find(2)->zoom==1);

    Store negative;
    auto* nw=negative.try_create(0,-1,-385);assert(nw&&nw->world_origin_x()==-192&&nw->world_origin_z()==-576);
    assert(negative.try_enlarge(2,1,0,[]{return true;}));
    const auto* parent=negative.find(2);
    assert(parent->world_origin_x()==-384&&parent->world_origin_z()==-768);
    assert(parent->contains(floor_div(nw->world_origin_x(),8),floor_div(nw->world_origin_z(),8)));

    // The actual workbench offer is re-used for three paid upgrades.
    // Each fork has a separate ID; the old chart and all copies remain unchanged.
    uint32_t source=4;
    for(unsigned level=2;level<=max_zoom;++level){
        auto* before=maps.find(source);
        before->colors.fill(0xff234567u);
        before->colors[0]=0;
        const auto pixels=before->colors;
        const int old_x=before->world_origin_x(),old_z=before->world_origin_z();
        auto input=grid(source);
        Item_Stack output;
        const auto offer=shown.remember(input,maps,0);
        const auto expected=maps.stage_id();
        assert(offer&&shown.take(input,maps,0,output,player,false,offer)==expected);
        assert(output.survey_id==expected&&std::ranges::all_of(input,[](const auto& i){return i.is_empty();}));
        const auto* current=maps.find(expected);
        assert(current&&current->zoom==level&&current->span()==(192<<level)&&current->stride()==(4<<level));
        assert(before->colors==pixels&&current->world_origin_x()<=old_x&&current->world_origin_z()<=old_z);
        assert(current->world_origin_x()+current->span()>=old_x+before->span());
        assert(current->world_origin_z()+current->span()>=old_z+before->span());
        assert(std::ranges::count(current->colors,0xff234567u)==size_t(side*side/4-1));
        source=expected;
    }
    auto maximum=grid(source);
    assert(!maps.can_enlarge(source,0)&&Survey_Enlarge::preview(maximum,maps,0).is_empty());
    auto* maxmap=maps.find(source);unsigned far_calls=0;
    assert(Store::survey(*maxmap,0,122,491,100,[&](int x,int z){
        assert(floor_div(x,16)*16+8==x&&floor_div(z,16)*16+8==z);
        ++far_calls;return 0xff654321u;
    }));
    assert(far_calls==9);
    const auto all_scales=snapshot(maps);
    restore(old,all_scales);assert(old.find(source)->span()==3072&&old.find(source)->colors==maxmap->colors);
    for(unsigned level=2;level<=max_zoom;++level)assert(negative.try_enlarge(level+1,level,0,[]{return true;}));
    assert(negative.find(5)->world_origin_x()==-3072&&negative.find(5)->world_origin_z()==-3072);
    for(int x:{-10'000'128,10'000'127}){
        Store edge;assert(edge.try_create(0,x,x));
        for(unsigned level=1;level<=max_zoom;++level)assert(edge.try_enlarge(level+1,level,0,[]{return true;}));
        const auto* map=edge.find(5);assert(map->world_origin_x()<=x&&x<map->world_origin_x()+map->span());
        restore(old,snapshot(edge));
    }

    Store capped;
    for(unsigned i=0;i<max_maps;++i)assert(capped.try_create(0,1,-1));
    auto pack=grid(1);
    assert(!capped.stage_id()&&Survey_Enlarge::preview(pack,capped,0).is_empty()&&capped.size()==max_maps);
    std::cout<<"PASS exact MAP1/MAP2/MAP3/MAP4, stale and full-output nonpayment, one paid new identity, charts/copies, negative alignment, fog-safe four expansions through 3072, high-scale survey, coordinates and limit\n";
}
