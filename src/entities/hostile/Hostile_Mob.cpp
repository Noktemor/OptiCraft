#include "mobs/Motion_Death.h"
#include "entities/items/Snowball_Contact.h"
#include "entities/hostile/Zombie_Fire_Contact.h"
#include "entities/hostile/Zombie_Weapon.h"
#include "world/enchanting/Armor_Wards.h"
#include <glm/gtc/matrix_transform.hpp>
#include "core/game/Difficulty_Rules.h"
#include "physics/Surface_Drag.h"
#include "world/blocks/Chainmail_Armor.h"
#include "physics/Slime_Landing.h"
#include "physics/Mob_Fall_World.h"
#include "physics/Mob_Web_Contact.h"
#include "entities/hostile/Spider_Climb.h"
#include "utils/logging/Logger.h"
#include "world/crafting/Hay_Bale.h"
#include "world/structures/Nether_Watch.h"
#include "world/structures/Marsh_Hut.h"
#include "core/game/Tick.h"
#include "entities/hostile/Hostile_Extras.h"
//
// Created by noktemor on 15.10.2026.
//
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Physics.h"
#include "utils/configs/Config_Player.h"
#include "entities/hostile/Hostile_Mob.h"
#include "entities/hostile/Skeleton_Fear.h"
#include "mobs/Skeleton_Riding_Pose.h"
#include "mobs/Bird_Raid_Rules.h"
#include "entities/hostile/Mine_Spinner.h"
#include "mobs/Skeleton_Bow.h"
#include "entities/effects/Environment_Damage.h"
#include "world/chunks/Chunk_Manager.h"
#include <algorithm>
#include <atomic>
#include <random>
#include <cstdlib>
#include <array>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace {
    constexpr float k_hitbox_margin = 0.1f;
    std::atomic_uint64_t next_contact_identity{1};
    unsigned choose_slime_children(unsigned tier)noexcept {
        if(!tier)return 0;
        if(std::getenv("OPTICRAFT_CMDFILE"))if(const char* value=std::getenv("OPTICRAFT_SLIME_SPLIT_SMOKE_COUNT"))
            if(value[0]>='2'&&value[0]<='4'&&value[1]=='\0')return unsigned(value[0]-'0');
        static thread_local std::mt19937 rng([]() noexcept {
            try{return static_cast<uint32_t>(std::random_device{}());}
            catch(...){return uint32_t(0x2e7249ab);}
        }());
        return Hostile_Extras::child_count(tier,std::uniform_int_distribution<unsigned>(0,2)(rng));
    }
}

const Hostile_Stats& hostile_stats(Hostile_Kind kind,unsigned tier) {
    static const Hostile_Stats zombie{
        "Zombie", "assets/mobs/zombie_voxel.glb",
        Config::min_zombie_count, Config::zombie_spawn_radius_min, Config::zombie_spawn_radius_max,
        Config::zombie_walk_speed, Config::zombie_run_speed, Config::zombie_detect_range,
        Config::zombie_width, Config::zombie_height, Config::zombie_max_health,
        Config::zombie_attack_damage, Config::zombie_attack_reach, Config::zombie_attack_cooldown,
        Config::zombie_invulnerable_seconds, Config::zombie_death_seconds,
        false,   // зомби не плавает — тонет
    };
    static const auto young_zombie=[]{
        auto s=zombie;
        s.label="Young Zombie";
        s.width*=Zombie_Variant::young_scale;s.height*=Zombie_Variant::young_scale;
        s.walk_speed*=Zombie_Variant::young_speed;s.run_speed*=Zombie_Variant::young_speed;
        s.attack_reach*=Zombie_Variant::young_reach;
        return s;
    }();
    static const auto dune_worn=[]{
        auto s=zombie;
        s.label="Dune Worn";
        s.model_path="assets/mobs/dune_worn.glb";
        s.min_count=0; // shares the natural zombie pool instead of a separate quota
        return s;
    }();
    static const Hostile_Stats skeleton{
        "Skeleton", "assets/mobs/skeleton_archer.glb",
        Config::min_skeleton_count, Config::skeleton_spawn_radius_min, Config::skeleton_spawn_radius_max,
        Config::skeleton_walk_speed, Config::skeleton_run_speed, Config::skeleton_detect_range,
        Config::skeleton_width, Config::skeleton_height, Config::skeleton_max_health,
        Config::skeleton_attack_damage, 16.f, Config::skeleton_attack_cooldown,
        Config::skeleton_invulnerable_seconds, Config::skeleton_death_seconds,
        false,   // скелет не плавает — тонет
    };
    static const Hostile_Stats scrapper{"Ember Scrapper", "assets/mobs/ember_scrapper.glb",
        0,0,0,1.25f,3.65f,16.0f,.43f,1.10f,12.f,3.f,1.40f,.95f,.35f,.72f,false};
    static const Hostile_Stats storm_rider{"Storm Rider","assets/mobs/storm_rider.glb",
        0,0,0,1.02f,3.11f,18.0f,.95f,2.66f,26.f,4.f,1.83f,1.45f,.4f,.95f,false};
    static const Hostile_Stats storm_omen{"Storm Omen","assets/mobs/storm_omen.glb",
        0,0,0,0,0,0,.92f,1.90f,1.f,0,0,0,.4f,.9f,false};
    static const auto rime_archer=[]{
        auto s=skeleton;
        s.label="Rime Archer";
        s.model_path="assets/mobs/rime_archer.glb";
        s.min_count=0; // shares the ordinary natural skeleton quota
        return s;
    }();
    static const Hostile_Stats spider{
        "Spider", "assets/mobs/spider.glb",
        Config::min_spider_count, Config::spider_spawn_radius_min, Config::spider_spawn_radius_max,
        Config::spider_walk_speed, Config::spider_run_speed, Config::spider_detect_range,
        Config::spider_width, Config::spider_height, Config::spider_max_health,
        Config::spider_attack_damage, Config::spider_attack_reach, Config::spider_attack_cooldown,
        Config::spider_invulnerable_seconds, Config::spider_death_seconds,
        false,   // паук не плавает — тонет
    };
    static const auto mine_spinner=[]{
        auto s=spider;
        s.label="Mine Spinner";
        s.model_path="assets/mobs/mine_spinner.glb";
        s.min_count=0; // only authored natural mine-web positions may spawn it
        s.walk_speed=1.f;s.run_speed=2.65f;s.detect_range=12.f;
        s.width*=Mine_Spinner::visual_scale;s.height*=Mine_Spinner::visual_scale;
        s.max_health=8.f;s.attack_damage=2.f;s.attack_reach=1.15f;s.attack_cooldown=1.08f;
        return s;
    }();
    static const Hostile_Stats spore_crawler{"Spore Crawler","assets/mobs/spore_crawler.glb",2,16,50,.9f,2.15f,18,1.8f,1.30f,20,0,2.5f,1,.4f,.8f,false};
    static const Hostile_Stats rift_scarab{"Rift Scarab","assets/mobs/rift_scarab.glb",1,16,50,1.25f,3.2f,24,1.7f,1.15f,32,6,2.2f,1,.4f,.8f,false};
    static const Hostile_Stats witch{"Witch","assets/mobs/witch.glb",1,16,50,1.0f,2.0f,18,.65f,1.95f,26,3,8.f,2.5f,.4f,.8f,false};
    static const Hostile_Stats slime{"Slime","assets/mobs/slime.glb",2,16,50,.8f,2.1f,12,.9f,.9f,12,3,1.35f,1,.4f,.6f,true};
    static const Hostile_Stats dusk_harrow{"Dusk Harrow","assets/mobs/dusk_harrow.glb",1,18,56,1.4f,3.35f,20,1.05f,1.55f,28,5,1.55f,1.15f,.4f,.85f,false};
    // Original Nether fauna. Five habitats and five distinguishable combat profiles.
    static const Hostile_Stats emberback{"Emberback","assets/mobs/nether_emberback.glb",2,18,52,.72f,1.75f,17,1.45f,1.65f,42,7,1.85f,1.55f,.40f,1.0f,false};
    static const Hostile_Stats bloodroot_fang{"Bloodroot Fang","assets/mobs/nether_bloodroot_fang.glb",2,18,52,1.2f,3.2f,15,1.25f,1.38f,28,5,1.75f,.95f,.40f,.8f,false};
    static const Hostile_Stats azure_phantom{"Azure Phantom","assets/mobs/nether_azure_phantom.glb",1,18,54,1.45f,3.0f,21,.95f,1.85f,24,4,1.65f,.9f,.40f,.8f,false};
    static const Hostile_Stats echo_wailer{"Echo Wailer","assets/mobs/nether_echo_wailer.glb",2,18,55,1.0f,2.3f,25,.72f,1.92f,22,3,15.5f,2.35f,.40f,.8f,false};
    static const Hostile_Stats basalt_hopper{"Basalt Hopper","assets/mobs/nether_basalt_hopper.glb",2,18,52,.9f,3.4f,19,1.25f,1.25f,30,6,1.7f,1.1f,.40f,.85f,false};
    static const Hostile_Stats heathwatch_weaver{"Heathwatch Weaver","assets/mobs/heathwatch_weaver.glb",0,0,0,.64f,2.05f,14.f,.72f,1.72f,24.f,4.f,Heathwatch_Weaver::cast_range,3.5f,.4f,.8f,false};
    static const Hostile_Stats heathwatch_guard{"Forest Guard","assets/mobs/heathwatch_guard.glb",0,0,0,.85f,3.05f,17.f,.76f,1.76f,24.f,6.f,1.72f,1.20f,.40f,.80f,false};
    static const Hostile_Stats heathwatch_wisp{"Rune Wisp","assets/mobs/heathwatch_wisp.glb",0,0,0,1.0f,Heathwatch_Wisp::approach_speed,12.f,.42f,.55f,6.f,3.f,Heathwatch_Wisp::attack_range,1.2f,.25f,.4f,false};
    static const Hostile_Stats borer{"Stone Borer","assets/mobs/stone_borer.glb",0,0,0,1.65f,2.8f,10.f,.58f,.33f,6.f,2.f,.95f,.95f,.35f,.55f,false};
    static const auto medium=[] {auto s=slime;s.width*=.68f;s.height*=.68f;s.max_health=6;s.attack_damage=2;s.attack_reach=.95f;return s;}();
    static const auto small=[] {auto s=slime;s.width*=.42f;s.height*=.42f;s.max_health=3;s.attack_damage=0;s.attack_reach=.65f;return s;}();
    switch (kind) {
        case Hostile_Kind::SporeCrawler:return spore_crawler;
        case Hostile_Kind::RiftScarab:return rift_scarab;
        case Hostile_Kind::Witch:return witch;
        case Hostile_Kind::DuskHarrow:return dusk_harrow;
        case Hostile_Kind::Emberback:return emberback;
        case Hostile_Kind::BloodrootFang:return bloodroot_fang;
        case Hostile_Kind::AzurePhantom:return azure_phantom;
        case Hostile_Kind::EchoWailer:return echo_wailer;
        case Hostile_Kind::BasaltHopper:return basalt_hopper;
        case Hostile_Kind::HeathwatchWeaver:return heathwatch_weaver;
        case Hostile_Kind::HeathwatchWisp:return heathwatch_wisp;
        case Hostile_Kind::HeathwatchGuard:return heathwatch_guard;
        case Hostile_Kind::StoneBorer:return borer;
        case Hostile_Kind::Slime:return tier==0?small:tier==1?medium:slime;
        case Hostile_Kind::DuneWorn: return dune_worn;
        case Hostile_Kind::RimeArcher: return rime_archer;
        case Hostile_Kind::Skeleton: return skeleton;
        case Hostile_Kind::MineSpinner:return mine_spinner;
        case Hostile_Kind::EmberScrapper:return scrapper;
        case Hostile_Kind::StormRider:return storm_rider;
        case Hostile_Kind::StormOmen:return storm_omen;
        case Hostile_Kind::Spider: return spider;
        case Hostile_Kind::Zombie: return Zombie_Variant::is_young(kind,tier)?young_zombie:zombie;
        default: return zombie;
    }
}

