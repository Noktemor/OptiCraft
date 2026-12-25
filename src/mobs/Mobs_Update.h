#include "world/progression/Hunting_Criteria.h"
#include "world/progression/Husbandry_Criteria.h"
#include "world/fishing/Fishing_Item_Hook.h"
namespace Lingering_Potion { struct Cloud; }
#include "entities/effects/Ember_Arrow.h"
#include "mobs/Celestial_Progress.h"
//
// Created by noktemor on 14.10.2026.
//
//
// Mobs_Update.h — все животные и враждебные мобы мира в одном модуле.
//
// Зачем он нужен. Раньше Game сам спавнил животных, вёл их размножение, считал бой, езду
// и отрисовку, и всё это было переплетено с вводом игрока, инвентарём и камерой. Из-за этого
// добавление нового моба задевало Game, а баги проявлялись в самых неожиданных местах.
// Теперь Game только передаёт мобам контекст (позиция игрока, ввод, инвентарь) и применяет
// результат (куда поставить игрока, сколько урона получить, что съесть, сесть или слезть).
// Логика каждого моба живёт в своём файле (entities/animals, entities/hostile), а здесь —
// только учёт, спавн, обнаружение игрока и связь с игроком. Новый моб добавляется сюда и в свой
// файл, без правок игрового цикла.
//
// Компромиссы. Каждый из них помечен в коде словом «КОМПРОМИСС».
//  * Лошади обновляются по кадрам (update_frame), а не в тиках. Камера берёт позицию седла в
//    этом же кадре, иначе при езде картинка отстаёт и дёргается. Цена: лошадь не
//    детерминирована по тикам, и её поведение зависит от частоты кадров.
//  * Игрок физически остаётся в Game. Мобы возвращают Mob_Result (куда поставить игрока, садиться
//     или слезать, сколько урона получить), а Game применяет его к Player и камере. Благодаря этому
//    физика игрока не знает о мобах.
//  * Ввод для езды (WASD, пробел, ctrl) собирает Game и передаёт сюда готовый Horse_Ride_Input.
//    Мобы не читают клавиатуру.
//  * Прицеливание и поиск цели идут по кадрам, потому что зависят от текущего луча взгляда.
//  * Обнаружение игрока врагами (дистанция и луч через блоки) считается здесь, а не в самих
//    врагах, потому что ему нужен доступ к миру и к другим врагам (тревога).
//
// Важно для GL. Все мобы держат GL-ресурсы. Их нужно уничтожить ДО glfwTerminate(), иначе
// деструктор упадёт на мёртвом контексте. Поэтому shutdown() здесь сначала очищает списки, а
// потом сбрасывает кэш моделей Mob. Game::shutdown вызывает его в нужном месте.
//
#ifndef OPTICRAFT_MOBS_UPDATE_H
#define OPTICRAFT_MOBS_UPDATE_H


#include "mobs/Player_Armor_View.h"
#include "mobs/Marsh_Hut_Save.h"
#include "mobs/Village_Watch_Save.h"
#include <filesystem>
#include "world/logic/Piston_Entities.h"
#include "hud/Minimap.h"
#include "utils/configs/Config_Player.h"
#include "audio/WorldAudio.h"
#include "core/game/Lightning_Attraction.h"
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "entities/animals/Pig.h"
#include "entities/animals/Passive_Animal.h"
#include "entities/animals/Horse.h"
#include "entities/animals/Pack_Caravan.h"
#include "entities/hostile/Hostile_Mob.h"
#include <optional>
#include "mobs/Boss.h"
#include "mobs/Knight_Ai.h"
#include "mobs/Mob_Spatial_Bins.h"
#include "mobs/Mob_Effect_Source.h"
#include "mobs/Aquatic_Mob.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Cold_Family.h"
#include "mobs/Storm_Raid_State.h"
#include "mobs/Pet_Save.h"
#include "mobs/Horse_Save.h"
#include <random>
#include "mobs/navigation/Navigation_System.h"
#include "entities/items/Dropped_Item.h"
#include "entities/effects/Status_Effects.h"
#include "entities/player/Inventory.h"
#include "world/blocks/Block_Types.h"

namespace Entity_Cramming {class Snapshot;}
class Chunk_Manager;
class Crop_Manager;
class Village_System;
class Shader;

// Что мобам нужно знать об игроке. Сам Player сюда не передаётся, чтобы мобы не зависели от него.
namespace Horse_Barding_Visual { struct Pose; }

struct Mob_Player_View {
    glm::vec3 position{0.0f};   // ноги
    float eye_height = 1.62f;
    bool alive = true;
    float visibility_factor = 1.f; // invisibility reduces ordinary hostile acquisition range
    bool sneaking = false;      // крадущегося игрока враги видят вдвое хуже
    glm::vec3 forward{0.0f, 0.0f, -1.0f}; // куда смотрит игрок (боссы заходят за спину)
    glm::vec3 velocity{0.0f}; // нужна для предсказания направления движения игрока
    bool overworld = true;
    bool survival = false;
    bool can_mount_pig = true;
    bool pig_guidance = false;
    bool caravan_guide = false;
    int caravan_limit = Pack_Caravan::default_limit;
    int iron_armor_pieces = 0;
    Player_Armor_View armor{};
    float melee_strength=0.f;
    int health=20;
    bool slowed=false,poisoned=false,weakened=false;
    bool wears_moon_amulet=false;
    float body_height = 1.8f;
    int day_count=0;
    bool night = false;         // ночь: пауки нападают на игрока только ночью
    float sky_brightness = 1.0f; // 0..1: яркость неба по времени суток (под открытым небом свет = 15 * это)
    int night_light_floor = 0;   // ночной минимум света (8 при полной луне), см. Day_Night_Cycle
    float spawn_radius = 50.0f;
    int difficulty = 1;
    float horizontal_speed = 0.0f; // блоков/с: от скорости зависит урон удара по мобу
    bool reef_pressure_active=false;
    float reef_pressure_remaining=0.f;
    bool bird_shoulders_allowed=false; // grounded, dry, not riding/flying/crouching
    bool natural_spawning=true; // excludes existing owners, explicit spawners and player actions
    bool mob_griefing=true; // ordinary mob terrain edits and item pickup
    bool mob_loot=true; // generated ordinary mob drops and XP; owner escrow separate
};

