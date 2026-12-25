#include "mobs/village/Village_Play.h"
#pragma once
#include "mobs/village/Village_Seeds.h"
namespace Lingering_Potion { struct Cloud; }
#include "entities/effects/Ember_Arrow.h"
#include "world/logic/Piston_Entities.h"
#include "hud/Minimap.h"
// Village life simulation. Owned by Game, ticked with the existing mob navigation
// worker; all Chunk_Manager reads/writes happen on the gameplay thread.
#include "mobs/village/Village_Rules.h"
#include "mobs/village/Village_Trade_Stock.h"
#include "mobs/village/Village_Reputation.h"
#include "core/game/Lightning_Attraction.h"
#include "mobs/village/Villager_Curse.h"
#include "mobs/village/Guardian_Death_Loot.h"
#include "mobs/village/Snow_Refuge_Residents.h"
#include "entities/player/Inventory.h"
#include "mobs/Mob.h"
#include "world/fishing/Fishing_Item_Hook.h"
#include "mobs/Mob_Effect_Source.h"
#include "entities/effects/Status_Effects.h"
#include "physics/Liquid_Physics.h"
#include <glm/glm.hpp>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <memory>

namespace Entity_Cramming {class Snapshot;}
class Chunk_Manager;
class Crop_Manager;
class Shader;
class Inventory;
class Dropped_Item_Manager;
struct Archer_Arrow_Hit;
namespace Mob_Nav { class System; }

class Village_System {
public:
    struct Resident {
        Status_Effects effects;
        Villager_Curse::State curse;
        Liquid_Physics::Breath breath;
        uint64_t id=0;
        Mob mob;
        Village::Profession profession=Village::Profession::Unemployed;
        Village::Trade_Stock stock;
        Village::Reputation reputation;
        uint8_t food_points=0,wheat_reserve=0;
        Village_Seeds::Stock seeds;
        Village::Cell home{};
        Village::Cell job_site{};
        bool has_home=false,has_job=false;
        float age=600.0f,health=20.0f,breeding_cooldown=0.0f;
        float wander_timer=0.0f,panic_timer=0.0f,damage_cooldown=0.0f;
        float farmer_timer=0.f;
        glm::vec3 goal{0.0f},danger{0.0f};
        Mob_Nav::Agent navigation;
        glm::vec3 fishing_impulse{}; // transient, never serialized
        // Transient presentation/AI flag; the durable seat owns only this resident ID.
        std::shared_ptr<Mob_Model> boat_foot_model;
        bool aboard()const noexcept{return bool(boat_foot_model);}
        bool adult() const {return age>=180.0f;}
        bool alive() const {return health>0.0f;}
        bool cursed()const noexcept{return Villager_Curse::active(curse);}
    };
    struct Golem {
        Status_Effects effects;
        uint64_t id=0;
        Mob mob;
        glm::vec3 home{0.0f};
        float health=100.0f,attack_timer=0.0f,damage_cooldown=0.0f;
        float wander_timer=0.0f;
        glm::vec3 goal{0.0f};
        Mob_Nav::Agent navigation;
        glm::vec3 fishing_impulse{}; // transient, never serialized
        bool player_hostile=false;
        bool player_built=false,snow=false,unmasked=false;
        float width() const {return snow?.84f:1.2f;}
        float height() const {return snow?1.9f:2.75f;}
        float max_health() const {return snow?4.f:100.f;}
        float player_aggro_timer=0.0f;
        // Short ambient gesture, never saved and never owns an inventory item.
        float flower_probe=0.f,flower_remaining=0.f;
        uint64_t flower_child=0;
        std::shared_ptr<Mob_Model> flower_base_model;
        // Transient weather intent, not save data.
        bool storm_seeking=false,storm_sheltered=false;
        glm::ivec3 storm_origin{};
        size_t storm_cursor=0;
        float storm_retry=0.f,storm_timeout=0.f;
        std::optional<glm::vec3> storm_goal;
    };
    struct Tick_Result {
        int player_damage=0;
        unsigned recovered=0, paid_recovered=0;
        struct Snow_Shot {glm::vec3 origin,velocity;};
        std::vector<Snow_Shot> snow_shots;
        std::vector<std::pair<glm::vec3,Item_Stack>> farm_drops;
    };
    void clear();
    void set_trade_seed(uint32_t seed) noexcept {m_trade_seed=seed;}
    void set_trade_day(int32_t day,float time)noexcept{m_trade_day=day;m_trade_day_time=time;}
    bool spawn_egg_resident(glm::vec3 feet,const Chunk_Manager& chunks);
    uint64_t boat_candidate(glm::vec3 center,glm::vec3 seat,const Chunk_Manager&)const;
    bool seat_resident(uint64_t id,glm::vec3 seat,float heading);
    float boat_resident_scale(uint64_t id)const;
    bool release_boat_resident(uint64_t id,glm::vec3 feet);
    const Resident* boat_resident(uint64_t id)const noexcept;
    void stage_piston_entities(Piston_Entities::Transaction& tx);
    void visit_pressure_bodies(const std::function<void(glm::vec3,float)>& visit) const;
    unsigned damage_by_anvil(glm::ivec3 cell,int damage);
    std::optional<Fishing_Item_Hook::Contact> trace_fishing_living(glm::vec3 start,glm::vec3 travel,float cap,Chunk_Manager& chunks);
    std::optional<glm::vec3> hooked_living_center(uint64_t id,glm::vec3 eye,float reach,Chunk_Manager& chunks);
    bool reel_fishing_living(uint64_t id,glm::vec3 eye,float reach,Chunk_Manager& chunks);
    void append_cramming_bodies(Entity_Cramming::Snapshot&,const Chunk_Manager&)const;
    void damage_environment(const glm::vec3& center,Chunk_Manager& chunks,bool rainy=false,const Entity_Cramming::Snapshot* crowd=nullptr);
    size_t collect_guardian_rewards(Chunk_Manager& world,Dropped_Item_Manager& drops,bool mob_loot=true);
    unsigned collect_food(const glm::vec3& player,const Chunk_Manager& world,Dropped_Item_Manager& drops);
    Tick_Result tick(float dt,const glm::vec3& player,bool night,Chunk_Manager& world,
              Mob_Nav::System& nav,const std::vector<glm::vec3>& enemies,
              const std::function<bool(const glm::vec3&,float,float)>& damage_enemy,float player_visibility=1.f,
              Crop_Manager* crops=nullptr,bool player_targetable=true,bool thunder=false,bool mob_griefing=true);
    void render(const Shader& shader,const glm::mat4& view,const glm::mat4& projection,float ambient,
                class Effect_Particles* particles=nullptr, std::vector<Mob_Effect_Source>* sources=nullptr) const;
    float aim(const glm::vec3& eye,const glm::vec3& direction,float reach);
    // Pure nearest-body trace; the result uses the visual owner identity.
    Archer_Arrow_Hit trace_archer_arrow(glm::vec3 start,glm::vec3 direction,float reach) const;
    bool damage_archer_target(uint64_t target,float damage,glm::vec3 source);

