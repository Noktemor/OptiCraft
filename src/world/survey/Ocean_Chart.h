#pragma once

#include "entities/player/Inventory.h"
#include "world/survey/Survey_Map.h"

namespace Ocean_Chart {
inline constexpr auto currency=static_cast<Block_Types>(535);
inline constexpr int price=9;
inline constexpr int offer_index=3;

inline Inventory::Exchange_Result exchange_chart(Inventory& inventory,Survey_Map::Store& store,int x,int z,
                                       int offered_price,Survey_Map::Landmark_Kind kind,
                                       Inventory::Exchange_Observer observer=nullptr,void* context=nullptr) {
    using R=Inventory::Exchange_Result;
    const auto id=store.stage_id();
    if(!id)return R::Rejected;
    Item_Stack map{k_filled_survey_map,1};map.survey_id=id;
    struct Purchase {Survey_Map::Store& store;uint32_t id;int x,z;Survey_Map::Landmark_Kind kind;} request{store,id,x,z,kind};
    const auto create=+[](void* p) noexcept {
        const auto& r=*static_cast<Purchase*>(p);
        try {return r.store.try_create_landmark(r.id,r.x,r.z,r.kind)!=nullptr;}
        catch(...) {return false;}
    };
    return inventory.exchange_resources(currency,offered_price,map,observer,context,false,create,&request);
}
inline Inventory::Exchange_Result buy(Inventory& inventory,Survey_Map::Store& store,int x,int z,
                                       Inventory::Exchange_Observer observer=nullptr,void* context=nullptr) {
    return exchange_chart(inventory,store,x,z,price,Survey_Map::Landmark_Kind::Ocean,observer,context);
}
}
namespace Heathwatch_Chart {
inline constexpr auto currency=Ocean_Chart::currency;
inline constexpr int price=12,offer_index=4;
inline Inventory::Exchange_Result buy(Inventory& inventory,Survey_Map::Store& store,int x,int z,
                                       Inventory::Exchange_Observer observer=nullptr,void* context=nullptr){
    return Ocean_Chart::exchange_chart(inventory,store,x,z,price,Survey_Map::Landmark_Kind::Heathwatch,observer,context);
}
}