// Проверка, свободно ли место для игрока (стоит ли там блок). Даётся Game'ом.
using Mob_Blocked_Fn = std::function<bool(const glm::vec3&)>;

// Результат, который Game должен применить к игроку и инвентарю после вызова мобов.
// Все поля по умолчанию «ничего не делать».
enum class Melee_Affliction : uint8_t { None, Dune_Hunger, Mine_Poison, Zombie_Fire };

enum class Village_Watch_Cue { None, Alarm, Clear };
struct Mob_Result {
    struct Cue {Audio::Sound sound=Audio::Sound::Hit;glm::vec3 position{};float gain=1.f;unsigned priority=2;float pitch=0.f;};
    std::array<Cue,12> audio{};unsigned audio_count=0;
    void sound(Audio::Sound s,glm::vec3 p,float gain=1.f,unsigned priority=2,float pitch=0.f){if(audio_count<audio.size())audio[audio_count++]={s,p,gain,priority,pitch};}
    bool set_player_position = false;  // переставить игрока в player_position (и камеру)
    glm::vec3 player_position{0.0f};
    bool set_riding = false;           // выставить флаг «сидит верхом» у Player
    bool riding = false;
    bool cancel_block_actions = false; // прервать добычу/установку блока (как при посадке и кормлении)
    std::shared_ptr<Block_Entity> pack_cargo; // approved interaction with a live pack mount
    bool damage_held_tool = false;     // уменьшить прочность инструмента в руке на 1 (только Survival)
    bool caravan_broken=false;
    bool tamed_animal=false;
    Husbandry::Mask bred_species=0;
    Hunting::Mask hunted_species=0;
    bool cold_family_warning=false;
    Village_Watch_Cue village_watch_cue=Village_Watch_Cue::None;
    bool critical_hit=false;
    float sprint_hit_impulse=0.f;     // accepted primary horizontal impulse
    unsigned swept_hostiles = 0;       // secondary HP-changing hits; not extra swings
    float exhaustion = 0.0f;           // добавить истощение игроку (удар)
    std::optional<glm::ivec3> hostile_explosion;
    std::array<glm::vec3,8> sun_fire_impacts{};
    unsigned sun_fire_count=0;
    std::array<glm::ivec3,4> rabbit_crop_edits{};
    unsigned rabbit_crop_count=0;
    std::vector<glm::ivec3> trampled_crop_edits;
    std::optional<Celestial_Death::Solar_Blast> solar_death_blast;
    struct Potion_Throw {
        glm::vec3 origin,velocity;
        Block_Types type=Block_Types::Potion_Slowness;
        Rime_Archer::Arrow_Mark arrow_mark=Rime_Archer::Arrow_Mark::None;
        uint64_t archer_owner=0,aimed_contact=0; // optional live opponent at release
    };
    std::vector<Potion_Throw> witch_throws;
    std::vector<int> jellyfish_hits; // environmental sting; intentionally bypasses standard armor reduction
    int player_damage = 0;             // compatibility total
    struct Player_Hit {
        int damage;std::optional<glm::vec3> source;
        Melee_Affliction affliction=Melee_Affliction::None;
        std::uint64_t body_contact=0;
        bool axe_strike=false;
    };
    std::vector<Player_Hit> player_hits;
    std::optional<glm::vec3> reef_pressure;
    void add_player_hit(int damage,std::optional<glm::vec3> source={},Melee_Affliction affliction=Melee_Affliction::None,
                        std::uint64_t body_contact=0,bool axe_strike=false) {
        if(damage>0){player_damage+=damage;player_hits.push_back({damage,source,affliction,body_contact,axe_strike});}
    }
};

// Вход для взаимодействия игрока с мобами (кормление, удар, посадка).
struct Mob_Interact_Input {
    float delta_time = 0.0f;
    glm::vec3 eye{0.0f};
    glm::vec3 look_dir{0.0f};
    bool block_targets_entity = false; // блок-взаимодействие сейчас нацелено на сущность
    bool right_click = false;
    float projectile_damage=0.f;
    std::optional<Potion_Info> projectile_effect;
    Ember_Arrow::Ignition projectile_ignition;
    bool projectile_beacon_mark=false;
    Ember_Arrow::Ignition melee_ignition; // credited selected-sword action only, no world/block fire
    bool uncredited_projectile=false;
    const Chunk_Manager* world=nullptr;
    bool left_click = false;
    bool sprint_hit_ready=false;
    bool critical_hit_ready=false;
    bool sword_sweep_ready = false; // player physics sampled after the ordinary cooldown gate
    bool survival = false;
    Block_Types held_block = Block_Types::Air;
    Item_Stack held_stack;
    Inventory* inventory = nullptr; // синхронный владелец инвентаря для ПКМ; не используется снарядами
    Mob_Player_View player;
    Mob_Blocked_Fn blocked;
    std::function<void(const std::string&)> chat; // сообщения в чат (например, «Horse ate: …»)
    bool projectile_snowball=false;
    bool projectile_egg=false;
};

