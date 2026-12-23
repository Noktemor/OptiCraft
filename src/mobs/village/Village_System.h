#pragma once
namespace Lingering_Potion { struct Cloud; }
#include "entities/effects/Ember_Arrow.h"
#include "world/logic/Piston_Entities.h"
#include "hud/Minimap.h"
// Village life simulation. Owned by Game, ticked with the existing mob navigation
// worker; all Chunk_Manager reads/writes happen on the gameplay thread.
#include "mobs/village/Village_Rules.h"
#include "mobs/village/Villager_Curse.h"
#include "mobs/village/Snow_Refuge_Residents.h"
#include "entities/player/Inventory.h"
#include "mobs/Mob.h"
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

class Chunk_Manager;
class Crop_Manager;
class Shader;
class Inventory;
class Dropped_Item_Manager;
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
        Village::Cell home{};
        Village::Cell job_site{};
        bool has_home=false,has_job=false;
        float age=600.0f,health=20.0f,breeding_cooldown=0.0f;
        float wander_timer=0.0f,panic_timer=0.0f,damage_cooldown=0.0f;
        float farmer_timer=0.f;
        glm::vec3 goal{0.0f},danger{0.0f};
        Mob_Nav::Agent navigation;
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
        bool player_hostile=false;
        bool player_built=false,snow=false,unmasked=false;
        float width() const {return snow?.84f:1.2f;}
        float height() const {return snow?1.9f:2.75f;}
        float max_health() const {return snow?4.f:100.f;}
        float player_aggro_timer=0.0f;
    };
    struct Tick_Result {
        int player_damage=0;
        unsigned recovered=0, paid_recovered=0;
        struct Snow_Shot {glm::vec3 origin,velocity;};
        std::vector<Snow_Shot> snow_shots;
        std::vector<std::pair<glm::vec3,Item_Stack>> farm_drops;
    };
    void clear();
    void stage_piston_entities(Piston_Entities::Transaction& tx);
    void visit_pressure_bodies(const std::function<void(glm::vec3,float)>& visit) const;
    void damage_environment(const glm::vec3& center,Chunk_Manager& chunks,bool rainy=false);
    Tick_Result tick(float dt,const glm::vec3& player,bool night,Chunk_Manager& world,
              Mob_Nav::System& nav,const std::vector<glm::vec3>& enemies,
              const std::function<bool(const glm::vec3&,float,float)>& damage_enemy,float player_visibility=1.f,
              Crop_Manager* crops=nullptr,bool player_targetable=true);
    void render(const Shader& shader,const glm::mat4& view,const glm::mat4& projection,float ambient,
                class Effect_Particles* particles=nullptr, std::vector<Mob_Effect_Source>* sources=nullptr) const;
    float aim(const glm::vec3& eye,const glm::vec3& direction,float reach);
    bool aim_is_cursed() const;
    bool use_cure_apple(Inventory& inventory,bool survival,std::string& feedback);
    enum class Mask_Result { No_Target, Handled, Removed, Broke_Tool };
    Mask_Result use_snow_guardian_shears(Inventory& inventory,bool survival,
        Dropped_Item_Manager& drops,std::string& feedback);
    enum class Zombie_Contact { None, Hit, Turned };
    Zombie_Contact zombie_contact(const Chunk_Manager& chunks,glm::vec3 position,glm::vec3 eye,float reach,float damage);
    // On right click, opens a stable resident by ID. Left click causes damage and alarm.
    bool interact(bool right,bool left,const glm::vec3& player,const Item_Stack& held,
                  bool survival,std::string& feedback,float projectile_damage=0.f,std::optional<Potion_Info> projectile_effect={},
                  const Status_Effects* attacker_effects=nullptr,Ember_Arrow::Ignition ignition={},bool beacon_mark=false);
    void visit_cloud_targets(const std::function<void(glm::vec3,float,Status_Effects&)>& visit);
    int apply_instant_cloud(Lingering_Potion::Cloud& cloud,
        const std::function<bool(glm::vec3,glm::vec3)>& visible);
    int splash_potion(glm::vec3 center,float radius,const Potion_Info& potion,const std::function<bool(glm::vec3,glm::vec3)>& visible,int contact_damage=0);
    bool trade(int offer_index,Inventory& inventory,std::string& feedback,
               Inventory::Exchange_Observer observer=nullptr,void* context=nullptr);
    bool trade_open() const {return m_open_trader!=0 && trader()!=nullptr;}
    void close_trade() {m_open_trader=0;}
    const Resident* trader() const;
    const std::vector<Village::Home>& houses() const {return m_homes;}
    void minimap_positions(std::vector<Minimap::Marker>& out) const {
        for(const auto& r:m_residents)if(r->alive()&&!r->effects.has(Status_Effect::Invisibility)&&out.size()<4096)
            out.push_back({r->mob.get_position(),r->cursed()?0xda6f3du:0xffda45u,
                r->cursed()?"Duskbound Villager":"Villager",r->cursed()?Minimap::Kind::Hostile:Minimap::Kind::Passive});
        for(const auto& g:m_golems)if(g->health>0&&!g->effects.has(Status_Effect::Invisibility)&&out.size()<4096)out.push_back({g->mob.get_position(),g->player_hostile?0xff8b25u:0xffda45u,g->snow?"Snow Guardian":"Golem",g->player_hostile?Minimap::Kind::Hostile:Minimap::Kind::Passive});
    }
    bool night_watch_occupied(glm::vec3 street,glm::ivec2 centre,int radius,const Chunk_Manager&) const;
    size_t resident_count() const {return m_residents.size();}
    size_t golem_count() const {return m_golems.size();}
    bool assemble_golem(glm::vec3 feet,bool snow,const std::function<bool()>& consume_blocks);
    std::string serialize() const;
    void deserialize(const std::string& data);
    // Call when a known hostile hits a villager or a golem: nearby residents panic.
    void alert_at(const glm::vec3& location,const glm::vec3& attacker,bool death);
