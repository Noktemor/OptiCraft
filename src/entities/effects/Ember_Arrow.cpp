#include "entities/effects/Ember_Arrow.h"
#include "entities/effects/Environment_Damage.h"
#include "entities/effects/Status_Effects.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "physics/Liquid_Physics.h"
#include <cmath>

bool Environment_Damage::doused(Chunk_Manager& world,glm::vec3 feet,float height,bool rainy) {
    for(const float h:{.06f,height*.5f,height*.9f})
        if(Liquid_Physics::eye_below_mining_waterline(world,feet+glm::vec3(0,h,0)))return true;
    if(!rainy)return false;
    const glm::ivec3 head(glm::floor(feet+glm::vec3(0,height*.9f,0)));
    const auto* generator=world.world_generator();
    const auto biome=generator?generator->try_biome_id(head.x,head.y,head.z):std::optional<Biome_Id>{};
    if(!biome)return false;
    switch(*biome){
        case Biome_Id::Tundra:case Biome_Id::Ice_Fields:case Biome_Id::Snowy_Taiga:
        case Biome_Id::Cold_Desert:case Biome_Id::Desert:case Biome_Id::Stone_Desert:
        case Biome_Id::Badlands:return false;
        default:return world.precipitation_open_column(head);
    }
}

namespace Ember_Arrow {
    namespace {
        bool resident(const Chunk_Manager& world,glm::vec3 feet,float height) {
            if(!(height>0.f)||!std::isfinite(height)||!std::isfinite(feet.x)||
                !std::isfinite(feet.y)||!std::isfinite(feet.z))return false;
            const glm::ivec3 center(glm::floor(feet+glm::vec3(0,height*.5f,0)));
            return Environment_Damage::resident_block(world,center.x,center.y,center.z).has_value();
        }
    }

    bool Ignition::apply(Status_Effects& target,glm::vec3 feet,float height,bool innate) const noexcept {
        if(!world||innate||target.has(Status_Effect::Fire_Resistance))return false;
        try{
            if(!resident(*world,feet,height)||Environment_Damage::doused(*world,feet,height,rainy))return false;
            return target.ignite_ember(duration);
        }catch(...){return false;}
    }

    int pulse(Chunk_Manager& world,Status_Effects& target,glm::vec3 feet,float height,
              bool rainy,bool innate) noexcept {
        if(!target.ember_pulses_remaining())return 0;
        if(innate||target.has(Status_Effect::Fire_Resistance)){target.clear_ember();return 0;}
        try{
            if(!resident(world,feet,height))return 0;
            if(Environment_Damage::doused(world,feet,height,rainy)){target.clear_ember();return 0;}
            return target.take_ember_pulse()?1:0;
        }catch(...){return 0;}
    }
}
