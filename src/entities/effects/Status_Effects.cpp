#include "utils/configs/Config_Effects.h"
#include "entities/effects/Status_Effects.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <array>
#include <sstream>
#include <iomanip>
#include <limits>
#include <locale>

namespace {
using B=Block_Types;
constexpr std::array<B,20> splash_types{B::Potion_Regeneration,B::Potion_Regeneration_II,B::Potion_Speed,B::Potion_Speed_II,B::Potion_Jump,B::Potion_Jump_II,B::Potion_Slowness,B::Potion_Slowness_II,B::Potion_Poison,B::Potion_Poison_II,B::Potion_Resistance,B::Potion_Resistance_II,B::Potion_Breath,B::Potion_Breath_II,B::Potion_Fireward,B::Potion_Fireward_II,B::Potion_Veil,B::Potion_Veil_II,B::Potion_Night,B::Potion_Night_II};
}
bool is_extended_potion(B t){
    return t>=B::Extended_Drink_First&&t<=B::Extended_Splash_Last;
}
bool is_lingering(B type){return type>=B::Lingering_First&&type<=B::Lingering_Last;}
B lingering_variant(B splash){
    const auto i=std::find(splash_types.begin(),splash_types.end(),splash);
    if(i!=splash_types.end())return B(unsigned(B::Lingering_First)+unsigned(i-splash_types.begin()));
    if(splash>=B::Extended_Splash_First&&splash<=B::Extended_Splash_Last)
        return B(unsigned(B::Lingering_First)+unsigned(splash_types.size())+unsigned(splash)-unsigned(B::Extended_Splash_First));
    return B::Air;
}
bool is_drinkable(B type){
    return (type>=B::Drink_First&&type<=B::Drink_Last)||(type>=B::Drink_Extra_First&&type<=B::Drink_Extra_Last)||
           (type>=B::Extended_Drink_First&&type<=B::Extended_Drink_Last);
}
B splash_variant(B type){
    if(type>=B::Extended_Drink_First&&type<=B::Extended_Drink_Last)
        return B(unsigned(B::Extended_Splash_First)+unsigned(type)-unsigned(B::Extended_Drink_First));
    if(type>=B::Drink_Extra_First&&type<=B::Drink_Extra_Last)
        return splash_types[16+unsigned(type)-unsigned(B::Drink_Extra_First)];
    if(type>=B::Drink_First&&type<=B::Drink_Last)return splash_types[unsigned(type)-unsigned(B::Drink_First)];
    return type;
}
B drink_variant(B type){
    if(type>=B::Extended_Splash_First&&type<=B::Extended_Splash_Last)
        return B(unsigned(B::Extended_Drink_First)+unsigned(type)-unsigned(B::Extended_Splash_First));
    for(size_t i=0;i<splash_types.size();++i)
        if(splash_types[i]==type)return B(i<16?unsigned(B::Drink_First)+i:unsigned(B::Drink_Extra_First)+i-16);
    return B::Air;
}
B extended_variant(B type){
    if(is_extended_potion(type))return B::Air;
    const auto splash=splash_variant(type);
    for(std::size_t i=0;i<splash_types.size();i+=2)if(splash==splash_types[i])
        return B(unsigned(is_drinkable(type)?B::Extended_Drink_First:B::Extended_Splash_First)+i/2);
    return B::Air;
}
std::optional<Potion_Info> potion_of(Block_Types type) {
    if(is_lingering(type)){
        const auto i=unsigned(type)-unsigned(B::Lingering_First);
        auto effect=potion_of(i<splash_types.size()?splash_types[i]:B(unsigned(B::Extended_Splash_First)+i-unsigned(splash_types.size())));
        if(effect)effect->duration*=.25f;
        return effect;
    }
    type=splash_variant(type);
    if(type>=B::Extended_Splash_First&&type<=B::Extended_Splash_Last){
        auto base=potion_of(splash_types[2*(unsigned(type)-unsigned(B::Extended_Splash_First))]);
        if(base)base->duration*=2.f;
        return base;
    }
    switch (type) {
        case Block_Types::Potion_Regeneration:
            return Potion_Info{Status_Effect::Regeneration, Config::potion_regen_duration, 0};
        case Block_Types::Potion_Speed:
            return Potion_Info{Status_Effect::Speed, Config::potion_speed_duration, 0};
        case Block_Types::Potion_Jump:
            return Potion_Info{Status_Effect::Jump_Boost, Config::potion_jump_duration, 0};
        case Block_Types::Potion_Slowness:return Potion_Info{Status_Effect::Slowness,5.f,0};
        case Block_Types::Potion_Poison:return Potion_Info{Status_Effect::Poison,12.f,0};
        case Block_Types::Potion_Resistance:return Potion_Info{Status_Effect::Resistance,25.f,0};
        case Block_Types::Potion_Regeneration_II:return Potion_Info{Status_Effect::Regeneration,12.f,1};
        case Block_Types::Potion_Speed_II:return Potion_Info{Status_Effect::Speed,30.f,1};
        case Block_Types::Potion_Jump_II:return Potion_Info{Status_Effect::Jump_Boost,30.f,1};
        case Block_Types::Potion_Slowness_II:return Potion_Info{Status_Effect::Slowness,10.f,1};
        case Block_Types::Potion_Poison_II:return Potion_Info{Status_Effect::Poison,12.f,1};
        case Block_Types::Potion_Resistance_II:return Potion_Info{Status_Effect::Resistance,25.f,1};
        case B::Potion_Breath:return Potion_Info{Status_Effect::Water_Breathing,45.f,0};
        case B::Potion_Breath_II:return Potion_Info{Status_Effect::Water_Breathing,90.f,1};
        case B::Potion_Fireward:return Potion_Info{Status_Effect::Fire_Resistance,30.f,0};
        case B::Potion_Fireward_II:return Potion_Info{Status_Effect::Fire_Resistance,60.f,1};
        case B::Potion_Veil:return Potion_Info{Status_Effect::Invisibility,30.f,0};
        case B::Potion_Veil_II:return Potion_Info{Status_Effect::Invisibility,60.f,1};
        case B::Potion_Night:return Potion_Info{Status_Effect::Night_Vision,60.f,0};
        case B::Potion_Night_II:return Potion_Info{Status_Effect::Night_Vision,120.f,1};
        default:
            return std::nullopt;
    }
}