Hostile_Mob::Hostile_Mob(Hostile_Kind kind, std::string name, const glm::vec3& spawn_position,unsigned tier, bool roll_equipment)
    : m_kind(kind), m_contact_identity(next_contact_identity.fetch_add(1,std::memory_order_relaxed)), m_variant_tier(std::min(tier,2u)), m_name(std::move(name)), m_rng(std::random_device{}()) {
    m_health = stats().max_health;
    m_effects.set_timed_immunity(poison_immune_hostile(kind),undead_hostile(kind));
    m_mob.set_position(spawn_position);
    std::uniform_real_distribution<float> t(0.5f, 4.0f);
    m_state_timer = t(m_rng);
    std::uniform_real_distribution<float> a(0.0f, 6.2831853f);
    const float angle = a(m_rng);
    m_walk_direction = glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
    m_mob.set_anthropomorphic(m_kind==Hostile_Kind::Zombie||m_kind==Hostile_Kind::DuneWorn||
        skeleton_archer(m_kind)||m_kind==Hostile_Kind::Witch||m_kind==Hostile_Kind::EmberScrapper);
    if (roll_equipment) roll_spawn_equipment();
}

bool Hostile_Mob::boat_eligible()const noexcept {
    return !m_dying&&!m_boat_id&&!m_compound_id&&!m_web_mount&&!m_web_riding&&!m_bird_riding&&
        !m_skeleton_wake.active()&&!m_watch_post&&!m_marsh_home&&!m_village_rally&&
        boat_kind(m_kind,m_variant_tier);
}
bool Hostile_Mob::seat_in_boat(uint64_t id,glm::vec3 feet,float yaw)noexcept{
    if(!id||m_dying||(!m_boat_id&&!boat_eligible())||(m_boat_id&&m_boat_id!=id))return false;
    if(!m_boat_id){
        if(m_kind==Hostile_Kind::Witch){
            // The original art is unrigged. Swap only the shared render asset;
            // the exact hostile, its effects and potion timers stay untouched.
            try{
                Mob seated;
                if(!seated.load("assets/mobs/witch_boat.glb"))return false;
                m_boat_standing_asset=m_mob.model_asset();
                m_mob.use_model_asset(seated.model_asset());
            }catch(...){return false;}
        }else if(boat_humanoid()&&!m_mob.set_boat_riding_pose(true,skeleton_archer(m_kind)))return false;
        m_boat_id=id;m_natural_idle=0;m_windup.cancel();m_navigation_agent.reset();m_door_breach.clear();
        m_walking=false;play_clip("Idle");
    }
    m_knockback=glm::vec3(0);m_vertical_velocity=0;m_on_ground=false;m_fall.clear();
    m_mob.set_position(feet);m_mob.set_yaw_degrees(yaw);return true;
}
void Hostile_Mob::leave_boat(glm::vec3 feet)noexcept{
    m_boat_id=0;
    if(m_boat_standing_asset){m_mob.use_model_asset(m_boat_standing_asset);m_boat_standing_asset.reset();}
    else if(boat_humanoid())m_mob.set_boat_riding_pose(false,skeleton_archer(m_kind));
    m_knockback=glm::vec3(0);m_vertical_velocity=0;m_on_ground=false;m_fall.clear();
    m_windup.cancel();m_navigation_agent.reset();m_mob.set_position(feet);play_clip("Idle");
}

bool Hostile_Mob::can_strike_villager()const noexcept{
    return m_kind==Hostile_Kind::Zombie&&!m_dying&&m_attack_cooldown==0&&!m_windup.remaining;
}

void Hostile_Mob::record_villager_strike(){
    m_attack_cooldown=std::max(1u,Tick::cooldown_ticks(stats().attack_cooldown));
    if(m_mob.has_animation("Attack"))m_mob.play_animation("Attack",false);
}

bool Hostile_Mob::load_model() {
    const bool ok = m_mob.load(stats().model_path);
    if(m_kind==Hostile_Kind::Slime)m_mob.set_scale(Hostile_Extras::slime_scale(m_variant_tier));
    if(young_zombie())m_mob.set_scale(Zombie_Variant::young_scale);
    if(m_kind==Hostile_Kind::MineSpinner)m_mob.set_scale(Mine_Spinner::visual_scale);
    if(m_kind==Hostile_Kind::EmberScrapper)m_mob.set_scale(Bird_Riding_Pose::scale);
    if(ok&&skeleton_archer(m_kind)){
        m_bow_joints={m_mob.bone_index("Bow"),m_mob.bone_index("Bowstring_Pull")};
        if(m_bow_joints[0]<0||m_bow_joints[1]<0)return false;
        m_archer_bow=std::make_unique<Mob>();
        if(!m_archer_bow->load("assets/items/recurve_bow.glb")||!m_archer_bow->has_animation("Draw"))return false;
    }
    if (ok && m_mob.has_animation("Idle")) m_mob.play_animation("Idle");
    if(ok)refresh_held_weapon();
    return ok;
}

namespace {
Block_Types hostile_armor_choice(std::mt19937& rng, Mob_Equipment_Slot slot) {
    const auto pick=[&](const auto& pool){
        std::uniform_int_distribution<std::size_t> pick_index(0, pool.size()-1);
        return pool[pick_index(rng)];
    };
    std::uniform_real_distribution<float> quality(0.0f, 1.0f);
    const float q = quality(rng);
    if(q>=.70f&&q<.80f)return Chainmail_Armor::for_slot(slot);
    switch (slot) {
        case Mob_Equipment_Slot::Helmet:
            if (q < 0.45f) return Block_Types::Leather_Helmet;
            if (q < 0.70f) return Block_Types::Gold_Helmet;
            if (q < 0.93f) return Block_Types::Iron_Helmet;
            return Block_Types::Diamond_Helmet;
        case Mob_Equipment_Slot::Chestplate:
            if (q < 0.45f) return Block_Types::Leather_Chestplate;
            if (q < 0.70f) return Block_Types::Gold_Chestplate;
            if (q < 0.93f) return Block_Types::Iron_Chestplate;
            return Block_Types::Diamond_Chestplate;
        case Mob_Equipment_Slot::Leggings:
            if (q < 0.45f) return Block_Types::Leather_Leggings;
            if (q < 0.70f) return Block_Types::Gold_Leggings;
            if (q < 0.93f) return Block_Types::Iron_Leggings;
            return Block_Types::Diamond_Leggings;
        case Mob_Equipment_Slot::Boots:
            if (q < 0.45f) return Block_Types::Leather_Boots;
            if (q < 0.70f) return Block_Types::Gold_Boots;
            if (q < 0.93f) return Block_Types::Iron_Boots;
            return Block_Types::Diamond_Boots;
        default: return Block_Types::Air;
    }
}
}

bool Hostile_Mob::set_bird_riding(bool mounted) noexcept {
    if(m_bird_riding==mounted)return true;
    if(m_kind!=Hostile_Kind::EmberScrapper||!m_mob.set_bird_riding_pose(mounted))return false;
    m_bird_riding=mounted;
    m_navigation_agent.reset();m_vertical_velocity=0.f;m_on_ground=false;
    if(!mounted)m_windup.cancel();
    return true;
}

bool Hostile_Mob::burns_in_daylight() const {
    return m_kind == Hostile_Kind::Zombie || skeleton_archer(m_kind)||m_kind==Hostile_Kind::EmberScrapper;
}

