#include "entities/effects/Status_Effects.h"
#include "entities/player/Milk_Use.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>

using E=Status_Effect;
using B=Block_Types;

struct Milk_Inventory {
    enum class Exchange_Result { Success, Full, Insufficient };
    B selected=B::Milk_Bucket;
    bool full=false;
    bool has_selected_resource(B type)const{return type==selected;}
    Exchange_Result exchange_resources(B before,int cost,B after,int result,
                                       std::nullptr_t,std::nullptr_t,bool only_selected){
        assert(before==B::Milk_Bucket&&after==B::Iron_Bucket&&cost==1&&result==1&&only_selected);
        if(selected!=before)return Exchange_Result::Insufficient;
        if(full)return Exchange_Result::Full;
        selected=after;return Exchange_Result::Success;
    }
};

int main(){
    static_assert(unsigned(E::Reef_Pressure)==15&&timed_status_effect_index(E::Reef_Pressure)==13);
    static_assert(unsigned(E::Weakness)==14&&timed_status_effect_index(E::Weakness)==12);
    static_assert(status_effect_count==16&&!is_timed_status_effect(E::Instant_Health)&&!is_timed_status_effect(E::Instant_Damage));
    assert(std::string_view(effect_name(E::Reef_Pressure))=="Depth Hum");
    for(unsigned id=0;id<legacy_timed_status_count;++id){
        const auto e=static_cast<E>(id);
        assert(is_timed_status_effect(e)&&timed_status_effect_index(e)==id);
    }
    for(unsigned id=0;id<k_max_block_types;++id){
        const auto potion=potion_of(static_cast<B>(id));
        assert(!potion||potion->effect!=E::Reef_Pressure);
    }

    Status_Effects effects;
    constexpr auto legacy="1 0 0 0 3 1 17.5 1 14 8.5 0 6 20.25 0";
    assert(effects.deserialize(legacy)&&effects.serialize()==legacy);
    assert(effects.has(E::Weakness)&&effects.amplifier(E::Weakness)==0&&!effects.has(E::Reef_Pressure));
    assert(effects.deserialize("1 0 0 0 4 1 17.5 1 12 6 2 14 8.5 0 6 20.25 0")&&effects.serialize()==legacy);
    assert(!effects.deserialize("1 0 0 0 2 12 6 0 12 6 0")&&effects.serialize()==legacy);
    for(const char* forged:{"1 0 0 0 1 13 1 0","1 0 0 0 1 18 1 0","1 0 0 0 1 16 5 0","1 0 0 0 1 16 1 1","1 0 0 0 1 15 1 1",
                            "1 0 0 0 1 15 1 3","1 0 0 0 1 15 1 -1","1 0 0 0 1 15 0 0",
                            "1 0 0 0 1 15 3601 0","1 0 0 0 1 15 inf 0","1 0 0 0 1 15 nan 0",
                            "1 0 0 0 1 15 1 0 junk","1 0 0 0 2 15 1 0 15 2 0"}){
        assert(!effects.deserialize(forged)&&effects.serialize()==legacy);
    }
    effects.apply(E::Reef_Pressure,4.f,1);
    effects.apply(E::Reef_Pressure,4.f,-1);
    effects.apply(E::Reef_Pressure,-2.f,0);
    effects.apply(E::Reef_Pressure,std::numeric_limits<float>::infinity(),0);
    assert(effects.serialize()==legacy);

    effects.apply(E::Reef_Pressure,4.125f,0);
    Status_Effects restored;
    const auto changed="1 0 0 0 4 1 17.5 1 14 8.5 0 6 20.25 0 15 4.125 0";
    assert(effects.serialize()==changed&&restored.deserialize(changed)&&restored.serialize()==changed);
    assert(restored.has(E::Reef_Pressure)&&restored.amplifier(E::Reef_Pressure)==0);
    restored.update(3.f,.1f); // Depth Hum ticks at full speed even if Weakness does not.
    assert(restored.slots().back().remaining==1.125f);
    assert(std::abs(restored.slots()[1].remaining-8.2f)<.001f);
    restored.apply(E::Reef_Pressure,1.f,0);assert(restored.slots().back().remaining==1.125f);
    restored.apply(E::Reef_Pressure,2.f,0);assert(restored.slots().back().remaining==2.f);
    assert(restored.update(2.f,.1f)==0&&!restored.has(E::Reef_Pressure));
    assert(restored.has(E::Speed)&&restored.has(E::Weakness)&&restored.has(E::Water_Breathing));

    // Fill all timed slots, with one additional old retired row ignored.
    std::string all="1 0 0 0 17";
    for(unsigned id=0;id<13;++id)all+=" "+std::to_string(id)+" 5 0";
    all+=" 14 5 0 15 5 0 16 4 0 17 5 1";
    assert(restored.deserialize(all)&&restored.slots().size()==status_effect_count);
    Status_Effects roundtrip;assert(roundtrip.deserialize(restored.serialize())&&roundtrip.slots().size()==status_effect_count);
    Milk_Inventory milk;milk.full=true;
    const auto clear=[&]() noexcept {roundtrip.clear();};
    assert(!Milk_Use::drink_bucket(milk,true,clear)&&roundtrip.has(E::Reef_Pressure)&&milk.selected==B::Milk_Bucket);
    milk.full=false;
    assert(Milk_Use::drink_bucket(milk,true,clear)&&milk.selected==B::Iron_Bucket&&roundtrip.empty());
    assert(roundtrip.serialize()=="1 0 0 0 0");
    std::cout<<"PASS: Depth Hum ID15/index13, legacy snapshot bytes, strict tier0, normal timer, refresh, all status slots, no potion mapping, and milk transaction clears on success\n";
}