bool is_potion(Block_Types type) {
    return potion_of(type).has_value();
}

uint64_t Status_Effects::cloud_target_key() noexcept {
    static std::atomic<uint64_t> next{1};
    if(!m_cloud_target_key)m_cloud_target_key=next.fetch_add(1,std::memory_order_relaxed);
    return m_cloud_target_key;
}
void Status_Effects::apply(Status_Effect effect, float duration, int amplifier) {
    if (!std::isfinite(duration)||duration<=0.f||static_cast<unsigned>(effect)>=status_effect_count)return;
    duration=std::min(duration,3600.f);amplifier=std::clamp(amplifier,0,3);
    for (Effect_Slot& slot : m_slots) {
        if (slot.effect != effect) continue;
        if(amplifier<slot.amplifier)return;
        if(amplifier>slot.amplifier){slot.remaining=duration;slot.amplifier=amplifier;if(effect==Status_Effect::Regeneration)m_regen_progress=0.f;if(effect==Status_Effect::Poison)m_poison_progress=0.f;}
        else slot.remaining=std::max(slot.remaining,duration);
        return;
    }
    m_slots.push_back(Effect_Slot{effect, duration, amplifier});
}

std::string Status_Effects::serialize() const {
    std::ostringstream out;out.imbue(std::locale::classic());
    out<<std::setprecision(std::numeric_limits<float>::max_digits10)<<1<<' '<<m_regen_progress<<' '<<m_poison_progress<<' '<<m_poison_ticks<<' '<<m_slots.size();
    for(const auto& s:m_slots)out<<' '<<static_cast<unsigned>(s.effect)<<' '<<s.remaining<<' '<<s.amplifier;
    return out.str();
}
bool Status_Effects::deserialize(std::string_view data) {
    if(data.size()>1024)return false;
    std::istringstream in{std::string(data)};in.imbue(std::locale::classic());
    Status_Effects next;unsigned version,count;
    if(!(in>>version>>next.m_regen_progress>>next.m_poison_progress>>next.m_poison_ticks>>count)||version!=1||count>status_effect_count||
       !std::isfinite(next.m_regen_progress)||next.m_regen_progress<0||next.m_regen_progress>2.5f||
       !std::isfinite(next.m_poison_progress)||next.m_poison_progress<0||next.m_poison_progress>2.f||next.m_poison_ticks<0||next.m_poison_ticks>7200)return false;
    for(unsigned i=0;i<count;++i){unsigned kind;float remaining;int tier;
        if(!(in>>kind>>remaining>>tier)||kind>=status_effect_count||!std::isfinite(remaining)||remaining<=0||remaining>3600||tier<0||tier>3)return false;
        auto effect=static_cast<Status_Effect>(kind);if(next.has(effect))return false;next.apply(effect,remaining,tier);
    }
    in>>std::ws;if(!in.eof())return false;
    if(!next.has(Status_Effect::Regeneration))next.m_regen_progress=0;
    if(!next.has(Status_Effect::Poison))next.m_poison_progress=0;
    *this=std::move(next);return true;
}
void Status_Effects::clear() noexcept {
    m_slots.clear();
    m_regen_progress = 0.0f;m_poison_progress=0;m_poison_ticks=0;
}