const Item_Stack* Hostile_Mob::held_weapon()const noexcept{
    const auto* gear=equipment();
    if(m_kind!=Hostile_Kind::Zombie||!gear)return nullptr;
    const auto& item=gear->get(Mob_Equipment_Slot::MainHand);
    return !item.is_empty()&&Zombie_Weapon::supported(item.type)?&item:nullptr;
}
float Hostile_Mob::attack_power()const{
    const auto* held=held_weapon();
    return held?Zombie_Weapon::damage(stats().attack_damage,held->type,held->enchant_sharpness):stats().attack_damage;
}
void Hostile_Mob::roll_spawn_weapon(int difficulty){
    if(m_kind!=Hostile_Kind::Zombie||held_weapon())return;
    const auto type=Zombie_Weapon::natural(std::uniform_int_distribution<unsigned>(0,99)(m_rng),
                                          std::uniform_int_distribution<unsigned>(0,2)(m_rng),difficulty);
    if(type!=Block_Types::Air&&m_mob.equip(Mob_Equipment_Slot::MainHand,{type,1}))refresh_held_weapon();
}
void Hostile_Mob::refresh_held_weapon()noexcept{
    const auto* item=held_weapon();
    if(!item){m_held_weapon.reset();m_held_weapon_type=Block_Types::Air;m_weapon_joint=-1;return;}
    if(m_held_weapon&&m_held_weapon_type==item->type)return;
    m_held_weapon.reset();m_held_weapon_type=Block_Types::Air;
    if(!m_mob.is_loaded())return;
    try{
        m_weapon_joint=m_mob.bone_index("Right_Arm");
        if(m_weapon_joint<0)return;
        auto visual=std::make_unique<Mob>();
        if(!visual->load(Zombie_Weapon::model(item->type)))return;
        m_held_weapon=std::move(visual);m_held_weapon_type=item->type;
    }catch(...){m_held_weapon.reset();m_weapon_joint=-1;}
}
std::optional<glm::mat4> Hostile_Mob::held_weapon_pose()const{
    if(!m_held_weapon||m_weapon_joint<0)return {};
    glm::mat4 joint;
    if(!m_mob.sample_joint_transforms(std::span{&m_weapon_joint,1},m_mob.animation_time(),
       m_mob.get_position(),m_mob.get_yaw_degrees(),std::span{&joint,1}))return {};
    // Arm origin is its shoulder; the grip sits at the end of the actual arm.
    return glm::rotate(glm::translate(joint,glm::vec3(0.f,-.54f,.13f)),glm::radians(90.f),glm::vec3(1,0,0));
}

bool Hostile_Mob::roll_burning_contact(int difficulty) {
    if(m_kind!=Hostile_Kind::Zombie||m_dying||held_weapon()||
       !(daylight_fire()||m_effects.ember_burning()))return false;
    return Zombie_Fire_Contact::eligible(true,true,true,true,difficulty,
        std::uniform_int_distribution<unsigned>(0,99)(m_rng));
}

bool Hostile_Mob::has_sun_protection() const {
    const Mob_Equipment* eq = m_mob.equipment();
    return eq && !eq->get(Mob_Equipment_Slot::Helmet).is_empty();
}

int Hostile_Mob::armor_points() const {
    const Mob_Equipment* eq = m_mob.equipment();
    if (!eq) return 0;
    int points = 0;
    for (Mob_Equipment_Slot slot : {Mob_Equipment_Slot::Helmet, Mob_Equipment_Slot::Chestplate,
                                    Mob_Equipment_Slot::Leggings, Mob_Equipment_Slot::Boots}) {
        const Item_Stack& item = eq->get(slot);
        if (item.is_empty()) continue;
        points += std::max(0, get_block_props(item.type).armor_points);
    }
    return points;
}

void Hostile_Mob::roll_spawn_equipment() {
    if (!(m_kind == Hostile_Kind::Zombie || m_kind == Hostile_Kind::Skeleton)) return;
    std::uniform_real_distribution<float> chance(0.0f, 1.0f);
    const float helmet_chance = m_kind == Hostile_Kind::Skeleton ? 0.24f : 0.18f;
    const float chest_chance = 0.12f;
    const float legs_chance = 0.10f;
    const float boots_chance = 0.08f;
    for (const auto [slot, threshold] : std::array<std::pair<Mob_Equipment_Slot, float>, 4>{
             std::pair{Mob_Equipment_Slot::Helmet, helmet_chance},
             std::pair{Mob_Equipment_Slot::Chestplate, chest_chance},
             std::pair{Mob_Equipment_Slot::Leggings, legs_chance},
             std::pair{Mob_Equipment_Slot::Boots, boots_chance}}) {
        if (chance(m_rng) <= threshold) {
            m_mob.equip(slot, Item_Stack{hostile_armor_choice(m_rng, slot), 1});
        }
    }
}

void Hostile_Mob::play_clip(const char* name, bool loop) {
    if (m_mob.has_animation(name)) m_mob.play_animation(name, loop);
}

void Hostile_Mob::set_walking(bool walking) {
    m_walking = walking;
    if (walking) {
        std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
        const float angle = angle_dist(m_rng);
        m_walk_direction = glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
        m_wander_target = m_mob.get_position() + m_walk_direction * 7.0f;
        m_mob.set_yaw_degrees(glm::degrees(std::atan2(m_walk_direction.x, m_walk_direction.z)));
    }
    play_clip(walking ? "Walk" : "Idle");
}

void Hostile_Mob::alert(const glm::vec3& player_position) {
    if (m_dying||m_skeleton_wake.active()||lightning_calm()) return;
    m_memory_timer = Config::hostile_memory_seconds;
    m_target_position = player_position;
}

bool Hostile_Mob::collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const {
    constexpr float epsilon = 0.001f;
    const Hostile_Stats& s = stats();
    float half_x=s.width*.5f,half_z=half_x;
    if(m_kind==Hostile_Kind::StormRider){
        // Match the forward length of the one spectral mount/rider model.
        const float yaw=glm::radians(m_mob.get_yaw_degrees());
        const float x=std::abs(std::cos(yaw)),z=std::abs(std::sin(yaw));
        half_x=.49f*x+1.055f*z;half_z=.49f*z+1.055f*x;
    }
    const int min_x = static_cast<int>(std::floor(position.x - half_x + epsilon));
    const int max_x = static_cast<int>(std::floor(position.x + half_x - epsilon));
    const int min_y = static_cast<int>(std::floor(position.y + epsilon));
    const int max_y = static_cast<int>(std::floor(position.y + s.height - epsilon));
    const int min_z = static_cast<int>(std::floor(position.z - half_z + epsilon));
    const int max_z = static_cast<int>(std::floor(position.z + half_z - epsilon));
    for (int y = min_y; y <= max_y; ++y)
        for (int z = min_z; z <= max_z; ++z)
            for (int x = min_x; x <= max_x; ++x)
                {const auto c=chunk_manager.get_chunk_coords_for_world(x,y,z);
                 if(!chunk_manager.is_chunk_loaded(c.x,c.y,c.z)||Bed_Collision::solid(chunk_manager,x,y,z,position,half_x,half_z,s.height))return true;}
    if(m_bird_riding){
        const auto lo=glm::ivec3(glm::floor(position+glm::vec3(-Bird_Raid::carrier_radius,-Bird_Riding_Pose::seat_lift+epsilon,-Bird_Raid::carrier_radius)));
        const auto hi=glm::ivec3(glm::floor(position+glm::vec3(Bird_Raid::carrier_radius,Bird_Raid::top_from_seat-epsilon,Bird_Raid::carrier_radius)));
        for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
            const auto c=chunk_manager.get_chunk_coords_for_world(x,y,z);
            if(!chunk_manager.is_chunk_loaded(c.x,c.y,c.z)||get_block_props(chunk_manager.get_block_world(x,y,z)).is_solid)
                return true;
        }
    }
    if(m_web_mount){
        // A conservative yaw-independent envelope for the seat. The spider
        // keeps its ordinary lower collision; unloaded space is never traversed.
        constexpr float side=1.06f;
        const auto lo=glm::ivec3(glm::floor(position+glm::vec3(-side,Skeleton_Riding_Pose::seat_lift+epsilon,-side)));
        const auto hi=glm::ivec3(glm::floor(position+glm::vec3(side,Skeleton_Riding_Pose::seat_lift+
            hostile_stats(Hostile_Kind::Skeleton).height+.04f-epsilon,side)));
        for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
            const auto c=chunk_manager.get_chunk_coords_for_world(x,y,z);
            if(!chunk_manager.is_chunk_loaded(c.x,c.y,c.z)||get_block_props(chunk_manager.get_block_world(x,y,z)).is_solid)
                return true;
        }
    }
    return false;
}