class Mobs_Update {
public:
    Celestial_Progress::Progress& celestial_progress() {return m_celestial_progress;}
    const Celestial_Progress::Progress& celestial_progress() const {return m_celestial_progress;}

    void confirm_solar_blast() noexcept;

    // --- Жизненный цикл ---------------------------------------------------------------------
    void clear();        // смена мира или телепорт: убрать всех мобов и состояние езды
    // Взрыв: всем мобам в радиусе — урон, уменьшающийся к краю радиуса.
    std::optional<Celestial_Death::Solar_Light> nearest_solar_death_light(glm::vec3 eye) const;
    std::optional<Fishing_Item_Hook::Contact> trace_fishing_living(glm::vec3 start,glm::vec3 travel,float cap,Chunk_Manager& chunks);
    std::optional<glm::vec3> hooked_living_center(uint64_t id,glm::vec3 eye,float reach,Chunk_Manager& chunks);
    bool reel_fishing_living(uint64_t id,glm::vec3 eye,float reach,Chunk_Manager& chunks);
    unsigned damage_by_anvil(glm::ivec3 cell,int damage,Dropped_Item_Manager& drops,bool mob_loot=true,const Chunk_Manager* world=nullptr);
    unsigned damage_in_radius(const glm::vec3& center,float radius,float damage,Dropped_Item_Manager& drops,bool fire=false,Chunk_Manager* lightning_world=nullptr,bool mob_loot=true,const Chunk_Manager* terrain=nullptr);
    void stage_piston_entities(Piston_Entities::Transaction& tx,
        std::optional<Piston_Entities::Box> rider,
        const std::function<void(Piston_Entities::Push)>& move_rider);
    void append_cramming_bodies(Entity_Cramming::Snapshot&,const Chunk_Manager&)const;
    void damage_environment(const glm::vec3& center,Chunk_Manager& chunks,Dropped_Item_Manager& drops,bool rainy=false,bool mob_loot=true,const Entity_Cramming::Snapshot* crowd=nullptr);
    std::optional<Lightning_Attraction::Candidate> lightning_conductor(glm::vec3 player,glm::vec3 reference,Chunk_Manager& chunks);
    unsigned hit_lightning_conductor(const Lightning_Attraction::Candidate&,Dropped_Item_Manager&,bool mob_loot=true,const Chunk_Manager* world=nullptr);
    bool admit_lightning_witch(glm::vec3 feet,const Chunk_Manager& chunks);
    unsigned startle_at_thunder(glm::vec3 center,Chunk_Manager& chunks);
    void open_storm_raid(bool enabled,uint32_t seed,Storm_Raid_State::State state) noexcept;
    Storm_Raid_State::State storm_raid_state() const noexcept {return m_storm_state;}
    void offer_storm_raid(glm::ivec3 site,uint64_t strike,const Mob_Player_View&,Chunk_Manager&);
    bool equip_mount_gear_in_cell(glm::ivec3 p,Item_Stack& source);
    bool equip_hostile_armor_in_cell(glm::ivec3 p,Item_Stack& source);
    void visit_pressure_bodies(const std::function<void(glm::vec3,float)>& visit) const;
    void shutdown();     // выход из игры: clear() + сброс кэша моделей (порядок важен, см. выше)
    void reset_timers(); // новый мир: таймеры возрождения и атаки в ноль

    // Выключение спавна врагов также убирает уже существующих.
    void set_hostiles_enabled(bool enabled);
    void set_peaceful_mode(bool enabled);
    bool peaceful_mode()const noexcept{return m_peaceful_mode;}
    void open_web_riders(bool enabled,uint32_t seed,int last_day) noexcept {
        m_web_riders=enabled;m_web_seed=seed;m_web_last_day=last_day;m_web_retry=0;
        if(!enabled)m_sleeping_wild.clear_compounds(Wild_Mob_Save::Compound_Family::Web);
    }
    int web_rider_last_day() const noexcept {return m_web_last_day;}
    void open_bird_raids(bool enabled,uint32_t seed,int last_day) noexcept {
        m_bird_raids=enabled;m_bird_seed=seed;m_bird_last_day=last_day;m_bird_retry=0;
        if(!enabled)m_sleeping_wild.clear_compounds(Wild_Mob_Save::Compound_Family::Bird);
    }
    int bird_raid_last_day() const noexcept {return m_bird_last_day;}

    // Какой биом в точке мира (Game отдаёт World_Generator). Нужен правилам спавна по биомам:
    // см. natural_spawn_allowed() в Mobs_Update.cpp. Без него правила не действуют.
    using Biome_Lookup = std::function<std::string(int, int, int)>;
    void set_biome_lookup(Biome_Lookup lookup) { m_biome_at = std::move(lookup); }

    // --- Тики (мир и животные) --------------------------------------------------------------
    // Спавн и AI животных и врагов, размножение, уборка павших. Вызывается из Game::register_tick_systems.
    // Возвращает, сколько урона игрок получил от врагов в этом тике.
    Mob_Result update_tick(float dt, const Mob_Player_View& player, Chunk_Manager& chunks, Dropped_Item_Manager& drops,Crop_Manager* crops=nullptr);

