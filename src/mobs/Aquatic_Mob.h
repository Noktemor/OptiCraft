#pragma once
#include "mobs/Llama_Tame.h"
#include "entities/effects/Status_Effects.h"
#include "mobs/Mob.h"
#include "mobs/Canine_Pose.h"
#include "mobs/Aquatic_Kind.h"
#include "mobs/Pet_Collar.h"
#include "mobs/Animal_Lead.h"
#include "mobs/Death_Admission.h"
#include "mobs/Environmental_Death.h"
#include "physics/Liquid_Physics.h"
#include "mobs/Pet_Rules.h"
#include "mobs/Bat_Rules.h"
#include <array>
#include <cmath>
#include <string_view>
#include <memory>
#include <optional>
#include "world/blocks/Block_Entity.h"
#include "world/fishing/Fish_Food.h"

// Compact per-instance state; no path jobs or allocations during swimming.
namespace Aquatic {
enum class Habitat { Water, Land, Air, Bird, Cave };
struct Stats { const char* name; const char* model; float hp, radius, height, speed; int cap, school, depth; Habitat habitat; };
inline constexpr std::array<Stats,static_cast<size_t>(Kind::Count)> stats{{
    {"Fish", "assets/mobs/fish.glb", 4, .38f, .35f, 2.1f, 16, 3, 2, Habitat::Water},
    {"Jellyfish", "assets/mobs/jellyfish.glb", 6, .39f, .85f, .55f, 5, 1, 6, Habitat::Water},
    {"Dolphin", "assets/mobs/dolphin.glb", 16, .87f, .62f, 4.2f, 4, 2, 8, Habitat::Water},
    {"Squid", "assets/mobs/squid.glb", 8, .42f, .95f, 1.1f, 4, 1, 8, Habitat::Water},
    {"Turtle", "assets/mobs/turtle.glb", 12, .48f, .42f, .85f, 3, 1, 3, Habitat::Water},
    {"Axolotl", "assets/mobs/axolotl.glb", 8, .38f, .35f, 1.4f, 4, 2, 2, Habitat::Water},
    {"Cat", "assets/mobs/cat.glb", 10, .59f, .75f, 2.1f, 5, 1, 0, Habitat::Land},
    {"Dog", "assets/mobs/dog.glb", 12, .68f, .85f, 2.5f, 5, 2, 0, Habitat::Land},
    {"Rabbit", "assets/mobs/rabbit.glb", 5, .39f, .69f, 2.3f, 6, 2, 0, Habitat::Land},
    {"Giant Jellyfish", "assets/mobs/giant_jellyfish.glb", 24, 1.f, 2.f, .65f, 2, 1, 12, Habitat::Water},
    {"Slime Jellyfish", "assets/mobs/slime_jellyfish.glb", 40, 1.5f, 3.f, 2.f, 3, 1, 0, Habitat::Air},
    {"Ashen Wolf", "assets/mobs/ashen_wolf.glb", 16, .65f, .95f, 2.9f, 5, 3, 0, Habitat::Land},
    {"Dappled Ocelot", "assets/mobs/dappled_ocelot.glb", 10, .46f, .70f, 3.2f, 4, 1, 0, Habitat::Land},
    {"Crested Whistler", "assets/mobs/crested_whistler.glb", 6, .27f, .68f, 3.6f, 6, 2, 0, Habitat::Bird},
    {"Sporeback", "assets/mobs/sporeback.glb", 10, .55f, .88f, 1.25f, 4, 2, 0, Habitat::Land},
    {"Bat", "assets/mobs/bat.glb", 6, Bat_Rules::radius, Bat_Rules::height, 2.3f, 6, 2, 0, Habitat::Cave},
    {"Llama", "assets/mobs/llama.glb", 20, .68f, 2.18f, 2.1f, 6, 3, 0, Habitat::Land}
}};
inline const Stats& get(Kind k) { return stats[static_cast<size_t>(k)]; }
inline bool tamable(Kind k){return k==Kind::Cat||k==Kind::Dog||k==Kind::Wolf||k==Kind::CrestedWhistler||k==Kind::Llama;}
inline constexpr bool whistler_seed(Block_Types b) noexcept {
    using B=Block_Types;
    return b==B::Wheat_Seeds||b==B::Melon_Seeds||b==B::Pumpkin_Seeds||b==B::Beetroot_Seeds;
}
inline constexpr bool toxic_food(Kind k,Block_Types b) noexcept {
    return k==Kind::CrestedWhistler&&b==Block_Types::Cookie;
}
inline bool tame_food(Kind k,Block_Types b){return ((k==Kind::Dog||k==Kind::Wolf)&&b==Block_Types::Bone)||(k==Kind::Cat&&Fish_Food::feline_raw(b))||(k==Kind::CrestedWhistler&&whistler_seed(b));}
inline bool breed_food(Kind k,Block_Types b){return (k==Kind::Llama&&b==Hay_Bale::block)||(k==Kind::Sporeback&&b==Block_Types::Wheat)||((k==Kind::Dog||k==Kind::Wolf)&&Pets::meat(b))||((k==Kind::Cat||k==Kind::Ocelot)&&Fish_Food::feline_raw(b))||(k==Kind::Axolotl&&Fish_Food::raw(b))||(k==Kind::Rabbit&&(b==Block_Types::Carrot||b==Block_Types::Golden_Carrot||b==Block_Types::Dandelion));}
inline float pet_feed_health(Kind k,Block_Types item){
    if(k==Kind::Dog||k==Kind::Wolf)return float(Pets::meat_health(item));
    if(k==Kind::Cat)return Fish_Food::feline_raw(item)?2.f:0.f;
    return 4.f; // retain other species' established behavior
}
inline bool stings(Kind k){return k==Kind::Jellyfish || k==Kind::GiantJellyfish;}
inline constexpr int max_chests=3, chest_slots=27;
inline bool attach_chest(Block_Entity& cargo){
    if(cargo.slots.size()>=max_chests*chest_slots || cargo.slots.size()%chest_slots!=0) return false;
    if(cargo.type!=Block_Entity_Type::None && cargo.type!=Block_Entity_Type::Chest) return false;
    cargo.slots.resize(cargo.slots.size()+chest_slots); // может отказать до изменения типа
    cargo.type=Block_Entity_Type::Chest; return true;
}
inline int sting_damage(int iron_pieces) { return 2 + std::clamp(iron_pieces,0,4); }
inline constexpr unsigned sting_cooldown_ticks=20;
// Query is true only for an authoritative, resident water voxel.
template<class Water> bool fits(glm::vec3 p,const Stats& s,Water&& water) {
    const glm::ivec3 lo(glm::floor(p-glm::vec3(s.radius,0,s.radius)));
    const glm::ivec3 hi(glm::floor(p+glm::vec3(s.radius,s.height,s.radius)));
    for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x)
        if(!water(x,y,z))return false;
    return true;
}
// A negative collision result is insufficient to establish that a fish is dry:
// an unpublished voxel might still be water. Keep exactly the fits() bounds.
template<class Read> Environmental_Death::Water_Space water_space(glm::vec3 p,const Stats& s,Read&& read){
    using Space=Environmental_Death::Water_Space;
    const glm::ivec3 lo(glm::floor(p-glm::vec3(s.radius,0,s.radius)));
    const glm::ivec3 hi(glm::floor(p+glm::vec3(s.radius,s.height,s.radius)));
    bool dry=false;
    for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
        const auto b=read(x,y,z);if(!b)return Space::Unknown;
        dry|=*b!=Block_Types::Water;
    }
    return dry?Space::Dry:Space::Wet;
}
inline bool overlap(glm::vec3 a,float r,float h,glm::vec3 b,float br,float bh) {
    return std::abs(a.x-b.x)<r+br && std::abs(a.z-b.z)<r+br && a.y<b.y+bh && b.y<a.y+h;
}
struct Creature {
    std::string custom_name;
    Status_Effects status;
    Liquid_Physics::Breath breath;
    Status_Effects& effects(){return status;}
    const Status_Effects& effects() const{return status;}
    Kind kind;
    Mob model;
    glm::vec3 position{}, velocity{}, desired{}, home{};
    glm::vec3 fishing_impulse{}; // transient external pull, never part of AI intent or saves
    float health=0, panic=0, hurt=0, dry=0;
    float wolf_anger=0.f; // active neutral retaliation; not a persistent player identity
    unsigned think=0, sting=0;
    std::optional<glm::ivec3> reef_post; // reattached to a known site after ordinary wild restore
    unsigned reef_charge=0;