bool Hostile_Mob::settle_skeleton(Skeleton_Wake::Rest pose,float yaw,const Chunk_Manager& chunks){
    if(m_kind!=Hostile_Kind::Skeleton||m_dying||pose==Skeleton_Wake::Rest::None||
       !fits_at(get_position(),chunks)||!m_mob.set_skeleton_rest(pose))return false;
    const float previous=m_mob.get_yaw_degrees();
    m_mob.set_yaw_degrees(yaw);
    const auto at=get_position();
    glm::vec3 lo,hi;compute_hitbox(lo,hi);
    const auto low=glm::ivec3(glm::floor(lo+glm::vec3(.067f,.085f,.067f)));
    const auto high=glm::ivec3(glm::floor(hi-glm::vec3(.067f,.04f,.067f)));
    const int base=int(std::floor(at.y-.08f));
    bool suitable=low.y>base;
    const auto read=[&](int x,int y,int z)->std::optional<Block_Types>{
        const auto key=chunks.get_chunk_coords_for_world(x,y,z);
        if(y<Config::world_min_y||y>Config::world_max_y||!chunks.is_chunk_loaded(key.x,key.y,key.z))return {};
        return chunks.get_block_world(x,y,z);
    };
    for(int x=low.x;x<=high.x&&suitable;++x)for(int z=low.z;z<=high.z&&suitable;++z){
        const auto floor=read(x,base,z);
        if(!floor||!get_block_props(*floor).is_solid){suitable=false;break;}
        for(int y=low.y;y<=high.y;++y){
            const auto cell=read(x,y,z);
            if(!cell||get_block_props(*cell).is_solid||*cell==Block_Types::Water||*cell==Block_Types::Lava){
                suitable=false;break;
            }
        }
    }
    bool stowed=false;
    const float facing=glm::radians(yaw);
    const bool lying=pose==Skeleton_Wake::Rest::Lying;
    const std::array<glm::vec2,3> offsets=lying
        ?std::array{glm::vec2(.51f,-.31f),glm::vec2(.52f,-.15f),glm::vec2(.61f,-.33f)}
        :std::array{glm::vec2(.53f,.27f),glm::vec2(.57f,.08f),glm::vec2(.47f,.44f)};
    if(suitable)for(const auto offset:offsets){
        const auto floor_pose=Skeleton_Bow::floor_pose(at,facing,offset,lying);
        bool clear=true;
        for(float y:{-.45f,0.f,.45f})for(float z:{-.18f,.045f}){
            const auto spot=glm::ivec3(glm::floor(glm::vec3(floor_pose*glm::vec4(0.f,y,z,1.f))));
            const auto flat=read(spot.x,base,spot.z),space=read(spot.x,spot.y,spot.z);
            clear&=flat&&space&&get_block_props(*flat).is_solid&&*space==Block_Types::Air;
        }
        if(clear){m_bow_floor=floor_pose;m_bow_pickup={offset.x,offset.y,Skeleton_Bow::floor_height(lying)};stowed=true;break;}
    }
    if(!suitable||!stowed){m_mob.clear_skeleton_pose();m_mob.set_yaw_degrees(previous);return false;}
    m_skeleton_wake.arm(pose);
    m_windup.cancel();m_navigation_agent.reset();m_memory_timer=0.f;
    m_on_ground=true;m_vertical_velocity=0.f;m_knockback=glm::vec3(0.f);
    return true;
}

