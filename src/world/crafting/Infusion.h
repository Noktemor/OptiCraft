#pragma once
#include "world/blocks/Block_Entity.h"
#include <array>
#include <cmath>
#include "world/crafting/Processing_Output.h"
#include "entities/effects/Status_Effects.h"
#include "world/blocks/Magma_Block.h"
#include "world/fishing/Puffer_Fish.h"
namespace Infusion {
using B=Block_Types;
constexpr B glass=static_cast<B>(260);
// Only the classic base and long rows. Keep project-specific higher ranks
// and unrelated older fermented-eye recipes unchanged.
inline B corrupt_sight_or_motion(B input,bool mist=false){
    struct Pair{B from,to;};
    constexpr std::array rows{Pair{B::Potion_Night,B::Potion_Veil},
                              Pair{B::Potion_Speed,B::Potion_Slowness},
                              Pair{B::Potion_Jump,B::Potion_Slowness}};
    const auto form=[mist](B splash){return mist?lingering_variant(splash):splash;};
    for(const auto [from,to]:rows){
        if(input==form(from))return form(to);
        if(input==form(extended_variant(from)))return form(extended_variant(to));
    }
    return B::Air;
}
inline B result(B base,B reagent){
    if(reagent==glass)return drink_variant(base);
    if(base==B::Might_Splash&&reagent==B::Glowstone_Dust)return B::Might_Splash_II;
    if(base==B::Might_Splash&&reagent==B::Glow_Shard)return B::Might_Splash_Extended;
    if(base==B::Weakness_Splash&&reagent==B::Glow_Shard)return B::Weakness_Splash_Extended;
    if(reagent==B::Glow_Shard||reagent==B::Glowstone_Dust){
        if(base==B::Healing_Splash)return B::Healing_Splash_II;
        if(base==B::Harming_Splash)return B::Harming_Splash_II;
        if(reagent==B::Glowstone_Dust)switch(base){
          case B::Potion_Regeneration:return B::Potion_Regeneration_II;
          case B::Potion_Speed:return B::Potion_Speed_II;
          case B::Potion_Jump:return B::Potion_Jump_II;
          case B::Potion_Poison:return B::Potion_Poison_II;
          default:return B::Air;
        }
    }
    if(reagent==B::Fermented_Spider_Eye){
        if(base==B::Alchemy_Base)return B::Weakness_Splash;
        if(base==B::Healing_Splash_II||base==B::Potion_Poison_II)return B::Harming_Splash_II;
        if(base==B::Healing_Splash||base==B::Potion_Poison||
           base==extended_variant(B::Potion_Poison))return B::Harming_Splash;
        return corrupt_sight_or_motion(base);
    }
    if(base==B::Alchemy_Base){switch(reagent){
      case B::Nether_Ember:return B::Might_Splash;
      case B::Glistering_Melon:return B::Healing_Splash;
      case B::Apple:return B::Potion_Regeneration; case B::Sugar:return B::Potion_Speed;
      case B::Feather: case B::Rabbit_Foot:return B::Potion_Jump; case B::Slimeball:return B::Potion_Slowness;
      case B::Mushroom: case B::Spider_Eye:return B::Potion_Poison; case B::Iron_Ingot:return B::Potion_Resistance;
      case Puffer_Fish::item: case B::Raw_Fish:return B::Potion_Breath;case Magma_Block::cream:case B::Coal:return B::Potion_Fireward;case B::Rare_Mineral:return B::Potion_Veil;case B::Golden_Carrot: case B::Glow_Berry:return B::Potion_Night;
      default:return B::Air;}}
    if(reagent==B::Rift_Crystal)switch(base){
      case B::Potion_Regeneration:return B::Potion_Regeneration_II;case B::Potion_Speed:return B::Potion_Speed_II;
      case B::Potion_Jump:return B::Potion_Jump_II;case B::Potion_Slowness:return B::Potion_Slowness_II;
      case B::Potion_Poison:return B::Potion_Poison_II;case B::Potion_Resistance:return B::Potion_Resistance_II;
      case B::Potion_Breath:return B::Potion_Breath_II;case B::Potion_Fireward:return B::Potion_Fireward_II;case B::Potion_Veil:return B::Potion_Veil_II;case B::Potion_Night:return B::Potion_Night_II;
      default:break;}
    return B::Air;
}
inline bool base(B b){return b==B::Alchemy_Base||(b!=B::Updraft_Draught&&drink_variant(b)!=B::Air);}
inline bool reagent(B b){return b==glass||b==B::Rift_Crystal||b==B::Nether_Ember||b==B::Nether_Wart||
    b==B::Gunpowder||b==B::Glow_Shard||b==B::Glowstone_Dust||b==B::Fermented_Spider_Eye||b==B::Rift_Mist_Flask||result(B::Alchemy_Base,b)!=B::Air;}
constexpr float seconds=4.f;
inline bool legacy_tick(Block_Entity& e,float dt){
    if(e.type!=Block_Entity_Type::Infusion_Station||e.slots.size()<3||!std::isfinite(dt)||dt<=0.f)return false;
    auto& a=e.slots[0];auto& b=e.slots[1];auto& o=e.slots[2];const auto r=result(a.type,b.type);
    if(e.infusion_input!=a.type||e.infusion_reagent!=b.type){e.cook_progress=0;e.infusion_input=a.type;e.infusion_reagent=b.type;}
    if(!std::isfinite(e.cook_progress)||e.cook_progress<0.f||e.cook_progress>=seconds)e.cook_progress=0.f;
    if(a.is_empty()||b.is_empty()||!Processing_Output::fits(o,r,1)){e.cook_progress=0;return false;}
    if(dt+1e-5f<seconds-e.cook_progress){e.cook_progress+=dt;return false;}
    Processing_Output::publish(o,r,1);
    Processing_Output::consume_one(a);Processing_Output::consume_one(b);
    e.cook_progress=0;return true;
}

namespace Slots=Block_Entity_Slots;
constexpr float batch_seconds=20.f;
constexpr uint8_t fuel_batches=20;
inline constexpr auto vessels=Slots::infusion_vessels;
inline bool fuel(B b){return b==B::Cinder_Salt;}
inline bool vessel(B b){return b==B::Water_Flask||b==B::Alchemy_Base||b==Water_Splash::item||is_potion(b);}
inline bool batch_layout(const Block_Entity& e){return e.slots.size()==Slots::infusion;}
inline bool accepts(size_t slot,B b){
    if(slot==Slots::infusion_legacy)return base(b);
    if(slot==Slots::infusion_reagent)return reagent(b);
    if(slot==Slots::infusion_fuel)return fuel(b);
    return std::find(vessels.begin(),vessels.end(),slot)!=vessels.end()&&vessel(b);
}
inline B batch_result(B input,B material){
    if(input==Water_Splash::item){
        if(material==B::Fermented_Spider_Eye)return B::Weakness_Splash;
        return B::Air;
    }
    if(input==B::Water_Flask){
        if(material==B::Gunpowder)return Water_Splash::item;
        if(material==B::Fermented_Spider_Eye)return B::Weakness_Draught;
        return material==B::Nether_Ember||material==B::Nether_Wart?B::Alchemy_Base:B::Air;
    }
    // Only the fueled vessel recipe: the earlier legacy slot does not
    // yield this new drink and no splash/lingering or amplified form exists.
    if(input==B::Alchemy_Base&&material==B::Rift_Crystal)return B::Updraft_Draught;
    if(input==B::Updraft_Draught)return B::Air;
    if(input==B::Alchemy_Base)return drink_variant(result(input,material));
    if(!is_potion(input))return B::Air;
    if(is_lingering(input))return material==B::Fermented_Spider_Eye?corrupt_sight_or_motion(input,true):B::Air;
    const bool drink=is_drinkable(input);
    if(material==B::Gunpowder)return drink?splash_variant(input):B::Air;
    if(material==B::Fermented_Spider_Eye){
        const auto spoiled=result(splash_variant(input),material);
        return drink?drink_variant(spoiled):spoiled;
    }
    if(material==B::Rift_Mist_Flask)return lingering_variant(input);
    if(material==glass)return drink?B::Air:drink_variant(input);
    if(material==B::Glow_Shard||material==B::Glowstone_Dust){
        const auto strengthened=result(splash_variant(input),material);
        if(strengthened!=B::Air)return drink?drink_variant(strengthened):strengthened;
        return material==B::Glow_Shard?extended_variant(input):B::Air;
    }
    if(material==B::Rift_Crystal){
        const auto strengthened=result(splash_variant(input),material);
        return drink?drink_variant(strengthened):strengthened;
    }
    return B::Air;
}
struct Batch {
    std::array<B,3> input{},output{};
    B material=B::Air;
    unsigned count=0;
};
inline Batch plan(const Block_Entity& e){
    Batch b;
    if(!batch_layout(e)||e.slots[Slots::infusion_reagent].is_empty())return b;
    b.material=e.slots[Slots::infusion_reagent].type;
    if(b.material==B::Rift_Mist_Flask&&
       !Item_Stack_Transfer::same(e.slots[Slots::infusion_reagent],Item_Stack{B::Rift_Mist_Flask,1}))return {};
    if(b.material==B::Rift_Mist_Flask&&e.slots[Slots::infusion_reagent].count!=1)return {};
    for(std::size_t i=0;i<vessels.size();++i){
        const auto& stack=e.slots[vessels[i]];
        // Flask lanes always own one plain vessel; malformed or old stacked input
        // stays recoverable and is never overwritten by a partial conversion.
        if(stack.is_empty()||stack.count!=1||!Item_Stack_Transfer::same(stack,Item_Stack{stack.type,1}))continue;
        b.input[i]=stack.type;
        b.output[i]=batch_result(stack.type,b.material);
        if(b.output[i]!=B::Air)++b.count;
    }
    return b;
}
inline bool can_fuel(const Block_Entity& e){
    return batch_layout(e)&&(e.brew_charges||
        (!e.slots[Slots::infusion_fuel].is_empty()&&fuel(e.slots[Slots::infusion_fuel].type)));
}
inline void refill_fuel(Block_Entity& e){
    if(!batch_layout(e)||e.brew_charges)return;
    auto& slot=e.slots[Slots::infusion_fuel];
    if(slot.is_empty()||!fuel(slot.type))return;
    Processing_Output::consume_one(slot);
    e.brew_charges=fuel_batches;
}
inline bool tick(Block_Entity& e,float dt){
    if(e.type!=Block_Entity_Type::Infusion_Station||!std::isfinite(dt)||dt<=0.f)return false;
    refill_fuel(e);
    const auto b=plan(e);
    const auto clear_batch=[&](){e.brew_progress=0;e.brew_inputs={};e.brew_reagent=B::Air;};
    if(e.brew_reagent!=B::Air){
        if(!b.count||b.material!=e.brew_reagent||
           !std::isfinite(e.brew_progress)||e.brew_progress<0.f||e.brew_progress>=batch_seconds) {
            // Смена ингредиента или уход последней подходящей колбы
            // останавливает партию; зарезервированная порция не возвращается.
            clear_batch();
            return false;
        }
        e.brew_inputs=b.input;
        // Колбы, которые подходят к тому же ингредиенту, не сбрасывают
        // отсчёт. Используем только фактически стоящие колбы при завершении.
        if(dt+.0001f<batch_seconds-e.brew_progress){e.brew_progress+=dt;return false;}
        auto& reagent_slot=e.slots[Slots::infusion_reagent];
        if(b.material==B::Rift_Mist_Flask)reagent_slot={B::Empty_Flask,1};
        else Processing_Output::consume_one(reagent_slot);
        for(std::size_t i=0;i<vessels.size();++i)
            if(b.output[i]!=B::Air)e.slots[vessels[i]]=Item_Stack{b.output[i],1};
        clear_batch();
        return true;
    }
    if(b.count&&e.brew_charges){
        --e.brew_charges;
        e.brew_progress=0;
        e.brew_inputs=b.input;
        e.brew_reagent=b.material;
        e.cook_progress=0;
        return false; // В стартовый игровой тик таймер ещё не убывает.
    }
    clear_batch();
    return legacy_tick(e,dt);
}
} // namespace Infusion