int Status_Effects::update(float dt,float negative_timer_rate) {
    if(!std::isfinite(dt)||dt<=0.f)return 0;
    int ticks=0;
    // Only accrue during the part of this step for which the effect was alive.
    for(auto& slot:m_slots){
        const bool negative=slot.effect==Status_Effect::Poison||slot.effect==Status_Effect::Slowness;
        const float timer_step=dt*(negative?std::clamp(negative_timer_rate,.01f,1.f):1.f);
        const float active=negative?std::min(dt,slot.remaining*dt/timer_step):std::min(dt,slot.remaining);
        if(slot.effect==Status_Effect::Regeneration||slot.effect==Status_Effect::Poison){
            const bool poison=slot.effect==Status_Effect::Poison;
            auto& progress=poison?m_poison_progress:m_regen_progress;
            const float interval=(poison?2.f:Config::potion_regen_interval)/float(slot.amplifier+1);
            progress+=active;const int n=static_cast<int>((progress+1e-6f)/interval);progress=std::max(0.f,progress-n*interval);
            if(poison)m_poison_ticks+=n;else ticks+=n;
            if(slot.remaining<=timer_step)progress=0.f;
        }
        slot.remaining-=timer_step;
    }
    std::erase_if(m_slots,[](const Effect_Slot& s){return s.remaining<=0.f;});
    return ticks;
}

bool Status_Effects::has(Status_Effect effect) const {
    return amplifier(effect) >= 0;
}

int Status_Effects::amplifier(Status_Effect effect) const {
    for (const Effect_Slot& slot : m_slots) {
        if (slot.effect == effect) return slot.amplifier;
    }
    return effect == Status_Effect::Fire_Resistance && m_equipment_fire_resistance ? 0 : -1;
}

float Status_Effects::speed_factor() const {
    const int level = amplifier(Status_Effect::Speed);
    const int slow=amplifier(Status_Effect::Slowness);
    return (level < 0 ? 1.0f : 1.0f + Config::potion_speed_bonus * static_cast<float>(level + 1))*(slow<0?1.f:std::max(.2f,1.f-.2f*float(slow+1)));
}

float Status_Effects::jump_factor() const {
    const int level = amplifier(Status_Effect::Jump_Boost);
    return level < 0 ? 1.0f : 1.0f + Config::potion_jump_bonus * static_cast<float>(level + 1);
}

float Status_Effects::damage_factor() const {
    const int n=amplifier(Status_Effect::Resistance);return n<0?1.f:std::max(.2f,1.f-.2f*float(n+1));
}