    // --- По кадрам (КОМПРОМИСС: лошади и езда) ----------------------------------------------
    // Лошади, посадка/высадка и синхронизация позиции всадника. Вызывается из Game::update_gameplay
    // до камеры, чтобы картинка не отставала от седла.
    Mob_Result update_frame(float dt, const Mob_Player_View& player, const Mob_Blocked_Fn& blocked,
                            Chunk_Manager& chunks,Dropped_Item_Manager* drops=nullptr);
    std::shared_ptr<Block_Entity> ridden_pack_cargo()const;
    bool pack_cargo_reachable(const std::shared_ptr<Block_Entity>& cargo,glm::vec3 player,const Chunk_Manager& chunks)const;
    void set_ride_input(const Horse_Ride_Input& input) {
        const bool jump = m_ride_input.jump || input.jump;
        const bool toggle = m_ride_input.sprint_toggle || input.sprint_toggle;
        m_ride_input = input; m_ride_input.jump = jump; m_ride_input.sprint_toggle = toggle;
    }
    void clear_ride_input() { m_ride_input = {}; }
    void advance_attack_cooldown(float) { if (m_attack_cooldown > 0) --m_attack_cooldown; }
    void request_dismount() { m_dismount_requested = true; }
    bool is_riding() const { return m_ridden_horse != nullptr || m_ridden_slime != nullptr || m_ridden_pig != nullptr || m_ridden_llama != nullptr; }
    float horse_jump_charge() const noexcept {return m_ridden_horse&&m_ridden_horse->can_control_rider()?m_ridden_horse->jump_charge():-1.f;}
    bool riding_pig() const noexcept { return m_ridden_pig != nullptr; }
    enum class Pig_Boost_Start { Refused, Busy, Need_Carrot, Accepted };
    Pig_Boost_Start try_pig_boost(const Mob_Player_View&,const Chunk_Manager&,Inventory&);
    bool riding_slime() const {return m_ridden_slime!=nullptr;}
    std::shared_ptr<Block_Entity> ridden_cargo() const {return m_ridden_slime&&!m_ridden_slime->is_dying()?m_ridden_slime->cargo:nullptr;}
    void save_carriers(std::ostream&) const;
    void load_carriers(std::istream&);
    struct Portal_Companions {
        std::vector<std::unique_ptr<Aquatic::Creature>> animals;
        std::vector<std::unique_ptr<Horse>> horses;
        bool empty() const { return animals.empty() && horses.empty(); }
    };
    // Только следующие за игроком приручённые животные; сидящие остаются дома.
    // Удаление из исходного измерения выполняется до записи его сохранения.
    Portal_Companions take_portal_companions(const glm::vec3& departure, float radius = 12.f);
    // Rollback before reload: the original vectors still have their capacity.
    void restore_portal_companions(Portal_Companions& companions) noexcept;
    bool place_portal_companions(Portal_Companions& companions, const glm::vec3& landing, Chunk_Manager& chunks);
    void save_pets(std::ostream&) const;
    bool load_pets(std::istream&);
    struct Prepared_Pets {
        Portal_Companions pets;
        std::mt19937 rng;
        uint32_t school=0;
    };
    // Model loading is fallible; do it before changing dimension or clearing
    // the source. install_prepared_pets requires an empty destination manager.
    bool prepare_pets(std::istream* input,Prepared_Pets& result) noexcept;
    void install_prepared_pets(Prepared_Pets&& prepared) noexcept;
    void save_bosses(std::ostream&) const;
    struct Prepared_Bosses {
        std::vector<std::unique_ptr<Boss>> bosses;
        std::vector<std::unique_ptr<Knight_Ai>> knights;
    };
    static bool prepare_bosses(std::istream* input,Prepared_Bosses& result) noexcept;
    void install_prepared_bosses(Prepared_Bosses&& prepared) noexcept;
    Cold_Family::Population& cold_families() noexcept {return m_cold_families;}
    void open_village_watch(bool enabled,const std::filesystem::path& path);
    bool village_watch_tick_needed(int day,bool night) const noexcept {
        return m_village_watch_ready&&(m_village_watch.left||(night&&day>m_village_watch.day&&day>=2&&day%3==2));
    }
    Mob_Result update_village_watch(const Mob_Player_View&,const Village_System&,Chunk_Manager&);
    bool village_watch_needs_snapshot() const noexcept {return m_village_watch_ready&&m_village_watch.day>=2;}
    void save_village_watch(std::ostream&) const;
    void open_marsh_huts(bool enabled,const std::filesystem::path& path);
    bool marsh_huts_need_snapshot() const noexcept {return m_marsh_huts_ready&&!m_marsh_huts.empty();}
    void save_marsh_huts(std::ostream&) const;
    void save_wild(std::ostream&) const;
    struct Boat_Animal {uint64_t token=0;float radius=0,height=0;bool humanoid=false,cart_pose_ready=true;};
    std::optional<Boat_Animal> boat_animal_candidate(glm::vec3 center,glm::vec3 seat,const Chunk_Manager&)const;
    std::optional<Boat_Animal> boat_animal(uint64_t id)const;
    bool board_boat_animal(uint64_t visual,uint64_t id,glm::vec3 seat,float heading,bool rail_cart=false);
    bool move_boat_animal(uint64_t id,glm::vec3 seat,float heading,bool rail_cart=false);
    bool release_boat_animal(uint64_t id,glm::vec3 position);
    void save_boat_animals(std::ostream&)const;
    bool load_boat_animals(std::istream* input,const std::function<bool(uint64_t,glm::vec3)>& owns);
    void disable_boat_animals()noexcept{m_boat_animals_ready=false;}
    bool boat_animals_ready()const noexcept{return m_boat_animals_ready;}
    void load_wild(std::istream& in){m_sleeping_wild.load(in,Wild_Mob_Save::valid_equipment);m_wild_restore_grace=20;if(m_peaceful_mode)set_hostiles_enabled(false);}
    // place_beside=true — поставить игрока рядом с лошадью (обычная высадка); false — оставить
    // на месте (игрока уже переместили, например, телепорт или респавн).
    Mob_Result dismount(bool place_beside, const Mob_Player_View& player, const Mob_Blocked_Fn& blocked,
                        const Chunk_Manager* chunks=nullptr);