private:
    std::vector<std::unique_ptr<Resident>> m_residents;
    std::vector<std::unique_ptr<Golem>> m_golems;
    std::vector<Village::Home> m_homes;
    Snow_Refuge_Residents::Ledger m_snow_rescues;
    uint64_t m_next_id=1,m_open_trader=0,m_aim_id=0;
    Village::Profession m_trade_profession=Village::Profession::Unemployed;
    bool m_aim_golem=false;
    float m_scan_timer=1.0f,m_breed_timer=12.0f,m_spawn_timer=0.0f,m_golem_timer=2.0f;
    unsigned m_attack_cooldown=0;
    glm::vec3 m_last_scan{100000,0,100000};
    void discover_snow_resident(const glm::vec3& player,Chunk_Manager& world);
    void discover_homes(const glm::vec3& player,Chunk_Manager& world);
    void assign_homes_and_jobs(const glm::vec3& player,Chunk_Manager& world);
    void consider_birth(const glm::vec3& player,Chunk_Manager& world);
    void maintain_golems(const glm::vec3& player,Chunk_Manager& world);
    void update_residents(float dt,bool night,Chunk_Manager& world,Mob_Nav::System& nav,glm::vec3 player,bool player_targetable,
                          const std::vector<glm::vec3>& enemies,Crop_Manager* crops,Tick_Result& result);
    int update_golems(float dt,const glm::vec3& player,Chunk_Manager& world,Mob_Nav::System& nav,
                       const std::vector<glm::vec3>& enemies,
                       const std::function<bool(const glm::vec3&,float,float)>& damage_enemy,float player_visibility,
                       Tick_Result& result);
    Resident* spawn_villager(const glm::vec3& feet,Village::Profession profession,bool adult);
    Golem* spawn_golem(const glm::vec3& feet,bool snow=false,bool unmasked=false);
    size_t natural_golem_count() const;
    static glm::vec3 feet(Village::Cell c) {return {c.x+0.5f,static_cast<float>(c.y),c.z+0.5f};}
    static void walk(Mob& mob,Mob_Nav::Agent& agent,float dt,const glm::vec3& target,
                     float speed,float width,float height,Chunk_Manager& world,Mob_Nav::System& nav);
};