    bool aim_is_cursed() const;
    bool use_cure_apple(Inventory& inventory,bool survival,std::string& feedback);
    enum class Iron_Repair_Result { No_Target, Handled, Repaired };
    Iron_Repair_Result repair_iron_golem(Inventory& inventory);
    enum class Mask_Result { No_Target, Handled, Removed, Broke_Tool };
    enum class Dispenser_Mask_Result { No_Target, Applied, Retry };
    Dispenser_Mask_Result shear_snow_guardian_at_dispenser(glm::ivec3 cell,Item_Stack& tool,Dropped_Item_Manager& drops);
    bool snowball_contact(glm::vec3 direction) noexcept;
    Mask_Result use_snow_guardian_shears(Inventory& inventory,bool survival,
        Dropped_Item_Manager& drops,std::string& feedback);
    enum class Zombie_Contact { None, Hit, Turned, Killed };
    Zombie_Contact zombie_contact(const Chunk_Manager& chunks,glm::vec3 position,glm::vec3 eye,float reach,float damage,int difficulty);
    struct Lightning_Result {unsigned transformed=0,damaged=0;};
    Lightning_Result lightning_strike(glm::vec3 center,float radius,int damage,Chunk_Manager& chunks,
        const std::function<bool(glm::vec3)>& admit_witch);
    std::optional<Lightning_Attraction::Candidate> lightning_conductor(glm::vec3 player,glm::vec3 reference,Chunk_Manager& chunks);
    unsigned hit_lightning_conductor(const Lightning_Attraction::Candidate&);
    // On right click, opens a stable resident by ID. Left click causes damage and alarm.
    bool interact(bool right,bool left,const glm::vec3& player,const Item_Stack& held,
                  bool survival,std::string& feedback,float projectile_damage=0.f,std::optional<Potion_Info> projectile_effect={},
                  const Status_Effects* attacker_effects=nullptr,Ember_Arrow::Ignition ignition={},bool beacon_mark=false,Chunk_Manager* world=nullptr,bool player_credited=true,bool critical_hit=false);
    void visit_cloud_targets(const std::function<void(glm::vec3,float,Status_Effects&)>& visit);
    int apply_instant_cloud(Lingering_Potion::Cloud& cloud,
        const std::function<bool(glm::vec3,glm::vec3)>& visible);
    int splash_potion(glm::vec3 center,float radius,const Potion_Info& potion,const std::function<bool(glm::vec3,glm::vec3)>& visible,int contact_damage=0);
    bool trade(int offer_index,Inventory& inventory,std::string& feedback,
               Inventory::Exchange_Observer observer=nullptr,void* context=nullptr,Dropped_Item_Manager* drops=nullptr,
               bool from_inputs=false,bool shift_output=false);
    bool trade_open() const {return m_open_trader!=0 && trader()!=nullptr;}
    void close_trade() {m_open_trader=0;m_trade_selection=-1;m_trade_scroll=0;}
    int trade_selection()const noexcept{return m_trade_selection;}
    unsigned trade_scroll()const noexcept{return m_trade_scroll;}
    void scroll_trade(int delta,unsigned total,unsigned visible)noexcept;
    bool select_trade(int index)noexcept;
    const Resident* trader() const;
    uint64_t trade_token(bool include_scroll=true)const noexcept;
    bool chart_trade_completed(unsigned slot)noexcept;
    const std::vector<Village::Home>& houses() const {return m_homes;}
    void minimap_positions(std::vector<Minimap::Marker>& out) const {
        for(const auto& r:m_residents)if(r->alive()&&!r->effects.has(Status_Effect::Invisibility)&&out.size()<4096)
            out.push_back({r->mob.get_position(),r->cursed()?0xda6f3du:0xffda45u,
                r->cursed()?"Duskbound Villager":"Villager",r->cursed()?Minimap::Kind::Hostile:Minimap::Kind::Passive});
        for(const auto& g:m_golems)if(g->health>0&&!g->effects.has(Status_Effect::Invisibility)&&out.size()<4096)out.push_back({g->mob.get_position(),g->player_hostile?0xff8b25u:0xffda45u,g->snow?"Snow Guardian":"Golem",g->player_hostile?Minimap::Kind::Hostile:Minimap::Kind::Passive});
    }
    bool night_watch_occupied(glm::vec3 street,glm::ivec2 centre,int radius,const Chunk_Manager&) const;
    size_t resident_count() const {return m_residents.size();}
    size_t play_pair_count() const noexcept {return m_play_count;}
    size_t golem_count() const {return m_golems.size();}
    bool assemble_golem(glm::vec3 feet,bool snow,const std::function<bool()>& consume_blocks);
    std::string serialize() const;
    void deserialize(const std::string& data);
    // Call when a known hostile hits a villager or a golem: nearby residents panic.
    void alert_at(const glm::vec3& location,const glm::vec3& attacker,bool death);
private:
    template<class Visit> bool visit_fishable(Visit&& visit);
    std::vector<std::unique_ptr<Resident>> m_residents;
    std::array<Village_Play::Pair,Village_Play::max_pairs> m_play_pairs{};
    size_t m_play_count=0;float m_play_probe=0.f; // short lived local AI only
    std::vector<std::unique_ptr<Golem>> m_golems;
    std::vector<Guardian_Death_Loot::Death> m_pending_guardian_deaths;
    std::vector<Village::Home> m_homes;
    Snow_Refuge_Residents::Ledger m_snow_rescues;
    uint64_t m_next_id=1,m_open_trader=0,m_aim_id=0;
    uint32_t m_trade_seed=0;
    double m_trade_clock=0;
    int32_t m_trade_day=0;
    float m_trade_day_time=.25f;
    uint64_t initial_trade_key(uint64_t id)const noexcept {
        const auto k=Village::trade_mix((uint64_t(m_trade_seed)<<32)^id);return k?k:1;
    }
    Village::Profession m_trade_profession=Village::Profession::Unemployed;
    int m_trade_selection=-1;
    unsigned m_trade_scroll=0;
    bool m_aim_golem=false;
    float m_scan_timer=1.0f,m_breed_timer=12.0f,m_spawn_timer=0.0f,m_golem_timer=2.0f;
    unsigned m_food_probe=0,m_gossip_probe=0;
    float m_food_share_timer=1.f;
    unsigned m_attack_cooldown=0;
    glm::vec3 m_last_scan{100000,0,100000};
    void discover_snow_resident(const glm::vec3& player,Chunk_Manager& world);
    void discover_homes(const glm::vec3& player,Chunk_Manager& world);
    void assign_homes_and_jobs(const glm::vec3& player,Chunk_Manager& world);
    void consider_birth(const glm::vec3& player,Chunk_Manager& world);
    void share_food(const glm::vec3& player,const Chunk_Manager& world);
    void share_reputation(const glm::vec3& player,const Chunk_Manager& world);
    void maintain_golems(const glm::vec3& player,Chunk_Manager& world);
    void update_child_play(float dt,bool disabled,glm::vec3 player,Chunk_Manager& world,const std::vector<glm::vec3>& enemies);
    void update_residents(float dt,bool night,Chunk_Manager& world,Mob_Nav::System& nav,glm::vec3 player,bool player_targetable,
                          const std::vector<glm::vec3>& enemies,Crop_Manager* crops,Tick_Result& result);
    int update_golems(float dt,const glm::vec3& player,Chunk_Manager& world,Mob_Nav::System& nav,
                       const std::vector<glm::vec3>& enemies,
                       const std::function<bool(const glm::vec3&,float,float)>& damage_enemy,float player_visibility,
                       Tick_Result& result,bool thunder,bool mob_griefing);
    Resident* spawn_villager(const glm::vec3& feet,Village::Profession profession,bool adult);
    Golem* spawn_golem(const glm::vec3& feet,bool snow=false,bool unmasked=false);
    size_t natural_golem_count() const;
    static glm::vec3 feet(Village::Cell c) {return {c.x+0.5f,static_cast<float>(c.y),c.z+0.5f};}
    static void walk(Mob& mob,Mob_Nav::Agent& agent,float dt,const glm::vec3& target,
                     float speed,float width,float height,Chunk_Manager& world,Mob_Nav::System& nav);
};