    // --- Взаимодействие игрока (по кадрам) ---------------------------------------------------
    // Ищет ближайшую цель на луче взгляда. Возвращает расстояние до неё или -1. Цель запоминается
    // для interact().
    float aim(const glm::vec3& eye, const glm::vec3& look_dir,float reach=Config::player_attack_reach);
    Mob_Result interact(const Mob_Interact_Input& input, Dropped_Item_Manager& drops);
    struct Retaliation {float before=0.f,after=0.f;bool killed=false;Hunting::Mask hunted=0;};
    std::optional<Retaliation> retaliate_body_melee(std::uint64_t contact,int damage,glm::vec3 player,
                                                    Dropped_Item_Manager& drops,bool mob_loot=true);
    enum class Shear_Result { No_Target,Retry,Applied };
    Shear_Result shear_at_dispenser(glm::ivec3 cell,Item_Stack& tool,Dropped_Item_Manager& drops,const Chunk_Manager* world=nullptr);
    bool has_held_leads()const;
    bool use_lead_post(glm::ivec3 cell);
    unsigned release_lead_post(glm::ivec3 cell,Dropped_Item_Manager& drops);
    void append_leads(glm::vec3 player,glm::vec3 look,Chunk_Manager& chunks,std::vector<Animal_Lead::Visual>& out)const;
    void append_horse_barding(glm::vec3 player,const Chunk_Manager& chunks,std::vector<Horse_Barding_Visual::Pose>& out)const;
    std::optional<Mob_Name_Tag::Label> target_name_label() const;
    bool cat_blocks_chest(glm::ivec3 cell) const;

    // --- Команды ----------------------------------------------------------------------------
    int kill_all(Dropped_Item_Manager* drops=nullptr);                                              // /killall
    int summon_aquatic(Aquatic::Kind kind, int count, const glm::vec3& around, Chunk_Manager& chunks);
    int summon_pigs(int count, const glm::vec3& around);         // /summon pig
    int summon_cows(int count, const glm::vec3& around);         // /summon cow
    int summon_chickens(int count, const glm::vec3& around);
    int summon_sheep(int count, const glm::vec3& around);        // /summon sheep
    int summon_horses(int count, const glm::vec3& around,Equine::Kind kind=Equine::Kind::Horse);       // /summon horse
    int summon_zombies(int count, const glm::vec3& around,bool young=false);      // /summon zombie
    int summon_skeletons(int count, const glm::vec3& around);    // /summon skeleton
    int summon_spiders(int count, const glm::vec3& around);
    int summon_enemy(Hostile_Kind kind,int count,const glm::vec3& around){return summon_hostile(kind,count,around);}
    // Spawn eggs are inventory-only items, not world blocks.
    static bool is_spawn_egg(Block_Types type);
    bool spawn_from_egg(Block_Types type, const glm::vec3& feet, Chunk_Manager& chunks);
    bool spawn_from_cage(Block_Types egg,glm::ivec3 site,glm::vec3 player,Chunk_Manager& chunks);      // /summon spider
    // Called only after an infested block break has committed. True means the
    // event is consumed; false is transient and did not create any mob.
    bool release_stone_borer(glm::ivec3 origin,Chunk_Manager& chunks);
    bool hatch_chicks(const glm::vec3& feet,unsigned count);
    bool summon_boss(Boss_Kind kind, const glm::vec3& around, Chunk_Manager& chunks); // /boss
    Rift_Watch::Admission begin_rift_watch(glm::vec3 player,glm::ivec3 ground,Chunk_Manager&) noexcept;
    bool take_rift_watch_victory() noexcept {const bool v=m_rift_watch_victory;m_rift_watch_victory=false;return v;}
    // Seal-only admission. Existing command/egg behavior is intentionally separate.
    struct Boss_Bar_Info {
        std::string name, state;
        float health = 0.0f, max_health = 1.0f;
        float distance_squared = 0.0f;
    };
    std::vector<Boss_Bar_Info> boss_bars(const glm::vec3& player_position) const;
    // /breed: сразу «влюбляет» взрослых животных вида (pig|cow|sheep|horse). Возвращает число затронутых.
    int breed_all(const std::string& species);