void Hostile_Mob::compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const {
    const Hostile_Stats& s = stats();
    const glm::vec3& p = m_mob.get_position();
    if(m_boat_id&&boat_humanoid()){
        const float half=std::max(s.width*.5f,.75f*m_mob.get_scale());
        out_min=p-glm::vec3(half,.03f,half);out_max=p+glm::vec3(half,body_height()+.1f,half);return;
    }
    const float half = s.width * 0.5f;
    out_min = glm::vec3(p.x - half, p.y, p.z - half);
    out_max = glm::vec3(p.x + half, p.y + s.height, p.z + half);
    glm::vec3 lo, hi;
    if (!m_mob.get_local_bounds(lo, hi)) {
        out_min -= glm::vec3(k_hitbox_margin);
        out_max += glm::vec3(k_hitbox_margin);
        return;
    }
    const float scale = m_mob.get_scale();
    const glm::mat4 rot = glm::rotate(glm::mat4(1.0f), glm::radians(m_mob.get_yaw_degrees()), glm::vec3(0.0f, 1.0f, 0.0f));
    glm::vec3 wmin(1e30f), wmax(-1e30f);
    for (int i = 0; i < 8; ++i) {
        const glm::vec3 corner((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z);
        const glm::vec3 w = glm::vec3(rot * glm::vec4(corner * scale, 1.0f)) + p;
        wmin = glm::min(wmin, w);
        wmax = glm::max(wmax, w);
    }
    out_min = wmin - glm::vec3(k_hitbox_margin);
    out_max = wmax + glm::vec3(k_hitbox_margin);
}

glm::vec3 Hostile_Mob::get_hitbox_min() const { glm::vec3 lo, hi; compute_hitbox(lo, hi); return lo; }
glm::vec3 Hostile_Mob::get_hitbox_max() const { glm::vec3 lo, hi; compute_hitbox(lo, hi); return hi; }

bool Hostile_Mob::take_drowning_damage(float amount,Death_Admission admission) {
    if (m_dying || amount <= 0.0f) return false;
    amount*=m_effects.damage_factor();
    if(m_health-amount<=0.f&&!admission())return false;
    m_health-=amount;
    m_hurt_flash_timer = 0.4f;
    if (m_health <= 0.0f) {
        m_split_pending=m_kind==Hostile_Kind::Slime&&m_variant_tier>0;
        m_split_children=uint8_t(m_split_pending?choose_slime_children(m_variant_tier):0u);
        m_dying = true;
        m_death_timer = 0.0f;
        m_knockback = glm::vec3(0.0f);
        return true;
    }
    return false;
}

bool Hostile_Mob::take_magic_damage(float amount,Death_Admission admission){
    if(!std::isfinite(amount)||amount<=0.f)return false;
    return take_drowning_damage(amount*magic_damage_factor(),admission);
}

bool Hostile_Mob::take_snowball_damage(float amount,glm::vec3 direction,Death_Admission admission){
    if(m_kind!=Hostile_Kind::Emberback||m_dying||m_invulnerable_timer>0.f||
       !std::isfinite(amount)||amount<=0.f)return false;
    const float before=m_health;
    const bool killed=take_drowning_damage(amount,admission);
    if(m_health<before){
        m_invulnerable_timer=stats().invulnerable_seconds;
        if(!killed)projectile_nudge(Snowball_Contact::impulse(direction,1.f));
    }
    return killed;
}

bool Hostile_Mob::take_damage(float amount, const glm::vec3& attacker_position, Death_Admission admission) {
    if (m_dying || amount <= 0.0f || m_invulnerable_timer > 0.0f) return false;
    amount*=m_effects.damage_factor();
    // Thick volcanic plates mitigate ordinary impacts and make the species
    // distinct from fast fragile Nether hunters without inventing equipment.
    if(m_kind==Hostile_Kind::Emberback)amount*=0.74f;
    const int armor = armor_points();
    if (armor > 0) amount *= std::max(0.20f, 1.0f - 0.04f * static_cast<float>(armor));
    // Generic protection is a second independent damage modifier, as for
    // player armor. Keep the hostile HP fractional, and do this before the
    // lethal admission so the transactional equipment reward stays correct.
    if (const auto* gear = equipment()) {
        int epf = 0;
        for (std::size_t i = Mob_Equipment::first_armor; i < gear->slots.size(); ++i) {
            const auto& item = gear->slots[i];
            if (!item.is_empty()) epf += std::clamp(int(item.enchant_protection), 0, Armor_Wards::max_rank);
        }
        amount *= float(Armor_Wards::denominator - Armor_Wards::cap_epf(epf)) / float(Armor_Wards::denominator);
    }
    if (m_health - amount <= 0.f && !admission()) return false;
    clear_revenge(); // a newly accepted direct attack chooses its own opponent
    m_health -= amount;
    m_invulnerable_timer = stats().invulnerable_seconds;
    m_hurt_flash_timer = 0.4f;

    glm::vec3 away = m_mob.get_position() - attacker_position;
    away.y = 0.0f;
    if (glm::length(away) < 0.001f) away = glm::vec3(1.0f, 0.0f, 0.0f);
    away = glm::normalize(away);
    const float impulse=m_kind==Hostile_Kind::Emberback?1.0f:3.0f;
    m_knockback = away * impulse;
    m_vertical_velocity = m_kind==Hostile_Kind::Emberback?1.7f:4.0f;
    m_on_ground = false;

    if (m_health <= 0.0f) {
        m_split_pending=m_kind==Hostile_Kind::Slime&&m_variant_tier>0;
        m_split_children=uint8_t(m_split_pending?choose_slime_children(m_variant_tier):0u);
        m_dying = true;
        m_death_timer = 0.0f;
        m_knockback = glm::vec3(0.0f);
        return true;
    }
    arm_stone_alarm();
    if(m_skeleton_wake.active()){
        m_skeleton_wake.request();
        m_target_position=attacker_position;
        m_memory_timer=Config::hostile_memory_seconds;
    }
    // Ударили — враг злится и бежит за обидчиком.
    m_windup.cancel();
    alert(attacker_position);
    if(m_kind==Hostile_Kind::RiftScarab||m_kind==Hostile_Kind::AzurePhantom)m_teleport_requested=true;
    return false;
}

Hostile_Result Hostile_Mob::update(float dt, const Chunk_Manager& chunk_manager, const Hostile_Context& context, Mob_Nav::System* nav,
                                   Death_Admission environmental_admission,bool defer_environmental_death) {
    Motion_Death motion;motion.begin(defer_environmental_death);
    const auto contact=[&](float amount){
        if(defer_environmental_death)motion.damage(*this,amount);
        else take_drowning_damage(amount,environmental_admission);
        return m_dying||motion.pending();
    };
    const auto death_result=[&]{m_windup.cancel();Hostile_Result r;r.environmental_death_amount=motion.take();return r;};
    const Hostile_Stats& s = stats();
    const bool tiny_slime=m_kind==Hostile_Kind::Slime&&m_variant_tier==0;
    const int regen_ticks = m_effects.update(dt);
    if (!m_dying && regen_ticks > 0) m_health = std::min(s.max_health, m_health + static_cast<float>(regen_ticks));
    if(const int poison=m_effects.take_poison_ticks();!m_dying&&poison>0&&m_health>1.f)m_health=std::max(1.f,m_health-float(poison)*magic_damage_factor());
    if (m_dying) {
        m_death_timer += dt;
        if(m_skeleton_wake.active())return {};
        const float fall_t = std::clamp(m_death_timer / (s.death_seconds * 0.75f), 0.0f, 1.0f);
        m_mob.set_roll_pivot_height(s.width * 0.5f);
        m_mob.set_roll_degrees(90.0f * fall_t * fall_t);
        m_mob.set_hurt_flash(0.8f);
        m_mob.update(dt);
        return {};
    }

    m_invulnerable_timer = std::max(0.0f, m_invulnerable_timer - dt);
    m_hurt_flash_timer = std::max(0.0f, m_hurt_flash_timer - dt);
    m_mob.set_hurt_flash(m_hurt_flash_timer / 0.4f);
    if (m_attack_cooldown > 0) --m_attack_cooldown;
    if(m_wisp_summon_cooldown)--m_wisp_summon_cooldown;

    // --- Память о преследовании --------------------------------------------------------
    // Игрок — цель, только если жив и враг может его трогать (паук — только ночью).
    if(m_lightning_profile>1&&--m_lightning_profile==1){clear_revenge();m_memory_timer=0.f;m_windup.cancel();m_navigation_agent.reset();}
    const bool player_ok = !lightning_calm()&&context.player_alive && context.player_targetable&&
        (!m_watch_post||Nether_Watch::in_bounds(*m_watch_post,context.player_position));
    if (!player_ok) {
        m_memory_timer = 0.0f;
    } else if (context.player_seen) {
        m_memory_timer = Config::hostile_memory_seconds;
        m_target_position = context.player_position;
    } else {
        m_memory_timer = std::max(0.0f, m_memory_timer - dt);
    }

    glm::vec3 position = m_mob.get_position();
    if(is_wisp()){
        using namespace Heathwatch_Wisp;
        if(!m_wisp_owner||!m_wisp_ticks||!--m_wisp_ticks){kill();return {};}
        Hostile_Result result;
        const auto delta=target(context.player_position)-position;
        const float dist=glm::length(delta);
        const bool seen=player_ok&&context.player_seen;
        const bool contact=seen&&dist<=attack_range;
        const auto hit=m_windup.advance(1u,contact,m_attack_cooldown,windup);
        if(hit==Mob_Combat::Windup::Step::Started)play_clip("Attack",false);
        else if(hit==Mob_Combat::Windup::Step::Hit){
            result.player_damage=static_cast<int>(std::ceil(m_effects.attack_damage(attack_power())));
            result.body_melee=true;m_attack_cooldown=recovery;
        }else if(!m_windup.remaining)play_clip("Fly");
        if(seen&&dist>.01f)m_mob.set_yaw_degrees(glm::degrees(std::atan2(delta.x,delta.z)));
        // No gravity or path ticket. Sweep this tiny body axis-by-axis in
        // already resident space; it cannot teleport across unloaded walls.
        glm::vec3 step=m_knockback*dt;
        if(seen&&!contact&&dist>.01f)step+=delta/std::max(dist,.01f)*approach_speed*m_effects.speed_factor()*dt;
        for(int axis=0;axis<3;++axis){
            glm::vec3 p=position;p[axis]+=step[axis];
            if(!collides_at(p,chunk_manager)&&!Liquid_Physics::sample(chunk_manager,p,s.height).body_in_liquid)position=p;
        }
        m_knockback*=std::max(0.f,1.f-7.f*dt);m_vertical_velocity=0.f;m_on_ground=false;
        m_mob.set_position(position);m_mob.update(dt);return result;
    }
    bool teleported=false;
    if(m_teleport_requested){m_teleport_requested=false;
        std::uniform_int_distribution<int> offset(-6,6);
        for(int k=0;k<6&&!teleported;++k){auto p=position+glm::vec3(offset(m_rng),0,offset(m_rng));
            p.y=std::floor(p.y+.05f);
            for(int y:{0,1,-1}){auto q=p+glm::vec3(0,y,0);const auto f=glm::ivec3(glm::floor(q-glm::vec3(0,.05f,0)));auto c=chunk_manager.get_chunk_coords_for_world(f.x,f.y,f.z);
                if(!chunk_manager.is_chunk_loaded(c.x,c.y,c.z)||!get_block_props(chunk_manager.get_block_world(f.x,f.y,f.z)).is_solid||collides_at(q,chunk_manager))continue;
                if(Liquid_Physics::sample(chunk_manager,q,s.height).body_in_liquid)continue;
                position=q; m_mob.set_position(q);m_knockback=glm::vec3(0);m_vertical_velocity=0;m_navigation_agent.reset();teleported=true;break;}
        }
    }
    // Вода: зомби и скелет тонут (can_swim = false), воздух тратится, пока голова под водой.
    const Liquid_Physics::Sample wet = Liquid_Physics::sample(chunk_manager, position, body_height());
    const bool ordinary_fall=(m_kind==Hostile_Kind::Zombie||m_kind==Hostile_Kind::Skeleton||m_kind==Hostile_Kind::Spider)&&
        !m_boat_id&&!m_compound_id&&!m_web_mount&&!m_web_riding&&!m_bird_riding&&!context.web_carried&&!m_skeleton_wake.active();
    if(!ordinary_fall||teleported||wet.body_in_liquid||(!m_on_ground&&Liquid_Physics::point_in_water(chunk_manager,position+glm::vec3(0,.05f,0))))
        m_fall.clear();
    else m_fall.observe(position.y);
    bool sunlight_now=false;
    if (burns_in_daylight()) {
        const glm::ivec3 head_pos = glm::ivec3(glm::floor(position + glm::vec3(0.0f, body_height() * 0.92f, 0.0f)));
        const uint8_t packed_light = chunk_manager.get_packed_light_world(head_pos.x, head_pos.y, head_pos.z);
        const float sky_light = static_cast<float>((packed_light >> 4) & 0x0F);
        const bool sun_exposed = context.allow_daylight_burning &&
            !wet.body_in_liquid && !wet.head_in_liquid && sky_light * std::clamp(context.daylight_strength, 0.0f, 1.0f) >= 12.0f;
        if (sun_exposed) {
            m_daylight_burn_progress += dt;
            while (m_daylight_burn_progress >= 1.0f) {
                m_daylight_burn_progress -= 1.0f;
                if(m_mob.absorb_sun_pulse())continue;
                if(contact(1.0f))return death_result();
                m_hurt_flash_timer = 0.4f;
            }
        } else {
            m_daylight_burn_progress = 0.0f;
        }
        m_daylight_fire=sun_exposed&&!has_sun_protection();
        sunlight_now=m_daylight_fire;
    }
    if (const int events = m_breath.tick_resident(dt, wet.head_resident, wet.head_in_liquid&&!m_effects.has(Status_Effect::Water_Breathing), Config::breath_max_seconds)) {
        if(contact(static_cast<float>(events) * Config::drown_damage))return death_result();
    }
    if(m_skeleton_wake.active()){
        const auto support=glm::ivec3(glm::floor(position-glm::vec3(0.f,.08f,0.f)));
        const auto ck=chunk_manager.get_chunk_coords_for_world(support.x,support.y,support.z);
        if(!chunk_manager.is_chunk_loaded(ck.x,ck.y,ck.z))return {};
        const bool steady=get_block_props(chunk_manager.get_block_world(support.x,support.y,support.z)).is_solid;
        if(!steady||wet.body_in_liquid){
            // A changing floor belongs to physics; do not suspend a body in midair.
            m_skeleton_wake.arm(Skeleton_Wake::Rest::None);
            m_mob.clear_skeleton_pose();
        }else{
            if(context.wake_requested)m_skeleton_wake.request();
            if(m_skeleton_wake.dormant())return {};
            // If a player added a ceiling, hold the pose before continuing.
            if(collides_at(position,chunk_manager))return {};
            m_skeleton_wake.tick(dt);
            if(m_skeleton_wake.active()){
                std::array<float,2> feet{};
                const float yaw=glm::radians(m_mob.get_yaw_degrees());
                const glm::vec3 right{std::cos(yaw),0.f,-std::sin(yaw)};
                const glm::vec3 forward{std::sin(yaw),0.f,std::cos(yaw)};
                for(int i=0;i<2;++i){
                    const auto q=glm::ivec3(glm::floor(position+(i==0?.145f:-.145f)*right+.16f*forward-
                        glm::vec3(0.f,.08f,0.f)));
                    const auto ck2=chunk_manager.get_chunk_coords_for_world(q.x,q.y,q.z);
                    if(chunk_manager.is_chunk_loaded(ck2.x,ck2.y,ck2.z)&&
                       get_block_props(chunk_manager.get_block_world(q.x,q.y,q.z)).is_solid)
                        feet[i]=float(q.y+1)-position.y;
                }
                m_mob.set_skeleton_rise(m_skeleton_wake.progress(),feet,m_bow_pickup);
            }else m_mob.clear_skeleton_pose();
            // The first combat tick is the next one, never the lifting tick.
            return {};
        }
    }
    if (wet.body_in_liquid) {
        m_vertical_velocity = Liquid_Physics::swim_vertical_velocity(wet, s.can_swim, false, m_vertical_velocity, dt);
    } else {
        m_vertical_velocity=Bird_Raid::fall_speed(std::max(Config::mob_max_fall_speed,m_vertical_velocity+Config::mob_gravity*dt),
                                                   m_bird_riding,false);
    }
    m_knockback *= std::exp(-6.0f * dt);
    if (glm::length(m_knockback) < 0.05f) m_knockback = glm::vec3(0.0f);

    glm::vec3 horizontal{0.0f};   // желаемая скорость по XZ
    int damage = 0;
    Hostile_Result out;out.teleport=teleported;
    bool hold_witch=false;
    if(m_kind==Hostile_Kind::Witch){
        using namespace Witch_Potion;
        Kind desired=Kind::None;
        if(m_witch_drink.ready()){
            const bool fire_resist=m_effects.has(Status_Effect::Fire_Resistance);
            const bool heat=!fire_resist&&(m_effects.ember_burning()||
                Environment_Damage::contact_body(chunk_manager,position,s.width*.5f,body_height(),m_effects)>0||
                Environment_Damage::magma_body(chunk_manager,position,s.width*.5f,body_height(),m_effects)>0);
            const auto delta=context.player_position-position;
            desired=choose({heat,wet.head_resident&&wet.head_in_liquid,
                context.player_seen&&player_ok&&glm::dot(delta,delta)>121.f,
                fire_resist,m_effects.has(Status_Effect::Water_Breathing),m_effects.has(Status_Effect::Speed),
                s.max_health-m_health});
        }
        const auto sip=m_witch_drink.tick(desired);hold_witch=sip.hold;
        if(sip.began!=Kind::None){
            out.drink_started=sip.began;m_navigation_agent.reset();
            if(m_mob.has_animation("Drink"))play_clip("Drink",false);else play_clip("Idle");
        }
        if(sip.completed!=Kind::None)try{
            switch(sip.completed){
                case Kind::Healing:m_health=std::min(s.max_health,m_health+heal);break;
                case Kind::Fire:m_effects.apply(Status_Effect::Fire_Resistance,fire_seconds,0);break;
                case Kind::Water:m_effects.apply(Status_Effect::Water_Breathing,water_seconds,0);break;
                case Kind::Speed:m_effects.apply(Status_Effect::Speed,speed_seconds,0);break;
                default:break;
            }
            out.drink_finished=sip.completed;
        }catch(const std::bad_alloc&){}
    }
    if(m_boat_id){
        // Seat owner controls all movement. Environmental damage and ordinary
        // combat cooldowns still run at the existing simulation cadence.
        const auto delta=context.player_position-position;
        const float distance2=delta.x*delta.x+delta.z*delta.z;
        const bool allowed=!tiny_slime&&!hold_witch&&player_ok&&context.player_seen&&distance2<=s.attack_reach*s.attack_reach&&
            std::abs(delta.y)<((skeleton_archer(m_kind)||m_kind==Hostile_Kind::Witch)?4.f:Config::hostile_attack_height_tolerance);
        const auto step=m_windup.advance(1u,allowed,m_attack_cooldown,Tick::cooldown_ticks(m_kind==Hostile_Kind::MineSpinner?.20f:.35f));
        if(step==Mob_Combat::Windup::Step::Started)play_clip("Attack",false);
        if(step==Mob_Combat::Windup::Step::Hit){
            m_attack_cooldown=skeleton_archer(m_kind)?
                (context.difficulty==Difficulty_Rules::hard?40u:60u)-Tick::cooldown_ticks(.35f):
                std::max(1u,Tick::cooldown_ticks(s.attack_cooldown));
            if(skeleton_archer(m_kind)||m_kind==Hostile_Kind::Witch)out.throw_potion=true;
            else{
                const float over_walk=std::max(0.f,context.player_speed-Config::player_move_speed);
                out.player_damage=int(std::ceil(m_effects.attack_damage(attack_power())*(1.f+over_walk*Config::mob_speed_bonus_per_speed)));
                out.body_melee=out.player_damage>0;
            }
        }else if(!m_windup.remaining&&m_mob.is_animation_finished())play_clip("Idle");
        m_vertical_velocity=0;m_knockback=glm::vec3(0);m_fall.clear();m_mob.update(dt);return out;
    }
    bool charging=false;
    if(m_kind==Hostile_Kind::SporeCrawler){const auto d=context.player_position-position;const float d2=glm::dot(d,d);
        const bool visible=player_ok&&context.player_seen;
        auto step=m_fuse.tick(visible&&d2<=2.5f*2.5f,visible&&d2<=3.5f*3.5f);
        charging=step!=Hostile_Rules::Fuse::Step::Idle;out.spore_charge=step==Hostile_Rules::Fuse::Step::Started;out.explode=step==Hostile_Rules::Fuse::Step::Detonate;
        if(charging)m_mob.set_hurt_flash(float(m_fuse.ticks%8)/8.f);
    }
    bool hold_weaver=false;
    if(m_kind==Hostile_Kind::HeathwatchWeaver){
        using namespace Heathwatch_Weaver;
        const auto supported=[&](glm::vec3 p){
            const auto floor=glm::ivec3(glm::floor(p-glm::vec3(0,.08f,0)));
            const auto below=Environment_Damage::resident_block(chunk_manager,floor.x,floor.y,floor.z);
            const auto open=Environment_Damage::resident_block(chunk_manager,floor.x,floor.y+1,floor.z);
            if(!below||!open)return false;
            const auto& props=get_block_props(*below);
            return props.is_solid&&props.shape==Block_Shape::None&&*open==Block_Types::Air;
        };
        const bool enabled=player_ok&&context.allow_daylight_burning&&!wet.body_in_liquid;
        const bool in_range=cast_distance(position,context.player_position);
        std::optional<glm::vec3> candidate;
        if(enabled&&context.player_seen&&in_range&&m_on_ground&&
           !m_heathwatch_cast.remaining&&m_heathwatch_cast.recovery<=1){
            const float y=std::floor(context.player_position.y-.08f)+1.f;
            const glm::vec3 mark{context.player_position.x,y,context.player_position.z};
            if(std::abs(y-context.player_position.y)<=.36f&&supported(mark))candidate=mark;
        }
        const bool still_supported=m_heathwatch_cast.remaining!=1||supported(m_heathwatch_cast.center);
        out.rune=m_heathwatch_cast.tick(enabled,candidate,still_supported,context.player_seen&&in_range,context.player_position);
        hold_weaver=m_heathwatch_cast.remaining||m_heathwatch_cast.impact||(enabled&&context.player_seen&&in_range);
        if(out.rune==Event::Marked){
            const auto d=*candidate-position;
            m_mob.set_yaw_degrees(glm::degrees(std::atan2(d.x,d.z)));
            play_clip("Attack",false);
        }else if(out.rune==Event::Hit){
            damage=static_cast<int>(std::ceil(m_effects.attack_damage(attack_power())));
        }else if(hold_weaver&&!m_heathwatch_cast.remaining)play_clip("Idle");
    }
    bool nav_jump = false;
    // A readable tell, followed by a fresh range/visibility check. No damage from memory.
    const auto ready_to_hit=[&](bool prey, bool valid) {
        // Tiny slimes may follow and collide but cannot start a damage
        // windup, even if strength or player-velocity bonuses are present.
        if(tiny_slime){m_windup.cancel();return false;}
        const auto step=m_windup.advance(prey?context.prey_token:1u,valid,m_attack_cooldown,
            Tick::cooldown_ticks((m_kind==Hostile_Kind::Spider||m_kind==Hostile_Kind::MineSpinner)?.20f:.35f));
        if(step==Mob_Combat::Windup::Step::Started) play_clip("Attack",false);
        if(step==Mob_Combat::Windup::Step::Hit) {
            m_attack_cooldown=skeleton_archer(m_kind)?
                (context.difficulty==Difficulty_Rules::hard?40u:60u)-Tick::cooldown_ticks(.35f):
                std::max(1u,Tick::cooldown_ticks(s.attack_cooldown));
            return true;
        }
        return false;
    };

    // Ordinary undead may seek a nearby resident roof when exposed. A
    // protected helmet, liquid, nighttime or a close combat threat preserves
    // the ordinary AI. Wolf fear and rider/boat owners retain priority.
    const bool sun_species=m_kind==Hostile_Kind::Zombie||m_kind==Hostile_Kind::Skeleton;
    const auto player_delta=context.player_position-position;
    const bool combat_close=context.player_seen&&context.player_targetable&&context.player_alive&&glm::dot(player_delta,player_delta)<9.f;
    const bool shelter_allowed=sun_species&&context.allow_daylight_burning&&Sun_Shelter::daylight(context.daylight_strength)&&
        !has_sun_protection()&&!wet.body_in_liquid&&!m_boat_id&&!m_compound_id&&!m_web_mount&&!m_web_riding&&!m_bird_riding&&!context.web_carried&&
        !m_skeleton_wake.active()&&!combat_close&&!context.wolf_threat;
    auto shade=[&](glm::vec3 p,bool require_floor){
        const auto head=glm::ivec3(glm::floor(p+glm::vec3(0,body_height()*.92f,0)));
        if(!Environment_Damage::resident_block(chunk_manager,head.x,head.y,head.z))return false;
        const unsigned sky=(chunk_manager.get_packed_light_world(head.x,head.y,head.z)>>4)&15u;
        if(Sun_Shelter::burns(sky,context.daylight_strength))return false;
        bool roof=false;
        for(int y=head.y;y<=head.y+Sun_Shelter::roof_height;++y){
            const auto b=Environment_Damage::resident_block(chunk_manager,head.x,y,head.z);
            if(!b)return false;
            const auto& block=get_block_props(*b);
            if(block.is_solid&&block.is_opaque){roof=true;break;}
        }
        if(!roof)return false;
        if(!require_floor)return true;
        const auto floor=glm::ivec3(glm::floor(p-glm::vec3(0,.05f,0)));
        const auto support=Environment_Damage::resident_block(chunk_manager,floor.x,floor.y,floor.z);
        return support&&get_block_props(*support).is_solid&&!collides_at(p,chunk_manager)&&
            !Liquid_Physics::sample(chunk_manager,p,body_height()).body_in_liquid;
    };
    bool hiding=false,sheltered_archer_attack=false;
    if(!shelter_allowed){
        if(m_sun_shelter.active){m_sun_shelter.reset();m_navigation_agent.reset();}
    }else{
        if(sunlight_now&&!m_sun_shelter.active)m_sun_shelter.start(position);
        if(m_sun_shelter.active){
            if(!sunlight_now&&shade(position,false)){
                if(!m_sun_shelter.sheltered){
                    m_sun_shelter.sheltered=true;m_sun_shelter.goal.reset();m_navigation_agent.reset();
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Undead sun] Sheltered");
                }
                hiding=true;horizontal=glm::vec3(0);
                // A sheltered archer can shoot from safety instead of
                // becoming harmless or stepping into sunlight to pursue.
                const float horizontal_range=glm::length(glm::vec2(player_delta.x,player_delta.z));
                sheltered_archer_attack=m_kind==Hostile_Kind::Skeleton&&player_ok&&context.player_seen&&
                    horizontal_range<=s.attack_reach&&std::abs(player_delta.y)<4.f;
                if(sheltered_archer_attack){
                    m_mob.set_yaw_degrees(glm::degrees(std::atan2(player_delta.x,player_delta.z)));
                    if(ready_to_hit(false,true))out.throw_potion=true;
                    else if(!m_windup.remaining&&m_mob.is_animation_finished())play_clip("Idle");
                }else play_clip("Idle");
            }else{
                if(m_sun_shelter.sheltered){m_sun_shelter.start(position);m_navigation_agent.reset();}
                if(m_sun_shelter.goal){
                    m_sun_shelter.timeout-=dt;
                    if(m_sun_shelter.timeout<=0.f||!shade(*m_sun_shelter.goal,true)){
                        m_sun_shelter.reject(position);m_navigation_agent.reset();
                    }
                }
                if(m_sun_shelter.search(position,dt,[&](glm::vec3 p){return shade(p,true);})){
                    m_navigation_agent.reset();
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Undead sun] Seeking shade");
                }
                if(m_sun_shelter.goal){
                    hiding=true;
                    auto d=*m_sun_shelter.goal-position;const float dy=d.y;d.y=0.f;
                    const float len=glm::length(d);
                    if(nav&&!(len<.75f&&std::abs(dy)<.2f)){
                        const auto steer=m_navigation_agent.steer(*nav,chunk_manager,dt,position,*m_sun_shelter.goal,s.width,s.height,Mob_Nav::Travel::Ground,0);
                        horizontal=steer.direction*s.run_speed;nav_jump=steer.jump;
                    }else if(len>.01f)horizontal=d*(std::min(s.run_speed,len/std::max(dt,.001f))/len);
                    if(glm::dot(horizontal,horizontal)>.001f){
                        m_mob.set_yaw_degrees(glm::degrees(std::atan2(horizontal.x,horizontal.z)));play_clip("Walk");
                    }else play_clip("Idle");
                }
            }
        }
    }
    if(hiding){if(!sheltered_archer_attack)m_windup.cancel();}
    else if(hold_witch){m_windup.cancel();}
    else if(hold_weaver){m_windup.cancel();}
    else if(charging){m_windup.cancel();play_clip("Idle");}
    else if(skeleton_archer(m_kind)&&context.wolf_threat&&!context.web_carried){
        // Cancel a bow tell before it can commit a ranged hit. The ordinary
        // collision, navigation, movement and daylight owners remain in use.
        m_windup.cancel();
        const auto away=Skeleton_Fear::escape(position,*context.wolf_threat);
        if(nav){
            const auto steer=m_navigation_agent.steer(*nav,chunk_manager,dt,position,
                position+away*Skeleton_Fear::escape_distance,s.width,s.height,Mob_Nav::Travel::Ground,0);
            horizontal=(glm::dot(steer.direction,steer.direction)>.001f?steer.direction:away)*s.run_speed;nav_jump=steer.jump;
        }else horizontal=away*s.run_speed;
        const auto facing=glm::dot(horizontal,horizontal)>.001f?horizontal:away;
        m_mob.set_yaw_degrees(glm::degrees(std::atan2(facing.x,facing.z)));
        play_clip("Walk");
    }
    else if (context.prey_valid) {
        // --- Охота на лошадь (пауки): идут за ней круглые сутки, игрока при этом не трогают -
        glm::vec3 to_prey = context.prey_position - position;
        to_prey.y = 0.0f;
        const float prey_dist = glm::length(to_prey);
        const glm::vec3 prey_dir = prey_dist > 0.001f ? to_prey / prey_dist : glm::vec3(0.0f);
        if (prey_dir != glm::vec3(0.0f)) {
            m_mob.set_yaw_degrees(glm::degrees(std::atan2(prey_dir.x, prey_dir.z)));
        }
        const glm::vec3 closest = glm::clamp(position + glm::vec3(0.0f, s.height * 0.5f, 0.0f),
                                             context.prey_min, context.prey_max);
        const float gap = glm::length(glm::vec2(closest.x - position.x, closest.z - position.z));
        const bool prey_reachable=gap<=s.attack_reach && std::abs(closest.y-(position.y+s.height*.5f))<=Config::hostile_attack_height_tolerance && context.prey_seen;
        if (prey_reachable) {
            if (ready_to_hit(true,true)) {
                out.hit_horse = true;
                out.horse_damage = m_effects.attack_damage(attack_power());
            } else if (!m_windup.remaining && !(m_mob.has_animation("Attack") && !m_mob.is_animation_finished())) {
                play_clip("Idle");
            }
        } else {
            m_windup.cancel();
            if (nav) {
                const auto steer=m_navigation_agent.steer(*nav,chunk_manager,dt,position,
                                                           context.prey_position,s.width,s.height,Mob_Nav::Travel::Ground,0);
                horizontal=steer.direction*s.run_speed;
                nav_jump=steer.jump;
            } else horizontal=prey_dir*s.run_speed;
            play_clip("Walk");
        }
    } else if (m_kind==Hostile_Kind::Zombie&&m_door_breach.target) {
        // The owner already proved a reachable closed door this tick. Stand
        // and strike rather than repeatedly attempting a navigation jump.
        m_windup.cancel();m_navigation_agent.reset();
        const auto d=glm::vec3(m_door_breach.target->lower)+glm::vec3(.5f,0,.5f)-position;
        m_mob.set_yaw_degrees(glm::degrees(std::atan2(d.x,d.z)));
        if(m_door_breach.elapsed<=dt+.001f||m_mob.is_animation_finished())play_clip("Attack",false);
    } else if (m_memory_timer > 0.0f) {
        // --- Погоня -----------------------------------------------------------------------
        glm::vec3 to_target = m_target_position - position;
        to_target.y = 0.0f;
        const float dist = glm::length(to_target);
        const glm::vec3 dir = dist > 0.001f ? to_target / dist : glm::vec3(0.0f);
        if (dir != glm::vec3(0.0f)) {
            m_mob.set_yaw_degrees(glm::degrees(std::atan2(dir.x, dir.z)));
        }

        const bool vertical_ok = std::abs(m_target_position.y - position.y) <= Config::hostile_attack_height_tolerance;
        if (m_kind!=Hostile_Kind::SporeCrawler && m_kind!=Hostile_Kind::HeathwatchWeaver && dist <= s.attack_reach && (vertical_ok||((m_kind==Hostile_Kind::Witch||skeleton_archer(m_kind)||m_kind==Hostile_Kind::EchoWailer)&&std::abs(m_target_position.y-position.y)<4.f)) && context.player_seen && player_ok) {
            // В упор: стоим и бьём по кулдауну.
            if (ready_to_hit(false,true)) {
                // Быстрый игрок получает больший удар: бонус от скорости сверх ходьбы, без потолка.
                const float over_walk = std::max(0.0f, context.player_speed - Config::player_move_speed);
                damage = static_cast<int>(std::ceil(m_effects.attack_damage(attack_power()) *
                    (1.0f + over_walk * Config::mob_speed_bonus_per_speed)));
                if(m_kind==Hostile_Kind::Witch||skeleton_archer(m_kind)||m_kind==Hostile_Kind::EchoWailer){damage=0;out.throw_potion=true;}
                else out.body_melee=damage>0;
            } else if (!m_windup.remaining && !(m_mob.has_animation("Attack") && !m_mob.is_animation_finished())) {
                // Замах доигран (или клипа Attack нет) — стоим на месте.
                play_clip("Idle");
            }
        } else {
            m_windup.cancel();
            // Бежим к игроку (или к последней точке, где его видели).
            if (!context.player_seen && dist < 0.8f &&
                ((m_kind!=Hostile_Kind::Spider&&m_kind!=Hostile_Kind::MineSpinner)||vertical_ok)) {
                // Пришли к последней известной точке, а игрока нет — теряем след.
                m_memory_timer = 0.0f;
            } else {
                // Asynchronous A* route from an immutable world snapshot.
                // The old random-strafe detour is only a fallback if navigation is unavailable.
                if (nav) {
                    const auto steer=m_navigation_agent.steer(*nav,chunk_manager,dt,position,
                                                               m_target_position,s.width,s.height,Mob_Nav::Travel::Ground,0);
                    horizontal=steer.direction*s.run_speed;
                    nav_jump=steer.jump;
                    if (glm::length(steer.direction)>0.05f)
                        m_mob.set_yaw_degrees(glm::degrees(std::atan2(steer.direction.x,steer.direction.z)));
                } else {
                    horizontal=dir*s.run_speed;
                }
                play_clip("Walk");
            }
        }
    } else if(m_watch_post||m_marsh_home||m_village_rally) {
        // Fall back to the garrison post instead of wandering out of the
        // structure or holding aggro after a player has left the watch.
        m_windup.cancel();
        const auto post=m_village_rally?Marsh_Hut::feet(*m_village_rally):
                        m_marsh_home?Marsh_Hut::feet(*m_marsh_home):*m_watch_post;
        const auto d=post-position;
        const float radius=m_marsh_home?.65f:1.55f;
        if(glm::dot(glm::vec2(d.x,d.z),glm::vec2(d.x,d.z))>radius*radius||
           ((m_marsh_home||m_village_rally)&&std::abs(d.y)>.6f)){
            if(nav){
                const auto steer=m_navigation_agent.steer(*nav,chunk_manager,dt,position,
                    post,s.width,s.height,Mob_Nav::Travel::Ground,0);
                horizontal=steer.direction*s.run_speed;
                nav_jump=steer.jump;
            }else if(std::abs(d.x)+std::abs(d.z)>.001f)horizontal=glm::normalize(glm::vec3(d.x,0,d.z))*s.run_speed;
            if(glm::dot(horizontal,horizontal)>.01f){
                m_mob.set_yaw_degrees(glm::degrees(std::atan2(horizontal.x,horizontal.z)));
                play_clip("Walk");
            }
        }else{
            m_navigation_agent.reset();
            play_clip("Idle");
        }
    } else {
        m_windup.cancel();
        // --- Блуждание -------------------------------------------------------------------
        m_state_timer -= dt;
        if (m_state_timer <= 0.0f) {
            std::uniform_real_distribution<float> idle_time(3.0f, 8.0f), walk_time(2.0f, 4.0f);
            set_walking(!m_walking);
            m_state_timer = m_walking ? walk_time(m_rng) : idle_time(m_rng);
        }
        if (m_walking) {
            if (nav) {
                const auto steer=m_navigation_agent.steer(*nav,chunk_manager,dt,position,
                                                           m_wander_target,s.width,s.height,Mob_Nav::Travel::Ground,4);
                horizontal=steer.direction*s.walk_speed;
                nav_jump=steer.jump;
                if (glm::length(steer.direction)>0.05f)
                    m_mob.set_yaw_degrees(glm::degrees(std::atan2(steer.direction.x,steer.direction.z)));
            } else horizontal=m_walk_direction*s.walk_speed;
        } else m_navigation_agent.reset();
    }

    if(m_kind==Hostile_Kind::DuskHarrow || m_kind==Hostile_Kind::BasaltHopper){
        if(m_hop_cooldown)--m_hop_cooldown;
        // Короткий читаемый прыжок выполняется только с земли и при прямой видимости цели.
        const auto d=context.player_position-position;const float d2=d.x*d.x+d.z*d.z;
        if(context.player_seen&&context.player_targetable&&m_on_ground&&m_memory_timer>0&&
           d2>9.f&&d2<70.f&&!m_hop_cooldown){
            m_vertical_velocity=7.f*m_effects.jump_factor();m_on_ground=false;
            m_hop_cooldown=70;out.hop=true;
            play_clip("Run");
        }
    }
    if(m_kind==Hostile_Kind::Slime){if(m_hop_cooldown)--m_hop_cooldown;
        if(m_on_ground&&glm::dot(horizontal,horizontal)>.01f){if(!m_hop_cooldown){m_vertical_velocity=5.2f*m_effects.jump_factor();m_on_ground=false;m_hop_cooldown=16;out.hop=true;}else horizontal=glm::vec3(0);}}
    if(context.web_carried){
        // Allow animation, daylight/drowning, status and the normal archer's
        // aim/cooldown above, but an actual mount owns seat translation.
        m_navigation_agent.reset();m_knockback=glm::vec3(0.f);
        m_vertical_velocity=0.f;m_on_ground=false;
        m_mob.update(dt);
        out.player_damage=damage;
        return out;
    }
    // Soft crowd steering from immutable pre-update positions, not pairwise physics.
    if(!m_windup.remaining && damage==0 && !out.hit_horse && glm::dot(horizontal,horizontal)>.01f)
        horizontal+=context.separation*(s.run_speed*.38f);
    horizontal += m_knockback;
    // В воде замедляется и сносится течением.
    horizontal = horizontal * Liquid_Physics::horizontal_drag(wet) * m_effects.speed_factor() * Surface_Drag::moving(chunk_manager,position,m_on_ground,horizontal) + wet.flow;
    const bool web_immune=m_kind==Hostile_Kind::Spider||m_kind==Hostile_Kind::MineSpinner;
    if(!web_immune)horizontal*=Mob_Web_Contact::horizontal_factor(chunk_manager,position,s.height);
    // Spider-only local climb intent. If the ground navigator cannot reach
    // an elevated target, approach it while ordinary resident collision
    // remains authoritative. A physical side face must still be proven.
    const bool climb_intent=web_immune&&!m_web_mount&&!wet.body_in_liquid&&
        (context.prey_valid||m_memory_timer>0.f)&&!m_windup.remaining&&damage==0&&!out.hit_horse;
    if(climb_intent&&glm::dot(horizontal,horizontal)<.001f){
        auto goal=(context.prey_valid?context.prey_position:m_target_position)-position;
        const float dy=goal.y;goal.y=0.f;
        if(dy>.45f&&glm::dot(goal,goal)>.0025f){
            horizontal=glm::normalize(goal)*s.run_speed*m_effects.speed_factor();
            m_mob.set_yaw_degrees(glm::degrees(std::atan2(horizontal.x,horizontal.z)));
            play_clip("Walk");
        }
    }


    // --- Физика: как у пассивных животных, с перепрыгиванием уступа при погоне -----------
    // Home movement must not cross a streaming hole. Do not create chunks to
    // keep a resident walking while the player is retreating.
    if(m_marsh_home||m_village_rally){
        const auto p=glm::ivec3(glm::floor(position+horizontal*dt));
        const auto c=chunk_manager.get_chunk_coords_for_world(p.x,p.y,p.z);
        if(!chunk_manager.is_chunk_loaded(c.x,c.y,c.z))horizontal=glm::vec3(0.f);
    }
    bool blocked = false;
    glm::vec3 blocked_drive{};
    glm::vec3 target = position;
    target.x += horizontal.x * dt;
    if (!collides_at(target, chunk_manager)) position.x = target.x;
    else if (std::abs(horizontal.x) > 0.01f) {blocked=true;blocked_drive.x=horizontal.x;}
    target = position;
    target.z += horizontal.z * dt;
    if (!collides_at(target, chunk_manager)) position.z = target.z;
    else if (std::abs(horizontal.z) > 0.01f) {blocked=true;blocked_drive.z=horizontal.z;}

    bool climbing=false;
    if(climb_intent&&blocked){
        const auto face=Spider_Climb::wall(position,s.width,s.height,blocked_drive,[&](glm::ivec3 p){
            const auto b=Environment_Damage::resident_block(chunk_manager,p.x,p.y,p.z);
            return b&&get_block_props(*b).is_solid&&get_block_props(*b).shape==Block_Shape::None;
        });
        if(face){
            const float rise=Spider_Climb::speed*m_effects.speed_factor()*dt;
            if(rise>0.f&&!collides_at(position+glm::vec3(0,rise,0),chunk_manager)){
                climbing=true;m_vertical_velocity=Spider_Climb::speed*m_effects.speed_factor();
                m_on_ground=false;m_fall.clear();
                m_mob.set_yaw_degrees(glm::degrees(std::atan2(float(face->x),float(face->z))));
                if(std::getenv("OPTICRAFT_CMDFILE")&&std::floor(position.y+rise)>std::floor(position.y))
                    LOG_INFO("[Spider] Climb level="+std::to_string(int(std::floor(position.y+rise))));
                play_clip("Walk");
            }
        }
    }
    if(web_immune)m_mob.set_pitch_degrees(climbing?-65.f:0.f);
    if (!climbing && (blocked || nav_jump) && m_on_ground && (m_memory_timer > 0.0f || context.prey_valid || m_watch_post || m_marsh_home || m_village_rally || hiding)) {
        m_vertical_velocity = 7.0f*m_effects.jump_factor();
        m_on_ground = false;
    }

    target = position;
    target.y += web_immune?m_vertical_velocity*dt:Mob_Web_Contact::vertical_delta(chunk_manager,position,s.height,dt,m_vertical_velocity,m_fall);
    std::optional<Hostile_Fall::Contact> landing;
    if(ordinary_fall&&!m_on_ground&&m_vertical_velocity<0.f){
        landing=Mob_Fall::world_contact(chunk_manager,position,target.y,s.width*.5f,
            [&](float y){return !collides_at({position.x,y,position.z},chunk_manager);});
    }
    if(landing){
        // Sweep the real crossed foot rows (never charge on an unavailable
        // chunk). Snap onto the proven support before environmental admission.
        position.y=landing->surface+Hostile_Fall::epsilon;
        m_mob.set_position(position);
        const bool immersed=wet.body_in_liquid||
            Liquid_Physics::point_in_water(chunk_manager,position+glm::vec3(0,.05f,0))||
            Liquid_Physics::sample(chunk_manager,position,s.height).body_in_liquid;
        int feather=0;
        if(const auto* gear=equipment())feather=gear->get(Mob_Equipment_Slot::Boots).enchant_feather_falling;
        Mob_Fall::record_farmland(m_fall,chunk_manager,*landing,position,!young_zombie(),immersed);
        const int amount=immersed?(m_fall.clear(),0):m_fall.land(landing->surface,landing->support,feather);
        const float rebound=immersed?0.f:Mob_Fall::rebound(landing->support,m_vertical_velocity);
        m_vertical_velocity=rebound;m_on_ground=rebound<=0.f;
        if(amount>0){
            if(contact(float(amount)))return death_result();
        }
    }else if (collides_at(target, chunk_manager)) {
        if (m_vertical_velocity < 0.0f) {m_on_ground = true;m_fall.clear();}
        m_vertical_velocity = 0.0f;
    } else {
        position.y = target.y;
        m_on_ground = false;
        if(ordinary_fall){
            if(Liquid_Physics::point_in_water(chunk_manager,position+glm::vec3(0,.05f,0))||
                Liquid_Physics::sample(chunk_manager,position,s.height).body_in_liquid)m_fall.clear();
            else m_fall.observe(position.y);
        }
    }

    m_mob.set_position(position);
    m_mob.update(dt);
    out.player_damage = damage;
    return out;
}

void Hostile_Mob::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient_intensity) const {
    m_mob.render(shader, view, projection, ambient_intensity);
    if(const auto held=held_weapon_pose())m_held_weapon->render_at(shader,view,projection,ambient_intensity,*held,"",0.f);
    if(!m_archer_bow)return;
    std::array<glm::mat4,2> sockets{};
    if(!m_mob.sample_joint_transforms(m_bow_joints,m_mob.animation_time(),m_mob.get_position(),
                                      m_mob.get_yaw_degrees(),sockets))return;
    const auto string=glm::inverse(sockets[0])*sockets[1][3];
    const float lift=m_skeleton_wake.active()?Skeleton_Bow::pickup(m_skeleton_wake.progress(),m_skeleton_wake.pose==Skeleton_Wake::Rest::Lying):1.f;
    const auto held=lift>=1.f?sockets[0]:Skeleton_Bow::blend(m_bow_floor,sockets[0],lift);
    m_archer_bow->render_at(shader,view,projection,ambient_intensity,held,"Draw",
                          lift>=1.f?Skeleton_Bow::pose_time(string.z):0.f);
}
