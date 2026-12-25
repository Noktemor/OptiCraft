#pragma once

#include "entities/player/Inventory.h"
#include "world/survey/Survey_Map.h"

namespace Ocean_Chart {
inline constexpr auto currency=static_cast<Block_Types>(535);
inline constexpr int price=13;
inline constexpr int offer_index=5;
inline constexpr auto compass=Block_Types::Wayfarer_Compass;
struct Reward_Hook {
    Inventory::Exchange_Commit prepare=nullptr;
    void (*commit)(void*) noexcept=nullptr;
    void* context=nullptr;
};


inline Inventory::Exchange_Result exchange_chart(Inventory& inventory,Survey_Map::Store& store,int x,int z,
                                       int offered_price,Survey_Map::Landmark_Kind kind,
                                       Inventory::Exchange_Observer observer=nullptr,void* context=nullptr,Reward_Hook reward={},
                                       bool from_inputs=false,bool shift_output=false) {
    using R=Inventory::Exchange_Result;
    if(inventory.get_mode()!=Game_Mode::Survival)reward={};
    const auto id=store.stage_id();
    if(!id)return R::Rejected;
    Item_Stack map{k_filled_survey_map,1};map.survey_id=id;
    struct Purchase {Survey_Map::Store& store;uint32_t id;int x,z;Survey_Map::Landmark_Kind kind;Reward_Hook reward;} request{store,id,x,z,kind,reward};
    const auto create=+[](void* p) noexcept {
        const auto& r=*static_cast<Purchase*>(p);
        if(r.reward.prepare&&!r.reward.prepare(r.reward.context))return false;
        try {return r.store.try_create_landmark(r.id,r.x,r.z,r.kind)!=nullptr;}
        catch(...) {return false;}
    };
    const auto result=from_inputs
        ?inventory.exchange_trade_inputs(currency,offered_price,map,compass,1,shift_output,observer,context,create,&request)
        :inventory.exchange_resources(currency,offered_price,map,observer,context,false,create,&request,compass,1);
    if(result==R::Success&&reward.commit)reward.commit(reward.context);
    return result;
}
inline Inventory::Exchange_Result buy(Inventory& inventory,Survey_Map::Store& store,int x,int z,
                                       Inventory::Exchange_Observer observer=nullptr,void* context=nullptr,Reward_Hook reward={}) {
    return exchange_chart(inventory,store,x,z,price,Survey_Map::Landmark_Kind::Ocean,observer,context,reward);
}
}
namespace Heathwatch_Chart {
inline constexpr auto currency=Ocean_Chart::currency;
inline constexpr int price=14,offer_index=9;
inline Inventory::Exchange_Result buy(Inventory& inventory,Survey_Map::Store& store,int x,int z,
                                       Inventory::Exchange_Observer observer=nullptr,void* context=nullptr,Ocean_Chart::Reward_Hook reward={}){
    return Ocean_Chart::exchange_chart(inventory,store,x,z,price,Survey_Map::Landmark_Kind::Heathwatch,observer,context,reward);
}
}