    // Брошенный зельем шарик разбился в center: эффект получают все живые мобы в радиусе.
    // Возвращает число мобов, которые получили эффект.
    void visit_cloud_targets(const std::function<void(glm::vec3,float,Status_Effects&)>& visit);
    unsigned splash_water_damage(glm::vec3 impact, const std::function<bool(glm::vec3,glm::vec3)>& visible, Dropped_Item_Manager& drops);
    int apply_instant_cloud(Lingering_Potion::Cloud& cloud,
        const std::function<bool(glm::vec3,glm::vec3)>& visible,Dropped_Item_Manager* drops,bool mob_loot=true,Hunting::Mask* credited_hunt=nullptr);
    int splash_potion(const glm::vec3& center,float radius,const Potion_Info& potion,
        const std::function<bool(glm::vec3,glm::vec3)>& visible={},Dropped_Item_Manager* drops=nullptr,int contact_damage=0,bool mob_loot=true,Hunting::Mask* credited_hunt=nullptr);
    // Есть ли живой моб, чьё тело (центр на высоте пояса) ближе radius к point.
    // Village golems inspect and attack existing hostile mobs without owning them.
    std::vector<glm::vec3> hostile_positions() const;
    unsigned zombies_contact_villagers(Village_System& villages,const Chunk_Manager& chunks,glm::vec3 near_player,int difficulty);
    void ambient_sound(Audio::WorldAudio& audio,glm::vec3 eye,unsigned selector) const;
    void minimap_positions(std::vector<Minimap::Marker>& out) const;
    // Exact in-flight skeleton arrow trace; does not alter selection or aim.
    Archer_Arrow_Hit trace_archer_arrow(glm::vec3 origin,glm::vec3 direction,float reach,uint64_t owner) const;
    bool damage_archer_target(uint64_t owner,uint64_t target,float damage,glm::vec3 origin,Dropped_Item_Manager& drops,bool mob_loot){
        return damage_hostile_crossfire(owner,target,damage,origin,drops,mob_loot,true);
    }
    bool damage_hostile_crossfire(uint64_t owner,uint64_t target,float damage,glm::vec3 origin,Dropped_Item_Manager& drops,bool mob_loot,bool arrow);
    bool damage_archer_animal(uint64_t target,float damage,glm::vec3 origin,Dropped_Item_Manager& drops,Chunk_Manager& chunks,bool mob_loot);
    // The caller has already admitted an actual attack by or against the owner.
    bool focus_pet_target(uint64_t contact,bool defense);
    bool shield_recoil(uint64_t contact,glm::vec3 player);
    float trace_guardian_shot(glm::vec3 origin,glm::vec3 direction,float reach,float damage=0.f,Dropped_Item_Manager* drops=nullptr) const;
    bool damage_hostile_near(const glm::vec3& from,float radius,float damage,Dropped_Item_Manager& drops);
    Mob_Nav::System& navigation() {return m_navigation;}
    bool mob_near(const glm::vec3& point, float radius) const;

    // --- Отладка (F3+F4) ---------------------------------------------------------------------
    // Сколько живых (не умирающих) врагов и мирных животных сейчас в мире.
    struct Mob_Debug_Counts {
        int hostile = 0;
        int passive = 0;   // свиньи, коровы, овцы и лошади вместе
    };
    Mob_Debug_Counts debug_counts() const;
    // Подробности о текущей цели прицела (HP, состояние, возраст, размножение). Пусто, если цели нет.
    std::vector<std::string> debug_target_lines() const;

    // --- Отрисовка --------------------------------------------------------------------------
    void render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient,
                class Effect_Particles* particles=nullptr, std::vector<Mob_Effect_Source>* sources=nullptr) const;

