#pragma once
#include "entities/items/Dropped_Item.h"
#include "utils/logging/Logger.h"
#include <functional>
#include <random>
#include <optional>
#include <cstdlib>

namespace Village_Trade_Reward {
// Non-owning short-lived transaction. A failed chart creation discards the
// prepared sphere and RNG draw; successful exchange commits both once.
struct Reward {
    Dropped_Item_Manager* drops;
    glm::vec3 position;
    std::mt19937& rng;
    int amount=0;
    int bonus_xp=0;
    std::optional<std::mt19937> staged_rng;
    std::function<void()> publish;
    bool prepare() noexcept {
        if(!drops)return true;
        try{
            staged_rng=rng;
            amount=std::uniform_int_distribution<int>(3,6)(*staged_rng)+bonus_xp;
            return drops->prepare_mob_rewards(position,{},amount,publish)&&bool(publish);
        }catch(...){return false;}
    }
    void commit() noexcept {
        if(!publish)return;
        publish();publish={};
        if(staged_rng)rng=*staged_rng;
        if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Village trade] XP "+std::to_string(amount));}catch(...){}
    }
    static bool prepare_callback(void* context) noexcept {
        return static_cast<Reward*>(context)->prepare();
    }
    static void commit_callback(void* context) noexcept {
        static_cast<Reward*>(context)->commit();
    }
};
}