    uint32_t school=0;
    float phase=0;
    std::shared_ptr<Block_Entity> cargo;
    Mob chest_model;
    bool owned=false, trusted=false;
    bool bat_roosting=false; // transient, derived again from resident ceiling
    float bat_roost_cooldown=0.f;
    bool grazing=false; // transient pose; never changes wild save format
    uint8_t shoulder_slot=0; // 0 free, 1 left, 2 right; pose of this same owned bird
    float shoulder_cooldown=0.f;
    std::optional<glm::ivec3> dance_record; // transient resident playback source
    float dance_probe=0.f;
    float whistler_mimic_probe=1.f;
    bool dancing=false;
    std::optional<glm::ivec3> cat_perch; // local transient chest goal
    float cat_perch_probe=0.f,cat_perch_left=0.f;
    bool cat_perched=false;
    Canine_Pose::State canine_pose;
    int canine_tail=-2; // initialize lazily after model loading
    uint8_t rabbit_coat=0;
    uint8_t collar=Pet_Collar::default_color;
    std::optional<glm::ivec3> rabbit_crop; // ephemeral target in resident space
    float rabbit_crop_pause=0.f,rabbit_crop_search=0.f;
    Pets::State pet;
    Llama_Tame::State llama_trial;
    uint8_t llama_strength=0;
    Block_Types llama_carpet=Block_Types::Air;
    float llama_spit_pending=0.f,llama_spit_cooldown=0.f;
    Animal_Lead::State leash;
    std::optional<glm::vec3> lead_target;
    void lead_goal(std::optional<glm::vec3> goal){lead_target=goal;}
    float yaw=0;
    glm::vec3 seat() const {return position+glm::vec3(0,kind==Kind::Llama?1.28f:3.02f,0);}
    explicit Creature(Kind k):kind(k),health(get(k).hp) {}
    const glm::vec3& get_position() const { return position; }
    float get_health() const { return health; }
    bool is_dying() const { return health<=0; }
    bool kill() { if(is_dying())return false;health=0;return true; }
    bool take_magic_damage(float damage,Death_Admission admission) {
        if(is_dying()||damage<=0)return false;
        const float next=std::max(0.f,health-damage*status.damage_factor());
        if(next<=0.f&&!admission())return false;
        health=next;hurt=.4f;
        return is_dying();
    }
    bool take_damage(float d, glm::vec3 from, Death_Admission admission = {}) {
        if(is_dying()||hurt>0||d<=0)return false;
        const float next=std::max(0.f,health-d*status.damage_factor());
        if(next<=0.f&&!admission())return false;
        health=next;hurt=.4f;panic=3.f;
        auto away=position-from;float l=glm::length(away);
        if(l>.001f)desired=away/l*get(kind).speed*1.6f;
        return is_dying();
    }
};
}