private:
    template<class Visit> bool visit_fishable_ground(Visit&& visit);
    template<class Visit> bool visit_fishable_fauna(Visit&& visit);
    float m_spawn_radius = 50.0f;
    int m_difficulty = 1;
    bool m_night = false;
    enum class Target_Kind { None, Pig, Passive, Horse, Hostile, Boss, Knight, Aquatic, ColdFamily };

    void spawn_missing_pigs(const glm::vec3& player_position, Chunk_Manager& chunks);
    void spawn_missing_passive(Passive_Kind kind, const glm::vec3& player_position, Chunk_Manager& chunks);
    int summon_passive(Passive_Kind kind, int count, const glm::vec3& around);
    int summon_hostile(Hostile_Kind kind, int count, const glm::vec3& around,unsigned tier=2);
    void spawn_missing_horses(const glm::vec3& player_position, Chunk_Manager& chunks);
    void spawn_missing_hostiles(Hostile_Kind kind, const glm::vec3& player_position, Chunk_Manager& chunks,
                                float sky_brightness, int night_light_floor, int day_count);
    void update_marsh_hut(const Mob_Player_View&,Chunk_Manager&);
    bool sleep_marsh_resident(const Hostile_Mob&) noexcept;
    void spawn_mine_spinner(const Mob_Player_View& player,Chunk_Manager& chunks,Mob_Result& result);
    void summon_heathwatch_wisps(Hostile_Mob&,const Mob_Player_View&,Chunk_Manager&);
    void update_hostiles(float dt, const Mob_Player_View& player, Chunk_Manager& chunks, Dropped_Item_Manager& drops,Mob_Result& result);
    std::unique_ptr<Horse> stage_storm_mount(const Hostile_Mob& target); // reserve before lethal commit
    void publish_storm_mount(std::unique_ptr<Horse>& mount) noexcept;
    void note_hostile_death(const Hostile_Mob& target) noexcept;
    bool release_stone_borer_impl(glm::ivec3 origin,Chunk_Manager& chunks,std::optional<glm::ivec3> alarm_nest);
    bool awaken_stone_borer_nest(glm::vec3 source,glm::vec3 player,Chunk_Manager& chunks);
    bool hide_stone_borer(Hostile_Mob& mob,Chunk_Manager& chunks);
    std::optional<Retaliation> credited_hostile_damage(Hostile_Mob& target,float damage,glm::vec3 source,
        Dropped_Item_Manager& drops,bool mob_loot,bool magical);
    // Можно ли виду появиться естественно в этой точке (не /summon). Смотрит в таблицу запретных биомов.
    bool natural_spawn_allowed(const char* species, const glm::vec3& position) const;
    void try_zombie_reinforcement(Hostile_Mob&,const Mob_Player_View&,const Chunk_Manager&);
    Biome_Lookup m_biome_at;
    Husbandry::Mask update_breeding(const Mob_Player_View& player,const Chunk_Manager& chunks,Dropped_Item_Manager& drops);

    Mob_Result mount(Horse& horse, const Mob_Player_View& player);
    bool update_caravan(const Mob_Player_View& player,const Chunk_Manager& chunks);
    void release_caravan_from(std::size_t keep) noexcept;
    int caravan_index(const Horse* animal)const noexcept;

    Cold_Family::Population m_cold_families;
    Cold_Family::Animal* m_target_cold=nullptr;
    Wild_Mob_Save::Store m_sleeping_wild;
    bool m_boat_animals_ready=true;
    // Each discovered anchor reserves one persistent home. A null row belongs
    // either to a live owner or to an already spent encounter, never to spawn.
    Village_Watch_Save::Snapshot m_village_watch;
    bool m_village_watch_ready=false;
    unsigned m_village_watch_probe=0;
    Marsh_Hut_Save::Ledger m_marsh_huts;
    unsigned m_marsh_hut_probe=0;
    bool m_marsh_huts_ready=false;
    unsigned m_wild_restore_grace=0;
    Celestial_Progress::Progress m_celestial_progress;
    void set_celestial_reward(Boss& boss,bool player_credit,bool award_xp);
    void wake_wild(const Mob_Player_View&, Chunk_Manager&, Dropped_Item_Manager&);
    Mob_Nav::System m_navigation; // worker joined in destructor; cleared on dimension switch
    std::vector<std::unique_ptr<Aquatic::Creature>> m_aquatic;
    bool m_has_shoulder_birds=false;
    std::array<bool,2> refresh_bird_shoulders(const Mob_Player_View&,const Chunk_Manager&);
    std::vector<glm::vec3> m_fauna_positions;
    std::vector<size_t> m_llama_caravan_parents;
    Mob_Spatial_Bins m_fauna_bins;
    Mob_Spatial_Bins m_ground_prey_bins;
    Mob_Spatial_Bins m_wolf_threat_bins;
    std::vector<glm::vec3> m_wolf_threat_positions;
    std::vector<Passive_Animal*> m_ground_prey; // valid only inside the fauna update batch
    std::size_t m_pet_catch_cursor=0;
    std::size_t wild_fauna_count() const;
    int remaining_wild_spawn_slots() const;
    Aquatic::Creature* m_ridden_slime = nullptr;
    Aquatic::Creature* m_ridden_llama = nullptr;
    Aquatic::Creature* m_target_aquatic = nullptr;
    std::mt19937 m_aquatic_rng{0x51a7c3u};
    unsigned m_aquatic_spawn_ticks=0, m_aquatic_kind_cursor=0;
    unsigned m_reef_restock_ticks=0;
    unsigned m_reef_pressure_ticks=0;
    uint32_t m_aquatic_school=0, m_pet_tick=0;
    uint64_t m_pet_combat_contact=0; // live-only hostile contact identity
    unsigned m_pet_combat_ticks=0;
    void update_aquatic(float dt, const Mob_Player_View&, Chunk_Manager&, Mob_Result&, Dropped_Item_Manager&,Crop_Manager*);
    bool hunt_wild_prey(Aquatic::Creature&,const Chunk_Manager&,Mob_Result&,Dropped_Item_Manager&,glm::vec3& desire,bool mob_loot);
    bool add_aquatic(Aquatic::Kind, const glm::vec3&, uint32_t, bool persistent=false,uint8_t rabbit_coat=0,uint8_t collar=Pet_Collar::none);
    Shear_Result shear_sporeback(Aquatic::Creature&,const Chunk_Manager&,Dropped_Item_Manager&);
    static bool release_lead(Animal_Lead::State&,glm::vec3,Dropped_Item_Manager&);
    std::vector<std::unique_ptr<Pig>> m_pigs;
    std::vector<std::unique_ptr<Passive_Animal>> m_cows;
    std::vector<std::unique_ptr<Passive_Animal>> m_sheep;
    std::vector<std::unique_ptr<Passive_Animal>> m_chickens;
    std::vector<std::unique_ptr<Horse>> m_horses;
    // Borrowed, bounded, simulation-thread-only links. Cargo remains owned
    // by each actual horse; no pointer, path or link enters a save.
    struct Caravan_Link {
        Horse* animal=nullptr;
        Pack_Caravan::Trail trail;
        std::optional<glm::vec3> ground_anchor;
        std::optional<glm::vec3> goal;
    };
    std::array<Caravan_Link,Pack_Caravan::max_members> m_caravan;
    std::size_t m_caravan_count=0;
    bool m_caravan_guided_on_foot=false;
    std::vector<std::unique_ptr<Hostile_Mob>> m_hostiles;
    std::vector<std::unique_ptr<Boss>> m_bosses; // старые тестовые боссы
    std::vector<std::unique_ptr<Knight_Ai>> m_knights;
    bool m_rift_watch_victory=false;
    bool damage_rift_watch(Boss&,float,glm::vec3,Dropped_Item_Manager*,bool credit) noexcept;
    template<class Actor> bool instant_potion_hp(Actor& m,int delta,glm::vec3 source,Dropped_Item_Manager* drops,
                                                const Death_Admission* direct_gate=nullptr,bool credit=false,bool mob_loot=true);
    template<class Visit> void for_each_cloud_actor(Visit&& visit);
    // Не уходит из владельца мобов, живёт только до применения результата тика.
    Boss* m_solar_blast_proposer=nullptr;
    void publish_celestial_rewards(Dropped_Item_Manager& drops);
    bool m_hostiles_enabled = false,m_peaceful_mode=false;
    // Scratch storage; never accessed by workers while being resized.
    Mob_Spatial_Bins m_witness_bins, m_horse_bins, m_herd_bins, m_hostile_bins;
    std::vector<unsigned char> m_seen;
    std::vector<Horse*> m_spider_prey;
    std::vector<Hostile_Context> m_hostile_contexts;
    std::vector<Hostile_Result> m_hostile_results;

    std::vector<std::unique_ptr<Passive_Animal>>& passive_list(Passive_Kind kind);

    // Таймеры возрождения: после убийства пауза, иначе животное появилось бы в тот же кадр
    // и мясо можно было бы фармить бесконечно. Индексы — static_cast<int>(Passive_Kind/Hostile_Kind).
    float m_pig_respawn_cooldown = 0.0f;
    std::array<float, 3> m_passive_respawn_cooldown{};
    std::array<float, static_cast<std::size_t>(Hostile_Kind::Count)> m_hostile_respawn_cooldown{};
    unsigned m_dungeon_spawner_ticks = 0;
    unsigned m_cave_skeleton_ticks = 0;
    unsigned m_ground_equipment_probe=0;
    bool m_web_riders=false;
    uint32_t m_web_seed=0;
    int m_web_last_day=-1;
    unsigned m_web_retry=0;
    struct Web_Pair {std::size_t spider;std::size_t rider;};
    void spawn_web_rider(const Mob_Player_View&,Chunk_Manager&);
    void unlink_web_pair(uint64_t,const char* reason) noexcept;
    void reap_web_riders() noexcept;
    std::optional<Web_Pair> web_pair(Chunk_Manager&);
    bool web_seat_valid(const Hostile_Mob&,const Hostile_Mob&,Chunk_Manager&) const;
    bool m_storm_raid=false;
    uint32_t m_storm_seed=0;
    unsigned m_storm_resume=0,m_storm_retry=0;
    Storm_Raid_State::State m_storm_state;
    std::unique_ptr<Hostile_Mob> m_storm_omen;
    void update_storm_raid(float dt,const Mob_Player_View&,Chunk_Manager&,Mob_Result&);
    bool admit_storm_riders(glm::vec3 origin,const Mob_Player_View&,Chunk_Manager&);
    bool m_bird_raids=false;
    uint32_t m_bird_seed=0;
    int m_bird_last_day=-1;
    unsigned m_bird_retry=0;
    struct Bird_Pair {std::size_t rider;Passive_Animal* bird;};
    void spawn_bird_raid(const Mob_Player_View&,Chunk_Manager&);
    void unlink_bird_raid(uint64_t,const char*) noexcept;
    void reap_bird_raids() noexcept;
    std::optional<Bird_Pair> bird_pair(Chunk_Manager&);
    void sleep_bird_raid(glm::vec3 player,float limit,Chunk_Manager&);
    void wake_bird_raid(const Mob_Player_View&,float range,Chunk_Manager&);
    bool bird_seat_valid(const Passive_Animal&,const Hostile_Mob&,glm::vec3 feet,Chunk_Manager&) const;
    unsigned m_nether_watch_probe=0;
    std::array<unsigned,2> m_nether_restock{};
    float m_horse_respawn_cooldown = 0.0f;
    unsigned m_attack_cooldown = 0;
    float m_herd_update_timer = 0.0f;
    float m_horse_herd_timer = 0.0f;
    // A single radius query for all peaceful species; no hostility-dependent panic.
    void notify_peaceful_mobs(const glm::vec3& event_position, const glm::vec3& attacker,
                              bool killed);
    void update_herds(float dt);
    Mob_Hit_Zone m_target_hit_zone = Mob_Hit_Zone::Torso;

    // Езда. Указатель на лошадь стабилен, потому что лошади лежат в unique_ptr.
    Horse* m_ridden_horse = nullptr;
    Pig* m_ridden_pig = nullptr;
    glm::vec3 m_last_seat_position{0.0f}; // где мы поставили игрока в прошлом кадре (чтобы заметить телепорт)
    Horse_Ride_Input m_ride_input;
    bool m_dismount_requested = false;

    // Текущая цель прицела (см. aim()).
    Target_Kind m_target_kind = Target_Kind::None;
    float m_target_distance=-1.f;
    Pig* m_target_pig = nullptr;
    Passive_Animal* m_target_passive = nullptr;
    Horse* m_target_horse = nullptr;
    Hostile_Mob* m_target_hostile = nullptr;
    Boss* m_target_boss = nullptr;
    int m_target_boss_part = -1;
    Knight_Ai* m_target_knight = nullptr;
};


#endif //OPTICRAFT_MOBS_UPDATE_H
