#include "entities/player/Thorn_Crown.h"
#include "mobs/Bird_Perch.h"
#include "entities/player/Milk_Use.h"
#include "mobs/Portal_Transfer.h"
#include "mobs/Environmental_Death.h"
#include "entities/effects/Environment_Damage.h"
#include "mobs/Effect_Particles.h"
#include "mobs/Effect_Perception.h"
#include "entities/hostile/Hostile_Extras.h"
#include "core/game/Tick.h"
//
// Created by noktemor on 14.10.2026.
//

//
// Mobs_Update.cpp — реализация модуля мобов. Описание назначения и компромиссов — в Mobs_Update.h.
//
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_World.h"
#include "utils/profiling/Profiler.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Mob_Voxel_Vision.h"
#include "mobs/Fauna_Spawn_Rules.h"
#include "mobs/Carrier_Save.h"
#include "mobs/Carrier_Death.h"
#include "mobs/Pet_Save.h"
#include "mobs/Owned_Animal_Save.h"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <random>

#include "utils/logging/Logger.h"
#include "utils/text/Localization.h"
#include <cstdlib>
#include "world/chunks/Chunk_Manager.h"
#include "rendering/Shader.h"
#include "world/generation/World_Generator.h"
#include "mobs/Nether_Fauna_Rules.h"

#include <optional>
#include <iomanip>
#include <istream>
#include <ostream>

namespace {
using Wild_Mob_Save::Record;
using Wild_Mob_Save::Group;
static_assert(unsigned(Hostile_Kind::Count)==Wild_Mob_Save::hostile_kind_count && unsigned(Aquatic::Kind::Count)==Wild_Mob_Save::fauna_kind_count,"Update wild mob save schema for new species");
static_assert(unsigned(Hostile_Kind::Slime)==Wild_Mob_Save::slime_kind_id);
std::optional<Block_Types> aquatic_block(const Chunk_Manager&,int,int,int);
bool aquatic_fits(const Chunk_Manager&,glm::vec3,const Aquatic::Stats&);
bool publish_slime_split(std::vector<std::unique_ptr<Hostile_Mob>>& hostiles,unsigned parent_tier,glm::vec3 origin,glm::vec3 player_position,Chunk_Manager& chunks){
    if(parent_tier<1||parent_tier>2)return false;
        const unsigned tier=parent_tier-1;
        const auto delta=origin-player_position;
        if(glm::dot(delta,delta)>144.f*144.f||!aquatic_block(chunks,int(std::floor(origin.x)),int(std::floor(origin.y)),int(std::floor(origin.z))))return false;
        // collides_at() also rejects unpublished cells. Distinguish that
        // temporary case from a genuinely blocked child before committing.
        const auto& st=hostile_stats(Hostile_Kind::Slime,tier);
        auto resident=[&](glm::vec3 p){
            constexpr float eps=.001f;
            const float w=st.width*.5f;
            const glm::ivec3 lo(glm::floor(p+glm::vec3(-w+eps,eps,-w+eps)));
            const glm::ivec3 hi(glm::floor(p+glm::vec3(w-eps,st.height-eps,w-eps)));
            for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
                if(y<Config::world_min_y||y>Config::world_max_y)continue;
                if(!aquatic_block(chunks,x,y,z))return false;
            }
            return true;
        };
        if(!resident(origin)||!resident(origin+glm::vec3(-.35f,0,0))||!resident(origin+glm::vec3(.35f,0,0)))return false;
        return Environmental_Death::publish_split(hostiles,Hostile_Extras::child_count(parent_tier),[&](unsigned i)->std::unique_ptr<Hostile_Mob>{
            auto child=std::make_unique<Hostile_Mob>(Hostile_Kind::Slime,"Slime offspring",origin+glm::vec3(i?.35f:-.35f,0,0),tier);
            if(!child->fits_at(child->get_position(),chunks)){
                child=std::make_unique<Hostile_Mob>(Hostile_Kind::Slime,"Slime offspring",origin,tier);
                if(!child->fits_at(origin,chunks))return {};
            }
            if(!child->load_model())throw Environmental_Death::Retry_Split{};
            child->alert(player_position);return child;
        });
}
template<class T> Record common_wild(const T& m,Group g){Record r;r.group=g;r.position=m.get_position();r.hp=m.get_health();r.effects=m.effects().serialize();r.custom_name=m.custom_name;return r;}
void append_hostile_armor(const Hostile_Mob& mob,std::vector<Item_Stack>& loot) {
    if(const auto* gear=mob.equipment())
        gear->for_each_recoverable_armor([&](const auto& item){loot.push_back(item);});
}
// The writer and prepared publication belong to the simulation thread, never
// to the parallel hostile update. A rejected drop leaves the mob alive.
template<class Apply>
bool with_hostile_armor(Hostile_Mob& mob,Dropped_Item_Manager& drops,Apply&& apply) {
    if(!mob.has_recoverable_armor())return apply(Death_Admission{});
    std::function<void()> publish;
    auto admit=[&] {
        try {
            std::vector<Item_Stack> loot;
            append_hostile_armor(mob,loot);
            return drops.prepare_mob_rewards(mob.get_position(),loot,0,publish);
        } catch(const std::bad_alloc&) {return false;}
    };
    const bool died=apply(Death_Admission::from(admit));
    if(died&&publish)publish();
    return died;
}
Record wild_record(const Pig& m){auto r=common_wild(m,Group::Pig);r.yaw=m.wild_yaw();r.breeding=m.breeding();r.leash=m.leash;return r;}
Record wild_record(const Passive_Animal& m){auto r=common_wild(m,Group::Passive);r.kind=unsigned(m.kind());r.yaw=m.wild_yaw();r.breeding=m.breeding();r.wool=m.has_wool();r.wool_timer=m.wool_time();r.egg_timer=m.egg_time();r.leash=m.leash;return r;}
Record wild_record(const Horse& m){auto r=common_wild(m,Group::Horse);r.yaw=m.get_yaw_degrees();r.breeding=m.breeding();r.last_food=unsigned(m.get_last_food());r.parent_a=unsigned(m.get_parent_food_a());r.parent_b=unsigned(m.get_parent_food_b());return r;}
Record wild_record(const Hostile_Mob& m){auto r=common_wild(m,Group::Hostile);r.kind=unsigned(m.kind());r.tier=m.slime_tier();r.yaw=m.wild_yaw();
    if (const Mob_Equipment* eq = m.equipment()) Wild_Mob_Save::capture_equipment(r,*eq);
    return r;}
Record wild_record(const Aquatic::Creature& m){auto r=common_wild(m,Group::Fauna);r.kind=unsigned(m.kind);r.yaw=m.yaw;r.pet=m.pet;r.trusted=m.trusted;return r;}
}

namespace {
    // Группы мобов с разными правилами появления.
    enum class Spawn_Group { Animal, Horse, Hostile };

    // Биомы, где появляются мобы. Вода, небо, солнечные острова и подземелья исключены: мобы
    // появляются только на земле. Список правится здесь.
    bool biome_allows(Spawn_Group group, Biome_Id biome) {
        switch (group) {
            case Spawn_Group::Animal:
                switch (biome) {
                    case Biome_Id::Plains:
                    case Biome_Id::Forest:
                    case Biome_Id::Birch_Forest:
                    case Biome_Id::Taiga:
                    case Biome_Id::Jungle:
                    case Biome_Id::Savanna:
                    case Biome_Id::Steppe:
                    case Biome_Id::Temperate_Rainforest:
                    case Biome_Id::Swamp:
                    case Biome_Id::Mangrove_Swamp:
                    case Biome_Id::Cherry_Grove:
                    case Biome_Id::Beech_Forest:
                    case Biome_Id::Aspen_Grove:
                    case Biome_Id::Meadow:
                    case Biome_Id::Shrubland:
                    case Biome_Id::Snowy_Taiga:
                    case Biome_Id::Alpine_Meadow:
                    case Biome_Id::Mushroom_Fields:
                    case Biome_Id::Badlands:
                    case Biome_Id::Cold_Desert:
                        return true;
                    default:
                        return false;
                }
            case Spawn_Group::Horse:
                return biome == Biome_Id::Plains || biome == Biome_Id::Steppe ||
                       biome == Biome_Id::Savanna || biome == Biome_Id::Meadow ||
                       biome == Biome_Id::Shrubland;
            case Spawn_Group::Hostile:
                switch (biome) {
                    case Biome_Id::Ocean:
                    case Biome_Id::Shallow_Water:
                    case Biome_Id::Cold_Ocean:
                    case Biome_Id::Warm_Ocean:
                    case Biome_Id::Coral_Reef:
                    case Biome_Id::Sky:
                    case Biome_Id::Solar:
                    case Biome_Id::Underground:
                    case Biome_Id::Deep_Underground:
                    case Biome_Id::Flooded_Underground:
                        return false;
                    default:
                        return true;
                }
        }
        return false;
    }

    // Точка на поверхности земли в кольце [rmin, rmax] вокруг center. Нужны: твёрдый блок
    // (для животных и лошадей — трава), два свободных блока над ним не в воде и подходящий биом.
    // Незагруженный чанк, вода, неподходящий биом — пустой результат, попробуем в другой раз.
    std::optional<glm::vec3> find_ground_spawn(const glm::vec3& center, float rmin, float rmax,
                                               Spawn_Group group, bool grass_only, float height_above_ground,
                                               Chunk_Manager& chunks, std::mt19937& rng) {
        std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
        std::uniform_real_distribution<float> radius_dist(rmin, rmax);
        const float angle = angle_dist(rng);
        const float radius = radius_dist(rng);
        const float x = center.x + std::cos(angle) * radius;
        const float z = center.z + std::sin(angle) * radius;

        const int bx = static_cast<int>(std::floor(x));
        const int bz = static_cast<int>(std::floor(z));
        const int player_y = static_cast<int>(std::floor(center.y));
        const World_Generator* generator = chunks.world_generator();
        int surface_y;
        { OC_ZONE("Mob spawn::surface height");
          surface_y = generator ? generator->get_height(bx, bz) : player_y; }
        // При полёте ищем поверхность, если она далеко ниже игрока.
        const int search_y = surface_y < player_y - 24 ? surface_y : player_y;
        const int top = std::min(Config::world_max_y - 2, search_y + 12);
        const int bottom = std::max(Config::world_min_y, search_y - 24);
        for (int y = top; y >= bottom; --y) {
            const auto chunk = chunks.get_chunk_coords_for_world(bx, y, bz);
            const auto head_chunk = chunks.get_chunk_coords_for_world(bx, y + 2, bz);
            if (!chunks.is_chunk_loaded(chunk.x, chunk.y, chunk.z) ||
                !chunks.is_chunk_loaded(head_chunk.x, head_chunk.y, head_chunk.z)) continue;
            const Block_Types ground = chunks.get_block_world(bx, y, bz);
            if (grass_only ? ground != Block_Types::Grass : !get_block_props(ground).is_solid) continue;
            const Block_Properties& above1 = get_block_props(chunks.get_block_world(bx, y + 1, bz));
            const Block_Properties& above2 = get_block_props(chunks.get_block_world(bx, y + 2, bz));
            if (above1.is_solid || above2.is_solid ||
                above1.state == Block_State::Liquid || above2.state == Block_State::Liquid) continue;
            { OC_ZONE("Mob spawn::biome");
              const auto biome = generator ? generator->try_biome_id(bx, y, bz)
                                           : std::optional<Biome_Id>{Biome_Id::Plains};
              if (!biome) {
                  // A cold cave region may take hundreds of milliseconds. Prepare it on
                  // the generation workers and retry naturally on a later spawn attempt.
                  chunks.request_generation_region(chunk.x, chunk.z);
                  return std::nullopt;
              }
              if (!biome_allows(group, *biome)) return std::nullopt; }
            const glm::vec3 position(x, static_cast<float>(y) + height_above_ground, z);
            // Не создавать животных там, где они сразу уснут из-за высоты игрока.
            if (group != Spawn_Group::Hostile && std::abs(position.y - center.y) > 96.f) return std::nullopt;
            return position;
        }
        return std::nullopt;
    }

    // Сколько раз за один вызов пробуем найти место (каждая проба — поиск по столбу и биому).
    constexpr int k_spawn_attempts = 4;

    // Пересечение луча с AABB (slab-метод). Возвращает расстояние до входа в коробку или -1.
    float ray_aabb_distance(const glm::vec3& origin, const glm::vec3& dir,
                            const glm::vec3& box_min, const glm::vec3& box_max, float max_distance) {
        float t_min = 0.0f;
        float t_max = max_distance;
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(dir[axis]) < 1e-6f) {
                if (origin[axis] < box_min[axis] || origin[axis] > box_max[axis]) return -1.0f;
                continue;
            }
            float t1 = (box_min[axis] - origin[axis]) / dir[axis];
            float t2 = (box_max[axis] - origin[axis]) / dir[axis];
            if (t1 > t2) std::swap(t1, t2);
            t_min = std::max(t_min, t1);
            t_max = std::min(t_max, t2);
            if (t_min > t_max) return -1.0f;
        }
        return t_min;
    }

    // Видно ли точку to из точки from: луч не должен пересекать непрозрачные блоки.
    // Exact crossed-cell traversal; no procedural fallback on missing chunks.
    bool has_line_of_sight(const Chunk_Manager& chunks, const glm::vec3& from, const glm::vec3& to) {
        glm::ivec3 section{0}; const Chunk* resident=nullptr; bool initialized=false;
        return Mob_Vision::clear({from.x,from.y,from.z},{to.x,to.y,to.z},[&](int x,int y,int z){
            if(y<Config::world_min_y || y>Config::world_max_y) return true;
            const auto key=chunks.get_chunk_coords_for_world(x,y,z);
            if(!initialized || key!=section) {section=key;resident=chunks.get_chunk(key.x,key.y,key.z);initialized=true;}
            if(!resident) return true;
            return get_block_props(resident->get_block(x-key.x*Config::chunk_size,y-key.y*Config::chunk_height,z-key.z*Config::chunk_size)).is_solid;
        });
    }
    // Общая логика размножения для любого вида (Pig/Passive_Animal/Horse имеют breeding(), get_position(),
    // seek_towards() и is_dying()/kill()). Возвращает пары, у которых родился детёныш.
    template <class Animal>
    std::vector<std::pair<Animal*, Animal*>> find_breeding_pairs(std::vector<std::unique_ptr<Animal>>& animals,const glm::vec3* active_center=nullptr) {
        std::vector<std::pair<Animal*, Animal*>> born;
        Mob_Spatial_Bins lovers;
        auto active=[&](const Animal& a){if(a.is_dying()||!a.breeding().in_love())return false;if(!active_center)return true;const auto d=a.get_position()-*active_center;return glm::dot(d,d)<=72.f*72.f;};
        for(size_t i=0;i<animals.size();++i)if(active(*animals[i])){const auto p=animals[i]->get_position();lovers.add(p.x,p.z,i);}
        lovers.finish();
        for (size_t i = 0; i < animals.size(); ++i) {
            Animal& a = *animals[i];
            if (!active(a)) continue;

            // Ближайший влюблённый партнёр того же вида в радиусе поиска.
            Animal* partner = nullptr;
            float best = Config::animal_breed_search_radius;
            lovers.visit(a.get_position().x,a.get_position().z,Config::animal_breed_search_radius,[&](size_t j){
                if (i == j) return false;
                Animal& b = *animals[j];
                const float d = glm::length(glm::vec2(b.get_position().x - a.get_position().x,
                                                      b.get_position().z - a.get_position().z));
                if (d < best) { best = d; partner = &b; }
                return false;
            });
            if (!partner) continue;

            a.seek_towards(partner->get_position());
            // Пара считается один раз (индекс i < индекса партнёра).
            if (best < 1.6f && std::less<Animal*>{}(&a,partner)) born.emplace_back(&a, partner);
        }
        return born;
    }
    int index_of(Passive_Kind kind) { return static_cast<int>(kind); }
    int index_of(Hostile_Kind kind) { return static_cast<int>(kind); }
}

// --- Жизненный цикл ---------------------------------------------------------------------------

void Mobs_Update::clear() {
    m_sleeping_wild.clear();m_wild_restore_grace=0;
    m_aquatic.clear(); m_ridden_slime=nullptr; m_target_aquatic=nullptr; m_aquatic_spawn_ticks=0; m_aquatic_kind_cursor=0; m_aquatic_school=0; m_pet_tick=0; m_pet_catch_cursor=0; m_fauna_positions.clear();m_fauna_bins.clear();
    m_navigation.clear();
    m_solar_blast_proposer=nullptr;
    m_bosses.clear();
    m_knights.clear();
    m_target_boss = nullptr;
    m_target_knight = nullptr;
    m_pigs.clear();
    m_cows.clear();
    m_sheep.clear();
    m_chickens.clear();
    m_horses.clear();
    m_hostiles.clear();
    m_ridden_horse = nullptr;
    m_ride_input = Horse_Ride_Input{};
    m_dismount_requested = false;
    m_herd_update_timer = 0.0f;
    m_horse_herd_timer = 0.0f;
    m_target_kind = Target_Kind::None;
    m_target_boss_part = -1;
    m_target_pig = nullptr;
    m_target_passive = nullptr;
    m_target_horse = nullptr;
    m_target_hostile = nullptr;
    m_target_boss = nullptr;
    m_target_knight = nullptr;
}

void Mobs_Update::shutdown() {
    clear();
    // Mob::load() кэширует Mob_Model в статической мапе. Очистка списков не убивает модель, пока
    // жив кэш, поэтому кэш сбрасывается здесь, пока GL-контекст ещё жив (см. Mob.h::clear_model_cache).
    Mob::clear_model_cache();
}

void Mobs_Update::reset_timers() {
    m_attack_cooldown = 0;
    m_pig_respawn_cooldown = 0.0f;
    m_passive_respawn_cooldown = {};
    m_hostile_respawn_cooldown.fill(0.f);
    m_dungeon_spawner_ticks=0;
    m_horse_respawn_cooldown = 0.0f;
}

void Mobs_Update::set_hostiles_enabled(bool enabled) {
    m_hostiles_enabled = enabled;
    if (!enabled) {
        m_sleeping_wild.remove_if([](const Record& r){return Wild_Mob_Save::hostile_record(r);});
        m_hostiles.clear();
        m_target_hostile = nullptr;
        if (m_target_kind == Target_Kind::Hostile) m_target_kind = Target_Kind::None;
    }
}

std::vector<std::unique_ptr<Passive_Animal>>& Mobs_Update::passive_list(Passive_Kind kind) {
    return kind == Passive_Kind::Chicken ? m_chickens : kind == Passive_Kind::Sheep ? m_sheep : m_cows;
}

// --- Тики ------------------------------------------------------------------------------------

void Mobs_Update::set_celestial_reward(Boss& boss,bool player_credit,bool award_xp) {
    const bool sun=boss.kind()==Boss_Kind::Sun_Princess;
    const bool moon=boss.kind()==Boss_Kind::Moon_Princess;
    if (!sun&&!moon) {
        if (player_credit) m_celestial_progress.note_player_win(false,false);
        return;
    }
    if (boss.pending_reward()) return;
    static thread_local std::mt19937 reward_rng{std::random_device{}()};
    const auto roll=[](int lo,int hi){return std::uniform_int_distribution<int>(lo,hi)(reward_rng);};
    Boss::Reward_Plan plan;
    if (sun) {
        plan.items[plan.count++]={Celestial_Progress::halo,1};
    } else {
        const bool both=boss.moon_prior_sun().value_or(m_celestial_progress.sun_defeated);
        const bool amulet=both||roll(1,100)<=5+2*int(m_celestial_progress.other_wins);
        if (both||!amulet||roll(1,2)==1) plan.items[plan.count++]={Celestial_Progress::mantle,1};
        if (amulet) plan.items[plan.count++]={Celestial_Progress::amulet,1};
    }
    if (award_xp) plan.xp=roll(30,50);
    boss.pending_reward()=std::move(plan);
    if (player_credit) m_celestial_progress.note_player_win(sun,moon);
    else if (sun) m_celestial_progress.sun_defeated=true;
}

void Mobs_Update::publish_celestial_rewards(Dropped_Item_Manager& drops) {
    for (auto& boss:m_bosses) {
        auto& plan=boss->pending_reward();
        if (!plan||!boss->death_loot_ready()) continue;
        std::function<void()> publish;
        if (!drops.prepare_mob_rewards(boss->get_position(),{plan->items.data(),plan->count},plan->xp,publish))
            continue; // До следующего тика или снимка план остаётся у босса.
        publish();
        plan.reset();
    }
}
void Mobs_Update::confirm_solar_blast() noexcept {
    if (m_solar_blast_proposer) m_solar_blast_proposer->confirm_solar_blast();
    m_solar_blast_proposer=nullptr;
}

Mob_Result Mobs_Update::update_tick(float dt, const Mob_Player_View& player, Chunk_Manager& chunks, Dropped_Item_Manager& drops) {
    Mob_Result result;
    m_solar_blast_proposer=nullptr;
    m_spawn_radius = std::clamp(player.spawn_radius,1.f,96.f); // local wild simulation, independent of visual distance
    m_difficulty = player.difficulty;
    m_night = player.night;
    const float limit = m_spawn_radius * 1.5f;
    const auto far = [&](const auto& mob) {
        const auto p=mob->get_position();const auto d=p-player.position;
        if(d.x*d.x+d.z*d.z>limit*limit||std::abs(d.y)>128.f)return true;
        return !aquatic_block(chunks,int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z))).has_value();
    };
    // Сброс прицела до удаления объектов, на которые он может указывать.
    m_target_kind = Target_Kind::None;
    m_target_boss_part = -1;
    m_target_pig = nullptr; m_target_passive = nullptr;
    m_target_horse = nullptr; m_target_hostile = nullptr;
    const auto prune = [&](auto& list) {
        std::erase_if(list,[&](const auto& mob){if(!far(mob)||(mob->is_dying()&&mob->leash))return false;if(!mob->is_dying())m_sleeping_wild.add(wild_record(*mob));return true;});
    };
    prune(m_pigs); prune(m_cows); prune(m_sheep); prune(m_chickens);
    // Pending slime offspring must not disappear on ordinary streaming eviction.
    std::erase_if(m_hostiles,[&](const auto& mob){
        if(!far(mob))return false;
        if(mob->splits_on_death()){
            if(!mob->is_removable())return false;
            auto r=Wild_Mob_Save::pending_split(mob->get_position(),mob->slime_tier());
            if(!Wild_Mob_Save::valid(r))return false;
            try {m_sleeping_wild.add(std::move(r));} catch(const std::bad_alloc&){return false;}
            return true;
        }
        // Do not unwind erase_if after moving previously accepted owners.
        try {if(!mob->is_dying())m_sleeping_wild.add(wild_record(*mob));}
        catch(const std::bad_alloc&){return false;}
        return true;
    });
    { OC_ZONE("Mobs tick::navigation snapshots"); m_navigation.tick(chunks,player.position); }
    m_horses.erase(std::remove_if(m_horses.begin(), m_horses.end(),
        [&](const auto& horse) { if(horse.get()==m_ridden_horse||horse->is_tamed()||!far(horse))return false; if(!horse->is_dying())m_sleeping_wild.add(wild_record(*horse));return true; }), m_horses.end());
    m_target_aquatic=nullptr;
    if(m_wild_restore_grace)--m_wild_restore_grace;
    { OC_ZONE("Mobs tick::wake wild"); wake_wild(player,chunks); }
    { OC_ZONE("Mobs tick::aquatic"); update_aquatic(dt,player,chunks,result,drops); }
    { OC_ZONE("Mobs tick::hostiles"); update_hostiles(dt,player,chunks,drops,result); }
    if (!m_knights.empty()) {
        OC_ZONE("Mobs tick::knights");
        Knight_Player_View knight_view;
        knight_view.position = player.position;
        knight_view.velocity = player.velocity;
        knight_view.forward = player.forward;
        knight_view.eye_height = player.eye_height;
        knight_view.body_height = player.body_height;
        knight_view.alive = player.alive;
        knight_view.visibility_factor = player.visibility_factor;
        knight_view.armor=player.armor;
        for (auto& knight : m_knights) {
            const auto prev=knight->get_state();const auto oldPhase=knight->get_phase();
            const auto r=knight->update(dt,knight_view,chunks,&m_navigation);
            result.add_player_hit(Celestial_Progress::incoming_damage(r.player_damage,player.horizontal_speed,
                Config::player_move_speed*Config::player_sprint_speed_multiplier),r.contact_source);
            if(knight->get_state()!=prev){auto state=knight->get_state();if(state==Knight_State::Windup)result.sound(Audio::Sound::Metal,knight->get_position(),.95f,3);
                else if(state==Knight_State::Attacking||state==Knight_State::Jumping)result.sound(Audio::Sound::Throw,knight->get_position(),.95f,3);
                else if(state==Knight_State::Recovery&&prev==Knight_State::Jumping)result.sound(Audio::Sound::Boom,knight->get_position(),.85f,3);}
            if(oldPhase!=knight->get_phase())result.sound(Audio::Sound::Colossus,knight->get_position(),1.f,4);
        }
        m_knights.erase(std::remove_if(m_knights.begin(), m_knights.end(),
                           [this](const std::unique_ptr<Knight_Ai>& knight) {
                               if (!knight->is_removable()) return false;
                               if (m_target_knight == knight.get()) {
                                   m_target_knight = nullptr;
                                   if (m_target_kind == Target_Kind::Knight) m_target_kind = Target_Kind::None;
                               }
                               return true;
                           }),
                        m_knights.end());
    }
    if (!m_bosses.empty()) {
        OC_ZONE("Mobs tick::bosses");
        Boss_Player_View boss_view;
        boss_view.position = player.position;
        boss_view.forward = player.forward;
        boss_view.alive = player.alive;
        boss_view.body_height = player.body_height;
        boss_view.visibility_factor = player.visibility_factor;
        boss_view.armor=player.armor;
        boss_view.eye_height=player.eye_height;
        boss_view.night=player.night;
        boss_view.wears_moon_amulet=player.wears_moon_amulet;
        boss_view.prior_sun_defeated=m_celestial_progress.sun_defeated;
        for (auto& boss : m_bosses) {
            if (boss->is_dying() && boss->kind()==Boss_Kind::Moon_Princess &&
                !boss->death_loot_ready()) {
                // После загрузки чанки приходят асинхронно. Незагруженную
                // землю нельзя считать пустотой и пролетать сквозь неё.
                const glm::ivec3 cell=glm::floor(boss->get_position());
                const int bottom=std::max(Config::world_min_y,cell.y-3);
                if (cell.y>=Config::world_min_y && cell.y<=Config::world_max_y &&
                    (!Environment_Damage::resident_block(chunks,cell.x,cell.y,cell.z) ||
                     !Environment_Damage::resident_block(chunks,cell.x,bottom,cell.z))) continue;
            }
            const auto r=boss->update(dt,boss_view,&chunks,&m_navigation);
            result.add_player_hit(Celestial_Progress::incoming_damage(r.player_damage,player.horizontal_speed,
                Config::player_move_speed*Config::player_sprint_speed_multiplier),r.contact_source);
            if (r.sun_fire_impact&&result.sun_fire_count<result.sun_fire_impacts.size())
                result.sun_fire_impacts[result.sun_fire_count++]=*r.sun_fire_impact;
            if (const auto& blast=r.solar_death_blast) {
                const auto& center=blast->center;
                if (Environment_Damage::resident_block(chunks,center.x,center.y,center.z)) {
                    result.solar_death_blast=blast;
                    m_solar_blast_proposer=boss.get();
                    boss_view.allow_solar_blast=false;
                }
            }
            if(r.player_damage>0)result.sound(Audio::Sound::Boom,boss->get_position(),.85f,3);
        }
        publish_celestial_rewards(drops);
        m_bosses.erase(std::remove_if(m_bosses.begin(), m_bosses.end(),
                       [this](const std::unique_ptr<Boss>& boss) {
                           if (!boss->is_removable()||boss->pending_reward()) return false;
                           if (m_target_boss == boss.get()) {
                               m_target_boss = nullptr;
                               if (m_target_kind == Target_Kind::Boss) m_target_kind = Target_Kind::None;
                           }
                           return true;
                       }),
                       m_bosses.end());
    }
    const auto update_leads=[&](auto& list){for(auto& mob:list){
        if(!mob->leash)continue;
        using Mode=Animal_Lead::Mode;
        const auto p=mob->get_position();
        glm::vec3 goal=player.position;
        bool broken=mob->is_dying()||(mob->leash.mode==Mode::Held&&!player.alive);
        if(!broken&&mob->leash.mode==Mode::Fence){
            const auto a=mob->leash.anchor;
            const auto type=aquatic_block(chunks,a.x,a.y,a.z);
            if(!type){mob->lead_goal(p);continue;}
            broken=get_block_props(*type).shape!=Block_Shape::Fence;
            goal=Animal_Lead::post(a)-glm::vec3(0,.7f,0);
        }
        if(broken||Animal_Lead::snapped(p,goal)){
            if(release_lead(mob->leash,p,drops))mob->lead_goal({});
        }else mob->lead_goal(goal);
    }};
    update_leads(m_pigs);update_leads(m_cows);update_leads(m_sheep);update_leads(m_chickens);
    m_pig_respawn_cooldown = std::max(0.0f, m_pig_respawn_cooldown - dt);
    { OC_ZONE("Mobs tick::spawn pigs"); if(player.overworld&&!m_wild_restore_grace)spawn_missing_pigs(player.position, chunks); }
    { OC_ZONE("Mobs tick::update pigs");
        Tick::parallel_for(m_pigs.size(), 8, [&](std::size_t i) { m_pigs[i]->update(dt, chunks, &m_navigation); });
    }

    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep, Passive_Kind::Chicken}) {
        const int i = index_of(kind);
        m_passive_respawn_cooldown[i] = std::max(0.0f, m_passive_respawn_cooldown[i] - dt);
        { OC_ZONE("Mobs tick::spawn passive"); if(player.overworld&&!m_wild_restore_grace)spawn_missing_passive(kind, player.position, chunks); }
        { OC_ZONE("Mobs tick::update passive");
            auto& animals = passive_list(kind);
            Tick::parallel_for(animals.size(), 8, [&](std::size_t index) { animals[index]->update(dt, chunks, &m_navigation); });
        }
}

    for(auto& chicken:m_chickens) if(chicken->egg_ready()) {
        std::function<void()> publish;
        if (!drops.prepare_mob_drop(chicken->get_position(),Item_Stack{Block_Types::Egg,1},publish)) continue;
        publish();
        chicken->commit_egg();
        result.sound(Audio::Sound::Chicken,chicken->get_position(),.6f,1);
    }
    { OC_ZONE("Mobs tick::herds"); update_herds(dt); }
    { OC_ZONE("Mobs tick::breeding"); update_breeding(player.position); }

    // Убитые животные исчезают, когда доиграна анимация падения (мясо выпало ещё в момент удара).
    m_pigs.erase(std::remove_if(m_pigs.begin(), m_pigs.end(),
                     [](const std::unique_ptr<Pig>& pig) { return pig->is_removable()&&!pig->leash; }),
                 m_pigs.end());

    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep, Passive_Kind::Chicken}) {
        auto& list = passive_list(kind);
        list.erase(std::remove_if(list.begin(), list.end(),
        [](const std::unique_ptr<Passive_Animal>& animal) { return animal->is_removable()&&!animal->leash; }),
        list.end());
    }
    return result;
}

// --- Враги -----------------------------------------------------------------------------------

void Mobs_Update::update_hostiles(float dt, const Mob_Player_View& player, Chunk_Manager& chunks,Dropped_Item_Manager& drops,Mob_Result& result) {
    OC_ZONE("Mobs::update_hostiles");
    const auto* worldgen=chunks.world_generator();
    const bool nether=worldgen && worldgen->get_dimension_id()==Dimension_Id::Nether;
    for (unsigned index=0;index<unsigned(Hostile_Kind::Count);++index) {
        const auto kind=Hostile_Kind(index);
        m_hostile_respawn_cooldown[index] = std::max(0.0f, m_hostile_respawn_cooldown[index] - dt);
        // Native Nether species only occur there; older Overworld mobs remain available
        // in the Overworld and to commands/spawners, but no longer fill Nether biomes.
        const bool natural=nether ? Nether_Fauna::is_native(kind)
                                  : (!Nether_Fauna::is_native(kind) &&
                                     (player.overworld || kind<Hostile_Kind::SporeCrawler));
        if (!m_wild_restore_grace && m_hostiles_enabled && natural) {
            OC_ZONE("Mobs tick::spawn hostiles");
            spawn_missing_hostiles(kind, player.position, chunks, player.sky_brightness, player.night_light_floor);
        }
    }
    // Рунические клетки просматриваем редко и только около игрока. Нет обхода всех
    // блоков мира, нет обращений к выгруженным чанкам и отдельного потока спавнеров.
    if (m_hostiles_enabled && player.overworld && !m_wild_restore_grace &&
        (++m_dungeon_spawner_ticks % 100u)==0u) {
        if (const auto* generator=chunks.world_generator()) {
            const auto sites=generator->nearby_dungeon_spawners(
                int(std::floor(player.position.x)),int(std::floor(player.position.z)),26);
            for(const auto& site:sites) {
                const auto delta=player.position-glm::vec3(site);
                const float distance2=delta.x*delta.x+delta.z*delta.z;
                if(distance2<36.f || distance2>24.f*24.f || std::abs(delta.y)>14.f)continue;
                const auto key=chunks.get_chunk_coords_for_world(site.x,site.y,site.z);
                if(!chunks.is_chunk_loaded(key.x,key.y,key.z) ||
                   chunks.get_block_world(site.x,site.y,site.z)!=Block_Types::Dungeon_Spawner)continue;
                unsigned nearby=0;
                for(const auto& enemy:m_hostiles) {
                    if(enemy->is_dying())continue;
                    const auto d=enemy->get_position()-glm::vec3(site);
                    if(glm::dot(d,d)<10.f*10.f)++nearby;
                    if(nearby>=4)break;
                }
                if(nearby>=4)continue;
                constexpr std::array<glm::ivec3,4> offsets={
                    glm::ivec3{2,0,0},glm::ivec3{-2,0,0},glm::ivec3{0,0,2},glm::ivec3{0,0,-2}
                };
                const auto off=offsets[(m_dungeon_spawner_ticks/100u+unsigned(site.x^site.z))%offsets.size()];
                const glm::ivec3 feet=site+off;
                const auto c=chunks.get_chunk_coords_for_world(feet.x,feet.y,feet.z);
                if(!chunks.is_chunk_loaded(c.x,c.y,c.z))continue;
                const auto light=chunks.get_packed_light_world(feet.x,feet.y,feet.z);
                if((light&15u)>7u || ((light>>4)&15u)>7u)continue;
                const auto type=((m_dungeon_spawner_ticks/100u+unsigned(site.x))&1u)
                    ?Hostile_Kind::Zombie:Hostile_Kind::Skeleton;
                auto mob=std::make_unique<Hostile_Mob>(type,"Dungeon guardian",
                    glm::vec3(feet)+glm::vec3(.5f,.02f,.5f));
                if(!mob->fits_at(mob->get_position(),chunks) || !mob->load_model())continue;
                m_hostiles.push_back(std::move(mob));
            }
        }
    }
    if (m_hostiles.empty()) return;

    // 1) Кто видит игрока: дистанция (вдвое меньше, если он крадётся) и луч через блоки.
    //    Пауки игрока видят только ночью.
    const glm::vec3 player_eye = player.position + glm::vec3(0.0f, player.eye_height, 0.0f);
    m_seen.assign(m_hostiles.size(), 0);
    auto& seen=m_seen;
    const bool enhanced=std::any_of(m_hostiles.begin(),m_hostiles.end(),[](const auto& h){return !h->is_dying()&&h->effects().has(Status_Effect::Night_Vision);});
    float target_light=1.f;
    if(enhanced){
        const auto pos=glm::ivec3(glm::floor(player_eye));
        const auto key=chunks.get_chunk_coords_for_world(pos.x,pos.y,pos.z);
        if(chunks.get_chunk(key.x,key.y,key.z))target_light=Effect_Perception::effective_light(chunks.get_packed_light_world(pos.x,pos.y,pos.z),player.sky_brightness,player.night_light_floor);
    }
    Tick::parallel_for(m_hostiles.size(), 8, [&](std::size_t i) {
        const Hostile_Mob& hostile = *m_hostiles[i];
        if (hostile.is_dying() || !player.alive) return;
        if (hostile.kind() == Hostile_Kind::Spider && !player.night) return;
        const float night_floor=hostile.effects().night_vision_floor();
        // Sample once outside the parallel loop; no generation, no light changes.
        const float range = Effect_Perception::range(hostile.stats().detect_range * (player.sneaking ? .5f : 1.f),player.visibility_factor,night_floor,target_light);
        const glm::vec3 d = player.position - hostile.get_position();
        const float horizontal_sq = d.x*d.x+d.z*d.z;
        if (horizontal_sq > range*range || std::abs(d.y) > range * 0.5f) return;
        if(Nether_Fauna::territorial(hostile.kind())&&!hostile.is_aggro()&&horizontal_sq>8.0f*8.0f)return;
        if(hostile.kind()==Hostile_Kind::RiftScarab&&!hostile.is_aggro()){
            const auto to=hostile.get_position()-player.position;
            if(!Hostile_Rules::territorial(glm::dot(to,to)))return;
        }
        seen[i] = has_line_of_sight(chunks, hostile.get_eye(), player_eye);
    });
    // One alert per recipient; repeating the same alert from every witness has no effect.
    m_witness_bins.clear(); m_witness_bins.reserve(m_hostiles.size());
    m_hostile_bins.clear(); m_hostile_bins.reserve(m_hostiles.size());
    for (size_t i=0;i<seen.size();++i) {
        if(m_hostiles[i]->is_dying()) continue;
        const auto p=m_hostiles[i]->get_position();
        if(seen[i]) m_witness_bins.add(p.x,p.z,i);
        m_hostile_bins.add(p.x,p.z,i);
    }
    m_witness_bins.finish(); m_hostile_bins.finish();
    constexpr float alert_sq = Config::hostile_alert_radius * Config::hostile_alert_radius;
    for (size_t j=0; j<m_hostiles.size(); ++j) {
        if (seen[j] || m_hostiles[j]->is_dying() || !player.alive || player.visibility_factor<1.f || m_hostiles[j]->kind()==Hostile_Kind::RiftScarab ||
            (Nether_Fauna::territorial(m_hostiles[j]->kind())&&!m_hostiles[j]->is_aggro()) ||
            (m_hostiles[j]->kind()==Hostile_Kind::Spider && !player.night)) continue;
        const auto pos = m_hostiles[j]->get_position();
        if (m_witness_bins.visit(pos.x,pos.z,Config::hostile_alert_radius,[&](size_t i){
            const auto d=m_hostiles[i]->get_position()-pos;
            return d.x*d.x+d.z*d.z<=alert_sq && std::abs(d.y)<=8.f;
        })) m_hostiles[j]->alert(player.position);
    }

    // Local prey acquisition; stable index tie break independent of cell order.
    m_horse_bins.clear(); m_horse_bins.reserve(m_horses.size());
    for(size_t i=0;i<m_horses.size();++i) if(!m_horses[i]->is_dying()) {
        const auto p=m_horses[i]->get_position(); m_horse_bins.add(p.x,p.z,i);
    }
    m_horse_bins.finish();
    m_spider_prey.assign(m_hostiles.size(),nullptr);
    auto& spider_prey=m_spider_prey;
    for(size_t i=0;i<m_hostiles.size();++i) {
        const auto& h=*m_hostiles[i];
        if(h.is_dying() || h.kind()!=Hostile_Kind::Spider) continue;
        const auto pos=h.get_position();
        float best=h.stats().detect_range*h.stats().detect_range; size_t best_index=m_horses.size();
        m_horse_bins.visit(pos.x,pos.z,h.stats().detect_range,[&](size_t j){
            const auto d=m_horses[j]->get_position()-pos;
            const float d2=d.x*d.x+d.z*d.z;
            const float prey_range=Effect_Perception::range(h.stats().detect_range,m_horses[j]->effects().visibility_factor());
            if(d2>prey_range*prey_range)return false;
            if(std::abs(d.y)<=prey_range*.5f && (d2<best || (d2==best && j<best_index))) {best=d2;best_index=j;}
            return false;
        });
        if(best_index<m_horses.size()) spider_prey[i]=m_horses[best_index].get();
    }

    // 4) Обновление: погоня, удар в упор, блуждание. Удар по лошади — отдельно от удара по игроку.
    Hostile_Context context;
    context.player_position = player.position;
    context.player_alive = player.alive;
    context.player_speed = player.horizontal_speed;
    m_hostile_contexts.resize(m_hostiles.size());
    m_hostile_results.resize(m_hostiles.size());
    auto& contexts=m_hostile_contexts;
    auto& results=m_hostile_results;
    for (size_t i = 0; i < m_hostiles.size(); ++i) {
        Hostile_Mob& hostile = *m_hostiles[i];
        context.player_seen = seen[i];
        context.player_targetable = (hostile.kind() != Hostile_Kind::Spider || player.night) && (hostile.kind()!=Hostile_Kind::SporeCrawler || player.survival);
        if (Nether_Fauna::territorial(hostile.kind()) && !hostile.is_aggro()) {
            const auto d=player.position-hostile.get_position();
            context.player_seen = context.player_seen && (d.x*d.x+d.z*d.z <= 8.0f*8.0f);
        }
        context.allow_daylight_burning = player.overworld;
        context.daylight_strength = player.sky_brightness;
        Horse* prey = spider_prey[i];
        context.prey_valid = prey != nullptr;
        context.prey_seen = false;
        context.prey_token = reinterpret_cast<std::uintptr_t>(prey);
        context.separation = glm::vec3(0.f);
        const auto pos=hostile.get_position();
        unsigned neighbors=0;
        if(!hostile.is_dying()) m_hostile_bins.visit(pos.x,pos.z,2.f,[&](size_t j){
            if(j==i) return false;
            auto d=pos-m_hostiles[j]->get_position();
            if(std::abs(d.y)>1.6f) return false;
            d.y=0.f;
            const float d2=glm::dot(d,d);
            if(d2>=4.f) return false;
            if(d2<.0001f) d=glm::vec3(i<j?-1.f:1.f,0.f,0.f);
            else d*=1.f/std::sqrt(d2);
            context.separation+=d*(1.f-std::sqrt(d2)*.5f);
            return ++neighbors>=8;
        });
        if(neighbors) context.separation/=static_cast<float>(neighbors);
        if (prey) {
            context.prey_min = prey->get_hitbox_min();
            context.prey_max = prey->get_hitbox_max();
            context.prey_position = 0.5f * (context.prey_min + context.prey_max);
            const auto d=context.prey_position-pos;
            const float reach=hostile.stats().attack_reach+2.f;
            if(d.x*d.x+d.z*d.z<=reach*reach)
                context.prey_seen=has_line_of_sight(chunks,hostile.get_eye(),context.prey_position);
        }
        contexts[i] = context;
    }
    Tick::parallel_for(m_hostiles.size(), 8, [&](std::size_t i) {
        if(!m_hostiles[i]->has_recoverable_armor())
            results[i] = m_hostiles[i]->update(dt,chunks,contexts[i],&m_navigation);
    });
    for(std::size_t i=0;i<m_hostiles.size();++i){
        auto& mob=*m_hostiles[i];
        if(mob.has_recoverable_armor())with_hostile_armor(mob,drops,[&](Death_Admission admission){
            results[i]=mob.update(dt,chunks,contexts[i],&m_navigation,admission);
            return mob.is_dying();
        });
    }
    for (std::size_t i=0; i<m_hostiles.size(); ++i) {
        auto& hostile = *m_hostiles[i];
        auto* prey = spider_prey[i];
        const auto& r = results[i];
        if(r.spore_charge)result.sound(Audio::Sound::SporeCrawler,hostile.get_position(),1.f,4);
        if(r.teleport)result.sound(Audio::Sound::RiftScarab,hostile.get_position(),.9f,3);
        if(r.hop)result.sound(Audio::Sound::Slime,hostile.get_position(),.6f,2);
        if(r.throw_potion&&player.survival){auto from=hostile.get_eye();auto to=player.position+glm::vec3(0,player.eye_height*.55f,0);result.witch_throws.push_back({from,Hostile_Extras::launch_velocity(from,to,Config::mob_gravity),(hostile.kind()==Hostile_Kind::Skeleton||hostile.kind()==Hostile_Kind::EchoWailer)?Block_Types::Arrow:Block_Types::Potion_Slowness});result.sound((hostile.kind()==Hostile_Kind::Skeleton||hostile.kind()==Hostile_Kind::EchoWailer)?Audio::Sound::Throw:Audio::Sound::Witch,from,.8f,3);}
        if(r.explode&&!result.hostile_explosion&&!hostile.is_dying()){
            result.hostile_explosion=glm::ivec3(glm::floor(hostile.get_position()));hostile.kill();
            m_hostile_respawn_cooldown[index_of(hostile.kind())]=Config::hostile_respawn_delay;
        }
        result.add_player_hit(r.player_damage,hostile.get_position());
        if(r.player_damage>0||r.hit_horse)result.sound(Audio::Sound::Hit,hostile.get_position(),.7f,2);
        if (r.hit_horse && prey && !prey->is_dying()) {
            const glm::vec3 pos = prey->get_position();
            const float before = prey->get_health();
            if (prey->take_damage(r.horse_damage, hostile.get_position())) {
                m_horse_respawn_cooldown = Config::horse_respawn_delay;
            }
            if (prey->get_health() < before) notify_peaceful_mobs(pos, hostile.get_position(), prey->is_dying());
        }
    }

    // Per-parent transaction: reserve publication before removing the dead owner.
    const auto parents=m_hostiles.size();
    for(std::size_t j=0;j<parents;++j){
        auto* parent=m_hostiles[j].get(); // stable even if vector reallocates
        if(!parent->is_removable()||!parent->splits_on_death())continue;
        const bool committed=publish_slime_split(m_hostiles,parent->slime_tier(),parent->get_position(),player.position,chunks);
        if(committed)parent->finish_split();
    }
    std::erase_if(m_hostiles,[](const auto& hostile){return hostile->is_removable()&&!hostile->splits_on_death();});
}

// --- По кадрам: лошади и езда (КОМПРОМИСС) ---------------------------------------------------

Mob_Result Mobs_Update::update_frame(float dt, const Mob_Player_View& player, const Mob_Blocked_Fn& blocked,
                                     Chunk_Manager& chunks) {
    OC_ZONE("Mobs::update_frame");
    Mob_Result result;
    Mob_Player_View current = player;

    if(m_ridden_slime){
        if(!current.alive || m_ridden_slime->is_dying() || glm::length(current.position-m_last_seat_position)>3.f)
            result=dismount(false,current,blocked);
        else if(m_dismount_requested) result=dismount(true,current,blocked);
    }
    if (m_ridden_horse) {
        // Игрока унесло с седла без нашего ведома (/tp, респавн после смерти, смена мира) или
        // лошадь погибла — слезаем там, где он оказался.
        if (!current.alive || m_ridden_horse->is_dying() ||
            glm::length(current.position - m_last_seat_position) > 3.0f) {
            result = dismount(false, current, blocked);
        } else if (m_dismount_requested) {
            result = dismount(true, current, blocked);
        }
    }
    m_dismount_requested = false;
    if (result.set_player_position) current.position = result.player_position;

    if(current.overworld&&!m_wild_restore_grace)spawn_missing_horses(current.position, chunks);

    m_hostile_bins.clear(); m_hostile_bins.reserve(m_hostiles.size());
    for(size_t i=0;i<m_hostiles.size();++i) if(!m_hostiles[i]->is_dying() && m_hostiles[i]->kind()==Hostile_Kind::Spider) {
        const auto p=m_hostiles[i]->get_position();m_hostile_bins.add(p.x,p.z,i);
    }
    m_hostile_bins.finish();
    const auto nearest_spider=[&](const glm::vec3& pos) -> Hostile_Mob* {
        float best=Config::horse_hunt_range*Config::horse_hunt_range; size_t index=m_hostiles.size();
        m_hostile_bins.visit(pos.x,pos.z,Config::horse_hunt_range,[&](size_t i){
            if(m_hostiles[i]->is_dying()) return false;
            const auto d=m_hostiles[i]->get_position()-pos; const float d2=glm::dot(d,d);
            const float range=Effect_Perception::range(Config::horse_hunt_range,m_hostiles[i]->effects().visibility_factor());
            if(d2>range*range)return false;
            if(d2<best || (d2==best && i<index)) {best=d2;index=i;}
            return false;
        });
        return index<m_hostiles.size()?m_hostiles[index].get():nullptr;
    };
    m_horse_herd_timer -= dt;
    if (m_horse_herd_timer <= 0.0f) {
        m_horse_herd_timer = 0.65f;
        m_horse_bins.clear(); m_horse_bins.reserve(m_horses.size());
        for(size_t i=0;i<m_horses.size();++i) if(!m_horses[i]->is_dying()) {
            const auto p=m_horses[i]->get_position();m_horse_bins.add(p.x,p.z,i);
        }
        m_horse_bins.finish();
        for (auto& horse : m_horses) {
            const Horse_State state = horse->get_ai().get_state();
            if (horse->is_dying() || horse->has_rider() || horse->is_tamed() || horse->breeding().in_love() ||
                state == Horse_State::Flee || state == Horse_State::Scared ||
                state == Horse_State::Taming || state == Horse_State::Ridden) continue;
            // Keep spider hunting above herd cohesion in the original horse AI.
            if(nearest_spider(horse->get_position())) continue;
            float nearest_dist = 100.0f;
            const Horse* nearest = nullptr;
            const auto pos=horse->get_position();
            m_horse_bins.visit(pos.x,pos.z,10.f,[&](size_t j){
                const auto& other=m_horses[j];
                if(horse.get()==other.get()) return false;
                const auto d=other->get_position()-pos;
                const float r2=d.x*d.x+d.z*d.z;
                if(std::abs(d.y)<3.f && r2<nearest_dist) {nearest_dist=r2;nearest=other.get();}
                return false;
            });
            if (nearest && nearest_dist > 4.0f * 4.0f) horse->seek_towards(nearest->get_position());
        }
    }

    Horse_Context context;
    context.player_position = current.position;
    context.player_sneaking = current.sneaking;
    context.player_alive = current.alive;
    const Horse_Ride_Input no_input{};

    // Событие «нажали Ctrl» (sprint_toggle) действует один кадр: забираем его и сбрасываем.
    const Horse_Ride_Input ride = m_ride_input;
    m_ride_input.sprint_toggle = false;
    m_ride_input.jump = false;

    // Лошади бьют пауков, которые рядом (и без всадника). Удар применяется здесь же.
    for (auto& horse : m_horses) {
        if(horse.get()!=m_ridden_horse && horse->is_tamed()) {
            const auto p=horse->get_position();const auto d=p-current.position;
            if(glm::dot(d,d)>72.f*72.f)continue;
            const auto c=chunks.get_chunk_coords_for_world(int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));
            if(!chunks.is_chunk_loaded(c.x,c.y,c.z))continue;
        }
        Horse_Context horse_context = context;
        Hostile_Mob* prey = nullptr;
        if(!horse->is_dying()) prey=nearest_spider(horse->get_position());
        if (prey) {
            horse_context.prey_valid = true;
            horse_context.prey_min = prey->get_hitbox_min();
            horse_context.prey_max = prey->get_hitbox_max();
        }
        horse->update(dt, chunks, horse_context, horse.get() == m_ridden_horse ? ride : no_input, &m_navigation);
        const Horse_Attack_Result hit = horse->consume_attack();
        if (!horse->is_dying() && hit.hit && prey && !prey->is_dying() && has_line_of_sight(chunks,horse->get_position()+glm::vec3(0,1,0),prey->get_eye()) && prey->take_damage(hit.damage, horse->get_position())) {
            m_hostile_respawn_cooldown[index_of(Hostile_Kind::Spider)] = Config::hostile_respawn_delay;
        }
    }

    if (m_ridden_horse) {
        if (m_ridden_horse->is_dying()) {
            result = dismount(false, current, blocked);
        } else if (m_ridden_horse->consume_throw_request()) {
            // Дикая лошадь сбросила всадника.
            result = dismount(true, current, blocked);
        } else {
            // Седло тянет игрока за собой: позиция всадника = позиция седла.
            m_last_seat_position = m_ridden_horse->get_seat_position();
            result.set_player_position = true;
            result.player_position = m_last_seat_position;
        }
    }

    // Убитые лошади исчезают, когда доиграна анимация падения.
    m_horses.erase(std::remove_if(m_horses.begin(), m_horses.end(),
                       [this](const std::unique_ptr<Horse>& horse) {
                           if (!horse->is_removable()) return false;
                           if (horse.get() == m_ridden_horse) m_ridden_horse = nullptr;
                           return true;
                       }),
                   m_horses.end());
    m_horse_respawn_cooldown = std::max(0.0f, m_horse_respawn_cooldown - dt);
    return result;
}

Mob_Result Mobs_Update::dismount(bool place_beside, const Mob_Player_View& player, const Mob_Blocked_Fn& blocked) {
    Mob_Result result;
    if(m_ridden_slime){
        const auto seat=m_ridden_slime->seat();
        if(place_beside && blocked && blocked(seat))return result;
        m_ridden_slime=nullptr;m_ride_input={};
        result.set_riding=true;result.riding=false;
        result.set_player_position=place_beside;result.player_position=seat;
        return result;
    }
    Horse* horse = m_ridden_horse;
    if (!horse) return result;
    m_ridden_horse = nullptr;

    glm::vec3 position = player.position;
    if (place_beside) {
        // Ставим рядом с лошадью на свободное место: слева, справа, сзади, спереди.
        const glm::vec3 horse_position = horse->get_position();
        const float yaw = glm::radians(horse->get_yaw_degrees());
        const glm::vec3 forward(std::sin(yaw), 0.0f, std::cos(yaw));
        const glm::vec3 left(std::cos(yaw), 0.0f, -std::sin(yaw));
        const glm::vec3 offsets[] = { left * 1.3f, -left * 1.3f, -forward * 1.6f, forward * 1.6f };

        bool found = false;
        for (const glm::vec3& offset : offsets) {
            const glm::vec3 candidate = horse_position + offset + glm::vec3(0.0f, 0.05f, 0.0f);
            if (!blocked(candidate)) {
                position = candidate;
                found = true;
                break;
            }
        }
        if (!found) position = horse_position + glm::vec3(0.0f, Config::horse_height + 0.1f, 0.0f);
    }

    horse->dismount(position);
    m_ride_input = Horse_Ride_Input{};
    result.set_player_position = true;
    result.player_position = position;
    result.set_riding = true;
    result.riding = false;
    return result;
}

Mob_Result Mobs_Update::mount(Horse& horse, const Mob_Player_View& player) {
    Mob_Result result;
    if (is_riding() || !player.alive) return result;
    if (!horse.mount()) return result;

    m_ridden_horse = &horse;
    m_last_seat_position = horse.get_seat_position();
    m_dismount_requested = false;

    result.set_riding = true;
    result.riding = true;
    result.cancel_block_actions = true;
    result.set_player_position = true;
    result.player_position = m_last_seat_position;
    return result;
}

// --- Отладка (F3+F4) -------------------------------------------------------------------------

Mobs_Update::Mob_Debug_Counts Mobs_Update::debug_counts() const {
    const auto alive = [](const auto& list) {
        int n = 0;
        for (const auto& mob : list) {
            if (!mob->is_dying()) ++n;
        }
        return n;
    };
    Mob_Debug_Counts counts;
    counts.hostile = alive(m_hostiles) + alive(m_bosses) + alive(m_knights);
    counts.passive = alive(m_aquatic) + alive(m_pigs) + alive(m_cows) + alive(m_sheep) + alive(m_chickens) + alive(m_horses);
    return counts;
}

namespace {

std::string format_float(const char* fmt, float value) {
    char buffer[96];
    std::snprintf(buffer, sizeof(buffer), fmt, value);
    return buffer;
}

std::string describe_breeding(const Breeding_State& breeding) {
    if (breeding.is_baby()) return "baby, grows up in " + format_float("%.0f", breeding.grow_left) + " s";
    std::string text = "adult";
    if (breeding.in_love()) text += ", in love (" + format_float("%.0f", breeding.love_left) + " s)";
    if (breeding.cooldown_left > 0.0f) text += ", breeding cooldown " + format_float("%.0f", breeding.cooldown_left) + " s";
    return text;
}

std::string describe_hunger(int hunger) {
    if (hunger >= 50) return "hungry";
    if (hunger <= 10) return "full";
    return "satisfied";
}

const char* passive_kind_name(Passive_Kind kind) {
    return passive_stats(kind).label;
}

const char* hostile_kind_name(Hostile_Kind kind) {
    switch (kind) {
        case Hostile_Kind::Zombie: return "Zombie";
        case Hostile_Kind::Skeleton: return "Skeleton";
        case Hostile_Kind::Spider: return "Spider";
        case Hostile_Kind::SporeCrawler:return "Spore Crawler";
        case Hostile_Kind::RiftScarab:return "Rift Scarab";
        case Hostile_Kind::Witch:return "Witch";
        case Hostile_Kind::Slime:return "Slime";
        case Hostile_Kind::DuskHarrow:return "Dusk Harrow";
        case Hostile_Kind::Emberback:return "Emberback";
        case Hostile_Kind::BloodrootFang:return "Bloodroot Fang";
        case Hostile_Kind::AzurePhantom:return "Azure Phantom";
        case Hostile_Kind::EchoWailer:return "Echo Wailer";
        case Hostile_Kind::BasaltHopper:return "Basalt Hopper";
    }
    return "Hostile";
}

const char* knight_state_name(Knight_State state) {
    switch (state) {
        case Knight_State::Dormant: return "Dormant";
        case Knight_State::Chase: return "Chase";
        case Knight_State::Windup: return "Windup";
        case Knight_State::Attacking: return "Attacking";
        case Knight_State::Jumping: return "Jumping";
        case Knight_State::Recovery: return "Recovery";
        case Knight_State::Returning: return "Returning";
        case Knight_State::Dead: return "Dead";
    }
    return "Unknown";
}

const char* knight_attack_name(Knight_Attack attack) {
    switch (attack) {
        case Knight_Attack::None: return "None";
        case Knight_Attack::Swipe: return "Swipe";
        case Knight_Attack::Double_Swipe: return "Double Swipe";
        case Knight_Attack::Ground_Slam: return "Ground Slam";
        case Knight_Attack::Charge: return "Charge";
        case Knight_Attack::Leap_Strike: return "Leap Strike";
        case Knight_Attack::Shockwave: return "Shockwave";
        case Knight_Attack::Spin_Attack: return "Spin Attack";
        case Knight_Attack::Rage_Strike: return "Rage Strike";
        case Knight_Attack::Count: break;
    }
    return "Unknown";
}

const char* knight_pattern_name(Knight_Player_Pattern pattern) {
    switch (pattern) {
        case Knight_Player_Pattern::None: return "Learning";
        case Knight_Player_Pattern::Rear_Flank: return "Rear flank";
        case Knight_Player_Pattern::Orbit_Left: return "Orbit left";
        case Knight_Player_Pattern::Orbit_Right: return "Orbit right";
        case Knight_Player_Pattern::Kiting: return "Kiting";
        case Knight_Player_Pattern::Repeated_Jump: return "Jump spam";
        case Knight_Player_Pattern::Melee_Spam: return "Melee spam";
        case Knight_Player_Pattern::Straight_Rush: return "Straight rush";
        case Knight_Player_Pattern::Count: break;
    }
    return "Unknown";
}

}  // namespace

std::vector<std::string> Mobs_Update::debug_target_lines() const {
    std::vector<std::string> lines;
    if (m_target_kind == Target_Kind::None) {
        lines.emplace_back("Target: none (look at an animal or monster)");
        return lines;
    }

    const Status_Effects* effects=nullptr;
    if(m_target_pig)effects=&m_target_pig->effects();else if(m_target_passive)effects=&m_target_passive->effects();else if(m_target_horse)effects=&m_target_horse->effects();else if(m_target_hostile)effects=&m_target_hostile->effects();else if(m_target_boss)effects=&m_target_boss->effects();else if(m_target_knight)effects=&m_target_knight->effects();else if(m_target_aquatic)effects=&m_target_aquatic->effects();
    if(effects)for(const auto& e:effects->slots())lines.push_back(std::string(effect_name(e.effect))+" "+std::to_string(e.amplifier+1)+" ("+std::to_string(int(std::ceil(e.remaining)))+"s)");
    lines.push_back(std::string("Hit zone: ") + mob_hit_zone_name(m_target_hit_zone) +
                    "  multiplier: " + format_float("%.2f", mob_hit_zone_damage_multiplier(m_target_hit_zone)));
    switch (m_target_kind) {
        case Target_Kind::Pig: {
            const Pig& pig = *m_target_pig;
            const Pig_AI& ai = pig.get_ai();
            lines.push_back("Target: Pig \"" + ai.get_name() + "\"");
            lines.push_back("HP: " + format_float("%.1f", pig.get_health()) + " / " + format_float("%.1f", Config::pig_max_health));
            lines.push_back("State: " + ai.get_state_name());
            lines.push_back("Hunger: " + std::to_string(ai.get_hunger()) + " (" + describe_hunger(ai.get_hunger()) + ")"
                            + "  Energy: " + std::to_string(ai.get_energy())
                            + "  Happiness: " + std::to_string(ai.get_happiness()));
            lines.push_back("Age: " + describe_breeding(m_target_pig->breeding()));
            if (pig.is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Passive: {
            const Passive_Animal& animal = *m_target_passive;
            lines.push_back(std::string("Target: ") + passive_kind_name(animal.kind()));
            lines.push_back("HP: " + format_float("%.1f", animal.get_health()) + " / " + format_float("%.1f", animal.stats().max_health));
            lines.push_back(std::string("Panicking: ") + (animal.is_panicking() ? "yes" : "no"));
            lines.push_back("Age: " + describe_breeding(m_target_passive->breeding()));
            if (animal.is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Horse: {
            const Horse& horse = *m_target_horse;
            const Horse_AI& ai = horse.get_ai();
            lines.emplace_back("Target: Horse \"" + ai.get_name() + "\"");
            lines.push_back("HP: " + format_float("%.1f", horse.get_health()) + " / " + format_float("%.1f", Config::horse_max_health));
            lines.push_back("State: " + ai.get_state_name());
            lines.push_back("Hunger: " + format_float("%.0f", static_cast<float>(ai.get_hunger())) + " (" + describe_hunger(static_cast<int>(ai.get_hunger())) + ")"
                            + "  Energy: " + format_float("%.0f", ai.get_energy())
                            + "  Fear: " + format_float("%.0f", ai.get_fear()));
            lines.push_back(std::string("Tamed: ") + (horse.is_tamed() ? "yes" : "no")
                            + (horse.is_tamed() ? "" : " (progress " + format_float("%.0f", horse.get_taming_progress() * 100.0f) + "%)")
                            + "  Rider: " + (horse.has_rider() ? "yes" : "no"));
            lines.push_back("Age: " + describe_breeding(m_target_horse->breeding()));
            if (horse.is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Hostile: {
            const Hostile_Mob& hostile = *m_target_hostile;
            lines.push_back(std::string("Target: ") + hostile_kind_name(hostile.kind()));
            lines.push_back("HP: " + format_float("%.1f", hostile.get_health()) + " / " + format_float("%.1f", hostile.stats().max_health));
            lines.push_back(std::string("Aggro: ") + (hostile.is_aggro() ? "yes" : "no")
                            + "  Attack cooldown: " + format_float("%.1f", hostile.get_attack_cooldown()) + " s");
            if (hostile.is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Knight: {
            if (!m_target_knight) break;
            lines.emplace_back("Target: Knight " + m_target_knight->name());
            lines.push_back("HP: " + format_float("%.1f", m_target_knight->get_health()) + " / " + format_float("%.1f", Knight_Ai::MAX_HEALTH));
            lines.push_back("Phase: " + std::to_string(m_target_knight->get_phase()));
            lines.push_back(std::string("AI state: ") + knight_state_name(m_target_knight->get_state())
                            + "  Attack: " + knight_attack_name(m_target_knight->get_current_attack()));
            lines.push_back(std::string("Learned tactic: ") + knight_pattern_name(m_target_knight->get_learned_pattern())
                            + "  Confidence: " + format_float("%.0f", m_target_knight->get_learning_confidence() * 100.0f)
                            + "%  Evidence: " + format_float("%.1f", m_target_knight->get_pattern_evidence()));
            lines.push_back(std::string("Next move (forecast): ")+knight_attack_name(m_target_knight->planned_followup())+
                            "  Combat observations: "+std::to_string(m_target_knight->tactical_observations()));
            if (m_target_knight->last_completed_attack()!=Knight_Attack::None)
                lines.push_back(std::string("Last contact: ")+knight_attack_name(m_target_knight->last_completed_attack())+
                                (m_target_knight->last_attack_connected()?" — hit":" — miss"));
            if (const auto& equipment=m_target_knight->visible_armor();equipment) {
                std::string seen="Seen armor: ";
                for (std::size_t i=0;i<equipment->size();++i) {
                    if (i) seen+=" / ";
                    const auto item=(*equipment)[i];
                    seen+=item==Block_Types::Air?"-":get_block_props(item).name;
                }
                lines.push_back(std::move(seen));
            }
            if (m_target_knight->is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Boss: {
            if (!m_target_boss) break;
            lines.push_back(std::string("Target: ") + boss_stats(m_target_boss->kind()).label);
            lines.push_back("HP: " + format_float("%.1f", m_target_boss->get_health()) + " / " + format_float("%.1f", boss_stats(m_target_boss->kind()).max_health));
            if (const auto& equipment=m_target_boss->visible_armor();equipment) {
                std::string seen="Seen armor: ";
                for (std::size_t i=0;i<equipment->size();++i) {
                    if (i) seen+=" / ";
                    const auto item=(*equipment)[i];
                    seen+=item==Block_Types::Air?"-":get_block_props(item).name;
                }
                lines.push_back(std::move(seen));
            }
            if (m_target_boss->is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Aquatic:
            if(m_target_aquatic) {
                lines.push_back(std::string("Target: ")+Aquatic::get(m_target_aquatic->kind).name);
                lines.push_back("HP: "+format_float("%.1f",m_target_aquatic->health));
                if(m_target_aquatic->pet.tamed)lines.push_back(m_target_aquatic->pet.sitting?"Pet: stay":"Pet: follow");
                if(m_target_aquatic->pet.baby)lines.push_back("Age: juvenile");
                const auto habitat=Aquatic::get(m_target_aquatic->kind).habitat;
                lines.push_back(m_target_aquatic->panic>0?"State: fleeing":
                    habitat==Aquatic::Habitat::Water?"State: swimming":
                    habitat==Aquatic::Habitat::Land?"State: walking":
                    m_target_aquatic->pet.sitting?"State: waiting":"State: flying");
            }
            break;
        case Target_Kind::None:
            break;
    }
    return lines;
}

// --- Взаимодействие игрока (по кадрам) -------------------------------------------------------


float Mobs_Update::aim(const glm::vec3& eye, const glm::vec3& look_dir,float reach) {
    m_target_aquatic=nullptr;
    m_target_boss_part=-1;
    m_target_kind = Target_Kind::None;
    m_target_pig = nullptr;
    m_target_passive = nullptr;
    m_target_horse = nullptr;
    m_target_hostile = nullptr;
    m_target_boss = nullptr;
    m_target_knight = nullptr;
    float best = -1.0f;
    m_target_hit_zone = Mob_Hit_Zone::Torso;
    const auto consider = [&](Mob_Hit_Result hit, Target_Kind kind, Pig* pig, Passive_Animal* passive,
                              Horse* horse, Hostile_Mob* hostile) {
        if (hit && (best < 0.0f || hit.distance < best)) {
            best = hit.distance;
            m_target_hit_zone = hit.zone;
            m_target_kind = kind;
            m_target_pig = pig;
            m_target_passive = passive;
            m_target_horse = horse;
            m_target_hostile = hostile;
            m_target_boss=nullptr;m_target_knight=nullptr;m_target_aquatic=nullptr;
        }
    };

    for (auto& pig : m_pigs) {
        if (pig->is_dying()||glm::distance(eye,pig->get_position())>reach+4.f) continue;
        const Mob_Hit_Result d = pig->raycast_body_part(eye, look_dir, reach);
        consider(d, Target_Kind::Pig, pig.get(), nullptr, nullptr, nullptr);
    }
    for (auto* list : {&m_cows, &m_sheep, &m_chickens}) {
        for (auto& animal : *list) {
            if (animal->is_dying()||glm::distance(eye,animal->get_position())>reach+4.f) continue;
            const Mob_Hit_Result d = animal->raycast_body_part(eye, look_dir, reach);
            consider(d, Target_Kind::Passive, nullptr, animal.get(), nullptr, nullptr);
        }
    }
    // Лошадь, на которой сидим, не целим — хитбокс вокруг камеры мешал бы.
    for (auto& horse : m_horses) {
        if (horse->is_dying() || glm::distance(eye,horse->get_position())>reach+5.f || horse.get() == m_ridden_horse) continue;
        const Mob_Hit_Result d = horse->raycast_body_part(eye, look_dir, reach);
        consider(d, Target_Kind::Horse, nullptr, nullptr, horse.get(), nullptr);
    }
    for (auto& hostile : m_hostiles) {
        if (hostile->is_dying()||glm::distance(eye,hostile->get_position())>reach+4.f) continue;
        const Mob_Hit_Result d = hostile->raycast_body_part(eye, look_dir, reach);
        consider(d, Target_Kind::Hostile, nullptr, nullptr, nullptr, hostile.get());
    }
    for (auto& boss : m_bosses) {
        if (boss->is_dying()||glm::distance(eye,boss->get_position())>reach+12.f) continue;
        const Mob_Hit_Result d = boss->raycast_body_part(eye, look_dir, reach);
        if (d && (best < 0.0f || d.distance < best)) {
            best = d.distance;
            m_target_hit_zone = d.zone;
            m_target_boss_part = d.subpart;
            m_target_kind = Target_Kind::Boss;
            m_target_pig = nullptr;
            m_target_passive = nullptr;
            m_target_horse = nullptr;
            m_target_hostile = nullptr;
            m_target_boss = boss.get();
        }
    }
    for (auto& knight : m_knights) {
        if (knight->is_dying()||glm::distance(eye,knight->get_position())>reach+12.f) continue;
        const Mob_Hit_Result d = knight->raycast_body_part(eye, look_dir, reach);
        if (d && (best < 0.0f || d.distance < best)) {
            best = d.distance;
            m_target_hit_zone = d.zone;
            m_target_kind = Target_Kind::Knight;
            m_target_pig = nullptr;
            m_target_passive = nullptr;
            m_target_horse = nullptr;
            m_target_hostile = nullptr;
            m_target_boss = nullptr;
            m_target_knight = knight.get();
        }
    }
    for(auto& a:m_aquatic) {
        if(a->is_dying()||glm::distance(eye,a->position)>reach+5.f||a.get()==m_ridden_slime)continue;
        auto d=a->model.raycast_body_part(eye,look_dir,reach);
        if(d && (best<0 || d.distance<best)) {
            best=d.distance;m_target_hit_zone=d.zone;m_target_kind=Target_Kind::Aquatic;
            m_target_pig=nullptr;m_target_passive=nullptr;m_target_horse=nullptr;
            m_target_hostile=nullptr;m_target_boss=nullptr;m_target_knight=nullptr;
            m_target_aquatic=a.get();
        }
    }
    m_target_distance=best;
    return best;
}

std::optional<Mob_Name_Tag::Label> Mobs_Update::target_name_label() const {
    const auto land=[this](const auto* mob)->std::optional<Mob_Name_Tag::Label> {
        if(!mob||mob->is_dying()||mob->custom_name.empty())return {};
        glm::vec3 lo,hi;
        mob->compute_hitbox(lo,hi);
        return Mob_Name_Tag::Label{{mob->get_position().x,hi.y+.18f,mob->get_position().z},mob->custom_name,m_target_distance};
    };
    switch(m_target_kind){
    case Target_Kind::Pig:return land(m_target_pig);
    case Target_Kind::Passive:return land(m_target_passive);
    case Target_Kind::Horse:return land(m_target_horse);
    case Target_Kind::Hostile:return land(m_target_hostile);
    case Target_Kind::Aquatic:
        if(m_target_aquatic&&!m_target_aquatic->is_dying()&&!m_target_aquatic->custom_name.empty()){
            const auto& m=*m_target_aquatic;
            const float height=Aquatic::get(m.kind).height*(m.pet.baby?.6f:1.f);
            return Mob_Name_Tag::Label{m.position+glm::vec3(0,height+.18f,0),m.custom_name,m_target_distance};
        }
        break;
    default:break;
    }
    return {};
}

bool Mobs_Update::release_lead(Animal_Lead::State& s,glm::vec3 pos,Dropped_Item_Manager& drops){
    try{
        std::function<void()> commit;
        if(!Animal_Lead::release(s,[&]{return drops.prepare_mob_drop(pos,{Animal_Lead::item,1},commit);}))return false;
        if(commit)commit();
        return true;
    }catch(const std::bad_alloc&){return false;}
}

bool Mobs_Update::has_held_leads()const {
    const auto held=[](const auto& list){return std::any_of(list.begin(),list.end(),[](const auto& a){
        return a->leash.mode==Animal_Lead::Mode::Held&&!a->is_dying();
    });};
    return held(m_pigs)||held(m_cows)||held(m_sheep)||held(m_chickens);
}

bool Mobs_Update::use_lead_post(glm::ivec3 cell){
    const auto post=Animal_Lead::post(cell);
    bool changed=false;
    const auto take=[&](const auto& list){for(const auto& a:list){
        if(a->is_dying()||a->leash.mode!=Animal_Lead::Mode::Held)continue;
        if(Animal_Lead::snapped(a->get_position(),post))continue;
        a->leash.mode=Animal_Lead::Mode::Fence;a->leash.anchor=cell;
        changed=true;
    }};
    take(m_pigs);take(m_cows);take(m_sheep);take(m_chickens);
    return changed;
}

void Mobs_Update::append_leads(glm::vec3 player,glm::vec3 look,Chunk_Manager& chunks,std::vector<Animal_Lead::Visual>& out) const{
    const glm::vec3 flat{look.x,0,look.z};
    const auto forward=glm::dot(flat,flat)>.001f?glm::normalize(flat):glm::vec3(0,0,-1);
    const auto hand=player+glm::vec3(0,.76f,0)+forward*.32f+glm::cross(forward,glm::vec3(0,1,0))*.39f;
    const auto push=[&](const auto& list){for(const auto& a:list)if(a->leash&&!a->is_dying()){
        const auto p=a->get_position();const auto d=p-player;
        if(glm::dot(d,d)>36.f*36.f)continue;
        const auto q=glm::ivec3(glm::floor(p+glm::vec3(0,.65f,0)));
        const auto anchor=a->leash.mode==Animal_Lead::Mode::Held?hand:Animal_Lead::post(a->leash.anchor);
        out.push_back({p+glm::vec3(0,.6f,0),anchor,float(chunks.get_packed_light_world(q.x,q.y,q.z))});
    }};
    push(m_pigs);push(m_cows);push(m_sheep);push(m_chickens);
}

Mobs_Update::Shear_Result Mobs_Update::shear_at_dispenser(glm::ivec3 cell,Item_Stack& tool,Dropped_Item_Manager& drops) {
    const int limit=effective_max_durability(tool);
    if(tool.type!=Block_Types::Shears||tool.is_empty()||limit<=0||tool.damage>=limit)return Shear_Result::No_Target;
    const glm::vec3 low(cell);
    const glm::vec3 high=low+glm::vec3(1.f);
    for(const auto& sheep:m_sheep){
        if(sheep->is_dying()||sheep->is_baby()||!sheep->has_wool())continue;
        const auto p=sheep->get_position();
        if(glm::any(glm::greaterThan(glm::abs(p-(low+glm::vec3(.5f))),glm::vec3(2.f))))continue;
        glm::vec3 lo,hi;
        sheep->compute_hitbox(lo,hi);
        if(glm::any(glm::lessThanEqual(hi,low))||glm::any(glm::greaterThanEqual(lo,high)))continue;
        try{
            static std::mt19937 wool_rng(std::random_device{}());
            auto rng=wool_rng;
            const int amount=std::uniform_int_distribution<int>(1,3)(rng);
            std::function<void()> publish;
            if(!drops.prepare_mob_drop(p,Item_Stack{Block_Types::White_Wool,amount},publish)||!publish)return Shear_Result::Retry;
            if(!sheep->shear())continue;
            publish();
            wool_rng=rng;
            if(++tool.damage>=limit)tool={};
            return Shear_Result::Applied;
        }catch(const std::bad_alloc&){return Shear_Result::Retry;}
    }
    return Shear_Result::No_Target;
}

Mob_Result Mobs_Update::interact(const Mob_Interact_Input& input, Dropped_Item_Manager& drops) {
    Mob_Result result;


    if (!input.block_targets_entity || m_target_kind == Target_Kind::None) return result;
    const bool survival = input.survival;

    // ПКМ: изменение моба и списание принадлежат одному владельцу симуляции.
    // Чат/аудио не участвуют в принятии транзакции.
    if (input.right_click) {
        if (!input.player.alive || (survival && (!input.inventory ||
            input.inventory->get_selected_block()!=input.held_block ||
            (input.held_block!=Block_Types::Air && !input.inventory->has_selected_resource(input.held_block))))) {
            result.cancel_block_actions=true;
            return result;
        }
        const auto use_item=[&](auto&& edit) {
            try {
                if (!survival) return edit();
                return input.inventory && input.inventory->use_selected_after_commit(input.held_block,edit);
            } catch(const std::bad_alloc&) { return false; }
        };
        const auto feedback=[&](auto&& make_text) noexcept {
            try { if(input.chat) input.chat(make_text()); } catch(...) { /* игровое состояние уже принято */ }
        };
        if(input.held_block==Animal_Lead::item||input.held_block==Block_Types::Air){
            const auto apply=[&](auto* mob){
                if(!mob||mob->is_dying())return false;
                if(mob->leash){
                    if(release_lead(mob->leash,mob->get_position(),drops)){
                        mob->lead_goal({});
                        result.sound(Audio::Sound::Cloth,mob->get_position(),.6f,2);
                        feedback([]{return tr("lead.removed");});
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Lead] Released");
                    }
                    return true;
                }
                if(input.held_block!=Animal_Lead::item)return false;
                if(use_item([&]{mob->leash={Animal_Lead::Mode::Held,survival,{}};return true;})){
                    result.sound(Audio::Sound::Cloth,mob->get_position(),.6f,2);
                    feedback([]{return tr("lead.attached");});
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Lead] Attached");
                }
                return true;
            };
            if((m_target_kind==Target_Kind::Pig&&apply(m_target_pig))||(m_target_kind==Target_Kind::Passive&&apply(m_target_passive))){
                result.cancel_block_actions=true;return result;
            }
        }
        if(input.held_block==Block_Types::Iron_Bucket && m_target_passive &&
           Milk_Use::can_milk(m_target_passive->kind()==Passive_Kind::Cow,
                              !m_target_passive->is_baby(),!m_target_passive->is_dying())) {
            result.cancel_block_actions=true;
            if(input.inventory&&Milk_Use::fill_bucket(*input.inventory))
                result.sound(Audio::Sound::Splash,m_target_passive->get_position(),.5f,2);
            return result;
        }
        if(input.held_block==Block_Types::Mob_Name_Tag){
            result.cancel_block_actions=true;
            std::string* name=nullptr;
            glm::vec3 pos{};
            const auto select=[&](auto* mob){
                if(mob&&!mob->is_dying()){name=&mob->custom_name;pos=mob->get_position();}
            };
            switch(m_target_kind){
            case Target_Kind::Pig:select(m_target_pig);break;
            case Target_Kind::Passive:select(m_target_passive);break;
            case Target_Kind::Horse:select(m_target_horse);break;
            case Target_Kind::Hostile:select(m_target_hostile);break;
            case Target_Kind::Aquatic:select(m_target_aquatic);break;
            default:break; // bosses use their fixed encounter titles
            }
            // Apply the selected physical stack, not just a matching item ID.
            const auto apply=[&]{
                return Mob_Name_Tag::apply(name,input.held_stack,use_item);
            };
            try {
                if(apply()) result.sound(Audio::Sound::Click,pos,.65f,2);
            } catch(const std::bad_alloc&) {}
            return result;
        }
        if(m_target_aquatic && !m_target_aquatic->is_dying()){
            auto& a=*m_target_aquatic;auto& pet=a.pet;
            const bool tameable=Aquatic::tamable(a.kind);
            // Оцелот может доверять игроку, но не превращается в домашнего кота.
            if(a.kind==Aquatic::Kind::Ocelot&&!a.trusted&&input.held_block==Block_Types::Raw_Fish){
                result.cancel_block_actions=true;
                if(use_item([&]{
                    if(!survival||std::uniform_int_distribution<int>(0,2)(m_aquatic_rng)==0){
                        a.trusted=true;a.owned=true;a.panic=0;a.think=0;
                    } return true; // неудачная попытка тоже расходует корм
                })) {
                    feedback([&]{return a.trusted?"Ocelot now trusts you":"Ocelot is still wary";});
                    result.sound(Audio::Sound::Cat,a.position,.85f,2);
                } return result;
            }
            const auto action=Pets::action(tameable,Aquatic::tame_food(a.kind,input.held_block),Aquatic::breed_food(a.kind,input.held_block),pet,a.health<Aquatic::get(a.kind).hp);
            const auto cue=a.kind==Aquatic::Kind::Dog?Audio::Sound::Dog:a.kind==Aquatic::Kind::Cat?Audio::Sound::Cat:
                           a.kind==Aquatic::Kind::CrestedWhistler?Audio::Sound::Bird:Audio::Sound::Eat;
            if(action!=Pets::Feed::None){
                result.cancel_block_actions=true;
                if(use_item([&]{
                    if(action==Pets::Feed::Tame){
                        if(!survival||std::uniform_int_distribution<int>(0,2)(m_aquatic_rng)==0){pet.tamed=true;a.owned=true;a.panic=0;a.think=0;}
                    }else if(action==Pets::Feed::Heal)a.health=std::min(Aquatic::get(a.kind).hp,a.health+4.f);
                    else pet.love=Pets::love_ticks;
                    return true;
                })){
                    if(action==Pets::Feed::Tame)feedback([&]{return pet.tamed?"Pet tamed! Right click with empty hand: sit/follow":"Not tamed yet";});
                    else if(action==Pets::Feed::Breed)feedback([]{return "Ready to breed";});
                    result.sound(cue,a.position,.85f,2);
                } return result;
            }
            if(pet.tamed&&input.held_block==Block_Types::Air){pet.sitting=!pet.sitting;a.velocity=a.desired=glm::vec3(0);a.think=0;result.cancel_block_actions=true;result.sound(cue,a.position);feedback([&]{return pet.sitting?"Pet: stay":"Pet: follow";});return result;}
            if((tameable&&Aquatic::tame_food(a.kind,input.held_block))||Aquatic::breed_food(a.kind,input.held_block)){result.cancel_block_actions=true;return result;}
        }
        if(m_target_aquatic && !m_target_aquatic->is_dying() && m_target_aquatic->kind==Aquatic::Kind::SlimeJellyfish){
            auto& a=*m_target_aquatic;
            result.cancel_block_actions=true;
            if(input.held_block==Block_Types::Chest){
                if(use_item([&]{
                    auto cargo=a.cargo ? a.cargo : std::make_shared<Block_Entity>();
                    if(!Aquatic::attach_chest(*cargo))return false;
                    a.cargo=std::move(cargo);a.owned=true;return true;
                }))result.sound(Audio::Sound::Chest,a.position);
                feedback([&]{return "Cargo chests: "+std::to_string(a.cargo?a.cargo->slots.size()/27:0)+" / 3";});
            }else if(!is_riding() && (!input.blocked||!input.blocked(a.seat()))){
                m_ridden_slime=&a;a.owned=true;m_last_seat_position=a.seat();m_dismount_requested=false;
                result.set_riding=true;result.riding=true;result.set_player_position=true;result.player_position=a.seat();
            }
            return result;
        }
        // Стрижка: сначала готовим дроп, затем меняем овцу и публикуем шерсть.
        if (m_target_passive && m_target_passive->kind() == Passive_Kind::Sheep && input.held_block == Block_Types::Shears) {
            result.cancel_block_actions=true;
            auto& sheep=*m_target_passive;
            if(sheep.is_dying()||sheep.is_baby()||!sheep.has_wool())return result;
            try {
                if(survival){
                    const auto tool=input.inventory->get_selected_stack();
                    const int max=effective_max_durability(tool);
                    if(max<=0 || tool.damage>=max)return result;
                }
                static std::mt19937 wool_rng(std::random_device{}());
                auto rng=wool_rng;
                const int amount=std::uniform_int_distribution<int>(1,3)(rng);
                std::function<void()> publish;
                if(!drops.prepare_mob_drop(sheep.get_position(),Item_Stack{Block_Types::White_Wool,amount},publish)||!sheep.shear())return result;
                publish();wool_rng=rng;
                if(survival && input.inventory->damage_selected_tool(1))result.sound(Audio::Sound::ToolBreak,input.player.position,.8f,3);
                feedback([&]{return "Sheep sheared: +"+std::to_string(amount)+" white wool";});
            }catch(const std::bad_alloc&) { /* подготовка дропа/визуального состояния отказала */ }
            return result;
        }
        bool fed = false;
        if (m_target_pig && !m_target_pig->is_dying() && Pig::accepts_food(input.held_block) && m_target_pig->breeding().can_be_fed()) {
            result.cancel_block_actions=true;
            fed=use_item([&]{m_target_pig->breeding().start_love();return true;});
        } else if (m_target_passive && !m_target_passive->is_dying() && m_target_passive->accepts_food(input.held_block) && m_target_passive->breeding().can_be_fed()) {
            result.cancel_block_actions=true;
            fed=use_item([&]{m_target_passive->breeding().start_love();return true;});
        } else if (m_target_horse && !m_target_horse->is_dying() && Horse::accepts_food(input.held_block)) {
            if(m_target_horse->breeding().can_be_fed()){
                result.cancel_block_actions=true;
                fed=use_item([&]{return m_target_horse->feed(input.held_block);});
                if(fed)feedback([&]{return std::string("Horse ate: ")+get_block_props(input.held_block).name;});
                return result;
            }
        }
        if (fed || result.cancel_block_actions) return result;
        if(m_target_horse && !m_target_horse->is_dying() && !is_riding() && !m_target_horse->is_baby()) {
            result=mount(*m_target_horse,input.player);
        }
    }

    // --- Удар (ЛКМ) -------------------------------------------------------------------------
    if (input.left_click && (input.projectile_damage>0.f||m_attack_cooldown == 0)) {
        // Оружие/инструмент в руке задаёт свою перезарядку и свой коэффициент скорости; кулак — по Config.
        const Block_Properties* held_props = nullptr;
        if (survival && !input.held_stack.is_empty()) held_props = &get_block_props(input.held_stack.type);
        const bool armed = held_props && held_props->attack_damage > 0.0f;

        if(input.projectile_damage<=0.f)m_attack_cooldown = std::max(1u, Tick::cooldown_ticks((armed && held_props->attack_cooldown >= 0.0f)
            ? held_props->attack_cooldown : Config::player_attack_cooldown));
        if(input.projectile_damage<=0.f)result.exhaustion += Config::exhaustion_attack;

        // Урон: в Creative — с одного удара; в Survival — кулак или оружие/инструмент в руке.
        float damage = Config::player_fist_damage;
        if (armed) damage = std::max(damage, held_props->attack_damage) + 0.75f * input.held_stack.enchant_sharpness;
        // Скорость игрока добавляет урону сверх ходьбы; потолка нет. Коэффициент — у оружия.
        const float speed_scale = armed ? held_props->speed_damage_scale : 1.0f;
        const float over_walk = std::max(0.0f, input.player.horizontal_speed - Config::player_move_speed);
        damage *= 1.0f + over_walk * Config::melee_speed_bonus_per_speed * speed_scale;
        // Creative mode stays instant-kill; only survival damage is regional.
        if(input.projectile_damage>0.f)damage=input.projectile_damage;
        else if (survival) damage+=input.player.melee_strength;
        damage *= mob_hit_zone_damage_multiplier(m_target_hit_zone);

        static std::mt19937 s_drop_rng(std::random_device{}());
        bool hit = false;
        float health_before = 0.0f;
        glm::vec3 attacked_position(0.0f);
        // Admission is invoked only for effective lethal damage, after armor and shields.
        const auto strike = [&](auto&& damage_target, auto&& build_reward,bool repay_in_creative=false) {
            std::function<void()> publish;
            bool rejected = false;
            auto admit = [&]() {
                if(!survival&&!repay_in_creative)return true;
                try {
                    auto rng = s_drop_rng;
                    const auto roll = [&](int lo,int hi) { return std::uniform_int_distribution<int>(lo,hi)(rng); };
                    std::vector<Item_Stack> loot;
                    int xp = 0;
                    build_reward(roll,loot,xp);
                    if (drops.prepare_mob_rewards(attacked_position,loot,xp,publish)) {
                        s_drop_rng = rng;
                        return true;
                    }
                } catch (const std::bad_alloc&) {}
                rejected = true;
                return false;
            };
            const bool killed = damage_target(Death_Admission::from(admit));
            if (killed && publish) publish();
            if (rejected) hit = false;
            return killed;
        };
        const int looting = std::clamp(input.held_stack.enchant_looting,0,3);
        if (m_target_aquatic) {
            auto& a=*m_target_aquatic;
            hit=true; health_before=a.health; attacked_position=a.position;
            if (strike([&](Death_Admission gate){return a.take_damage((survival||input.projectile_damage>0.f)?damage:1000.f,input.player.position,gate);},
                [&](auto roll,auto& loot,int& xp){
                xp=roll(1,3);
                if(survival&&a.kind==Aquatic::Kind::Fish) loot.push_back(Item_Stack{Block_Types::Raw_Fish,1});
                })) {m_aquatic_spawn_ticks=100;}
        } else if (m_target_pig) {
            health_before = m_target_pig->get_health();
            attacked_position = m_target_pig->get_position();
            const float d = (survival||input.projectile_damage>0.f) ? damage : Config::pig_max_health * 100.0f;
            hit = true;
            if (strike([&](Death_Admission gate){return m_target_pig->take_damage(d, input.player.position,gate);},
                [&](auto roll,auto& loot,int& xp){
                xp=roll(1,3);
                if (survival) {
                    loot.push_back(Item_Stack{Block_Types::Raw_Porkchop, roll(Config::pig_drop_min, Config::pig_drop_max + looting)});
                }
                })) {m_pig_respawn_cooldown = Config::pig_respawn_delay;}
        } else if (m_target_passive) {
            health_before = m_target_passive->get_health();
            attacked_position = m_target_passive->get_position();
            const Passive_Stats& st = m_target_passive->stats();
            const float d = (survival||input.projectile_damage>0.f) ? damage : st.max_health * 100.0f;
            hit = true;
            if (strike([&](Death_Admission gate){return m_target_passive->take_damage(d, input.player.position,gate);},
                [&](auto roll,auto& loot,int& xp){
                xp=roll(1,3);
                if (survival && st.drop_item != Block_Types::Air &&
                    (m_target_passive->kind() != Passive_Kind::Sheep || m_target_passive->has_wool())) {
                    loot.push_back(Item_Stack{st.drop_item, roll(st.drop_min, st.drop_max + looting)});
                }
                if (survival && m_target_passive->kind() == Passive_Kind::Chicken)
                    loot.push_back(Item_Stack{Block_Types::Feather,roll(1,2)});
                if (survival && m_target_passive->kind() == Passive_Kind::Cow) {
                    loot.push_back(Item_Stack{Block_Types::Leather, roll(Config::cow_leather_min, Config::cow_leather_max)});
                }
                })) {m_passive_respawn_cooldown[index_of(m_target_passive->kind())] = st.respawn_delay;}
        } else if (m_target_horse) {
            health_before = m_target_horse->get_health();
            attacked_position = m_target_horse->get_position();
            const float d = (survival||input.projectile_damage>0.f) ? damage : Config::horse_max_health * 100.0f;
            hit = true;
            if (strike([&](Death_Admission gate){return m_target_horse->take_damage(d, input.player.position,gate);},
                [&](auto roll,auto& loot,int& xp){
                xp=roll(1,3);
                if (survival) {
                    loot.push_back(Item_Stack{Block_Types::Raw_Horse_Meat, roll(Config::horse_drop_min, Config::horse_drop_max + looting)});
                    loot.push_back(Item_Stack{Block_Types::Leather, roll(Config::horse_leather_min, Config::horse_leather_max)});
                }
                })) {m_horse_respawn_cooldown = Config::horse_respawn_delay;}
        } else if (m_target_hostile) {
            health_before = m_target_hostile->get_health();
            attacked_position = m_target_hostile->get_position();
            const Hostile_Stats& st = m_target_hostile->stats();
            const float d = (survival||input.projectile_damage>0.f) ? damage : st.max_health * 100.0f;
            hit = true;
            if (strike([&](Death_Admission gate){return m_target_hostile->take_damage(d, input.player.position,gate);},
                [&](auto roll,auto& loot,int& xp){
                append_hostile_armor(*m_target_hostile,loot);
                if(!survival)return;
                xp=roll(4,7);
                if (survival && m_target_hostile->kind()==Hostile_Kind::Skeleton)
                    loot.push_back(Item_Stack{Block_Types::Bone,roll(1,2+looting)});
                if (survival && m_target_hostile->kind()==Hostile_Kind::Zombie && roll(1,20)==1)
                    loot.push_back(Item_Stack{Block_Types::Potato,1});
                if(survival){Block_Types item=Block_Types::Air;switch(m_target_hostile->kind()){
                    case Hostile_Kind::SporeCrawler:item=Block_Types::Gunpowder;break;
                    case Hostile_Kind::RiftScarab:item=Block_Types::Rift_Crystal;break;
                    case Hostile_Kind::Witch:item=roll(1,3)==1?Block_Types::Potion_Slowness:Block_Types::Sugar;break;
                    case Hostile_Kind::Slime:if(m_target_hostile->slime_tier()==0)item=Block_Types::Slimeball;break;
                    case Hostile_Kind::Emberback:item=Block_Types::Scoria;break;
                    case Hostile_Kind::BloodrootFang:item=Block_Types::Bloodroot_Soil;break;
                    case Hostile_Kind::AzurePhantom:item=Block_Types::Glow_Shard;break;
                    case Hostile_Kind::EchoWailer:item=Block_Types::Nether_Fossil;break;
                    case Hostile_Kind::BasaltHopper:item=Block_Types::Blackglass;break;
                    default:break;}
                    if(item!=Block_Types::Air){const int count=roll(0,2+looting);if(count>0)loot.push_back(Item_Stack{item,count});}}
                },m_target_hostile->has_recoverable_armor())) {m_hostile_respawn_cooldown[index_of(m_target_hostile->kind())] = Config::hostile_respawn_delay;}
        } else if (m_target_boss) {
            health_before = m_target_boss->get_health();
            attacked_position = m_target_boss->get_position();
            // В креативе босс умирает от одного удара: иначе его нельзя проверить без выживания.
            const float d = (survival||input.projectile_damage>0.f) ? damage : boss_stats(m_target_boss->kind()).max_health * 100.0f;
            hit = true;
            const auto kind=m_target_boss->kind();
            if (kind==Boss_Kind::Sun_Princess||kind==Boss_Kind::Moon_Princess) {
                if (m_target_boss->take_damage(d,input.player.position,m_target_boss_part))
                    set_celestial_reward(*m_target_boss,input.projectile_damage<=0.f||survival,survival);
            } else if (strike([&](Death_Admission gate){
                return m_target_boss->take_damage(d,input.player.position,m_target_boss_part,gate);
            },[](auto roll,auto&,int& xp){xp=roll(30,50);}))
                m_celestial_progress.note_player_win(false,false);
        } else if (m_target_knight) {
            health_before = m_target_knight->get_health();
            attacked_position = m_target_knight->get_position();
            const float d = (survival||input.projectile_damage>0.f) ? damage : Knight_Ai::MAX_HEALTH * 100.0f;
            hit = true;
            const bool defeated=strike([&](Death_Admission gate){return m_target_knight->take_damage(d,input.player.position,gate);},
                [survival](auto roll,auto& loot,int& xp){
                    loot.emplace_back(Thorn_Crown::item,1);
                    if (survival) xp=roll(30,50);
                },true);
            if (defeated) m_celestial_progress.note_player_win(false,false);
            if(hit&&!m_target_knight->is_dying())try {m_target_knight->observe_player_hit(input.player.position);}catch(const std::bad_alloc&){}
        }
        if (hit) {
            float health_after = health_before;
            bool killed = false;
            if (m_target_aquatic) { health_after=m_target_aquatic->health; killed=m_target_aquatic->is_dying(); }
            else if (m_target_pig) { health_after = m_target_pig->get_health(); killed = m_target_pig->is_dying(); }
            else if (m_target_passive) { health_after = m_target_passive->get_health(); killed = m_target_passive->is_dying(); }
            else if (m_target_horse) { health_after = m_target_horse->get_health(); killed = m_target_horse->is_dying(); }
            else if (m_target_hostile) { health_after = m_target_hostile->get_health(); killed = m_target_hostile->is_dying(); }
            else if (m_target_boss) { health_after = m_target_boss->get_health(); killed = m_target_boss->is_dying(); }
            else if (m_target_knight) { health_after = m_target_knight->get_health(); killed = m_target_knight->is_dying(); }
            // Ignore swings blocked by temporary invulnerability.
            if (health_after < health_before){
                if(!killed&&input.projectile_effect){
                    auto* effects=m_target_aquatic?&m_target_aquatic->effects():
                        m_target_pig?&m_target_pig->effects():m_target_passive?&m_target_passive->effects():
                        m_target_horse?&m_target_horse->effects():m_target_hostile?&m_target_hostile->effects():
                        m_target_boss?&m_target_boss->effects():m_target_knight?&m_target_knight->effects():nullptr;
                    if(effects)try{
                        const auto& p=*input.projectile_effect;effects->apply(p.effect,p.duration,p.amplifier);
                    }catch(const std::bad_alloc&){}
                }
                try { notify_peaceful_mobs(attacked_position, input.player.position, killed); }
                catch(const std::bad_alloc&) { /* reward and hit already committed */ }
                result.sound(killed?Audio::Sound::Death:Audio::Sound::Hit,attacked_position,.85f,3);
            }else if(m_target_boss)result.sound(Audio::Sound::Metal,attacked_position,.65f,2);
        }
        if (hit && survival && input.projectile_damage<=0.f) result.damage_held_tool = true;
    }
    return result;
}

// --- Команды ---------------------------------------------------------------------------------

bool Mobs_Update::summon_boss(Boss_Kind kind, const glm::vec3& around, Chunk_Manager& chunks) {
    static int s_boss_counter = 0;
    const std::string name = std::string(boss_stats(kind).label) + " #" + std::to_string(++s_boss_counter);
    glm::vec3 spawn = around + glm::vec3(6.0f, 0.0f, 0.0f);
    if (kind == Boss_Kind::Knight) {
        // У игрока позиция ног обычно находится выше поверхности на высоту его
        // собственного спавна/коллизии. Нельзя использовать её как floor_y арены:
        // иначе рыцарь мог зависнуть на этой высоте или появиться внутри склона.
        // Ищем реальную площадку и проверяем весь объём семиблочного рыцаря.
        static std::mt19937 knight_spawn_rng(std::random_device{}());
        bool found_spawn = false;
        std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
        std::uniform_real_distribution<float> radius_dist(5.0f, 8.0f);
        for (int attempt = 0; attempt < 36 && !found_spawn; ++attempt) {
            const float angle = angle_dist(knight_spawn_rng);
            const float radius = radius_dist(knight_spawn_rng);
            const float x = around.x + std::cos(angle) * radius;
            const float z = around.z + std::sin(angle) * radius;
            const int bx = static_cast<int>(std::floor(x));
            const int bz = static_cast<int>(std::floor(z));
            const int top = static_cast<int>(std::floor(around.y)) + 12;
            const int bottom = std::max(Config::world_min_y, static_cast<int>(std::floor(around.y)) - 24);

            for (int y = top; y >= bottom; --y) {
                const auto ground_chunk = chunks.get_chunk_coords_for_world(bx, y, bz);
                if (!chunks.is_chunk_loaded(ground_chunk.x, ground_chunk.y, ground_chunk.z)) continue;
                if (!get_block_props(chunks.get_block_world(bx,y,bz)).is_solid) continue;

                const glm::vec3 candidate(x, static_cast<float>(y + 1), z);
                const int x0=int(std::floor(x-Knight_Ai::BODY_HALF_X));
                const int x1=int(std::floor(x+Knight_Ai::BODY_HALF_X));
                const int z0=int(std::floor(z-Knight_Ai::BODY_HALF_Z));
                const int z1=int(std::floor(z+Knight_Ai::BODY_HALF_Z));
                const int y1=y+int(std::ceil(Knight_Ai::BODY_HEIGHT));
                if(y1>Config::world_max_y)continue;
                bool clear_volume=true;
                for(int dy=y+1;dy<=y1 && clear_volume;++dy)
                    for(int dz=z0;dz<=z1 && clear_volume;++dz)
                        for(int dx=x0;dx<=x1;++dx){
                            const auto cell=chunks.get_chunk_coords_for_world(dx,dy,dz);
                            if(!chunks.is_chunk_loaded(cell.x,cell.y,cell.z)){
                                clear_volume=false;
                                break;
                            }
                            const auto& prop=get_block_props(chunks.get_block_world(dx,dy,dz));
                            if(prop.is_solid || prop.state==Block_State::Liquid){clear_volume=false;break;}
                        }
                if(!clear_volume)continue;

                // /boss призывает рыцаря для немедленного боя: выбираем не только
                // свободную площадку, но и точку с чистой линией обзора к игроку.
                // Сам ИИ всё равно перепроверяет видимость каждый тик и каждый удар.
                const glm::vec3 knight_eye = candidate + glm::vec3(0.0f, Knight_Ai::BODY_HEIGHT*.72f, 0.0f);
                const glm::vec3 player_eye = around + glm::vec3(0.0f, 1.35f, 0.0f);
                if (!has_line_of_sight(chunks, knight_eye, player_eye)) continue;

                spawn = candidate;
                found_spawn = true;
                break;
            }
        }

        if (!found_spawn) {
            LOG_ERROR("summon_boss: could not find a clear, grounded spawn position for Knight_Ai near the player");
            return false;
        }

        auto knight = std::make_unique<Knight_Ai>(name, spawn);
        knight->face_towards(around);
        if (!knight->load_model()) {
            LOG_ERROR(std::string("summon_boss: required Knight model failed to load: ") + Knight_Ai::MODEL_PATH);
            return false;
        }
        m_knights.push_back(std::move(knight));
        // Diagnostics cannot turn a published boss into a failed egg transaction.
        try { LOG_INFO("Summoned Knight_Ai at (" + std::to_string(spawn.x) + ", " +
                 std::to_string(spawn.y) + ", " + std::to_string(spawn.z) + ")"); }
        catch (...) {}
        return true;
    }

    if (kind == Boss_Kind::Moon_Princess || kind == Boss_Kind::Sun_Princess) spawn.y += 3.0f;
    auto boss = std::make_unique<Boss>(kind, name, spawn);
    if (!boss->load_model()) {
        LOG_ERROR(std::string("summon_boss: failed to load ") + boss_stats(kind).model_path);
        return false;
    }
    m_bosses.push_back(std::move(boss));
    return true;
}

namespace {
bool damage_knight_with_crown(Knight_Ai&,float,glm::vec3,Dropped_Item_Manager&);
}

int Mobs_Update::kill_all(Dropped_Item_Manager* drops) {
    int killed = static_cast<int>(std::min<size_t>(m_sleeping_wild.count(),1000000000));
    m_sleeping_wild.clear();m_wild_restore_grace=0;
    for(auto& a:m_aquatic) if(a->kill()) ++killed;
    m_aquatic_spawn_ticks=500;
    for (auto& boss : m_bosses) {
        if (boss->kill()) {
            set_celestial_reward(*boss,false,false);
            ++killed;
        }
    }
    for (auto& knight : m_knights) {
        if (drops?damage_knight_with_crown(*knight,1e6f,knight->get_position(),*drops):knight->kill())
            ++killed;
    }
    for (auto& pig : m_pigs) {
        if (pig->kill()) ++killed;
    }
    // Иначе spawn_missing_pigs тут же досоздаст новых — команда выглядела бы бесполезной.
    if (killed > 0) m_pig_respawn_cooldown = Config::pig_respawn_delay;

    int killed_horses = 0;
    for (auto& horse : m_horses) {
        if (horse->kill()) ++killed_horses;
    }
    if (killed_horses > 0) m_horse_respawn_cooldown = Config::horse_respawn_delay;
    int killed_passive = 0;
    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep, Passive_Kind::Chicken}) {
        int count = 0;
        for (auto& animal : passive_list(kind)) {
            if (animal->kill()) ++count;
        }
        if (count > 0) m_passive_respawn_cooldown[index_of(kind)] = passive_stats(kind).respawn_delay;
        killed_passive += count;
    }

    int killed_hostiles = 0;
    for (auto& hostile : m_hostiles) {
        if (hostile->kill()) ++killed_hostiles;
    }
    if (killed_hostiles > 0) {
        m_hostile_respawn_cooldown.fill(Config::hostile_respawn_delay);
    }
    return killed + killed_horses + killed_passive + killed_hostiles;
}
int Mobs_Update::summon_passive(Passive_Kind kind, int count, const glm::vec3& around) {
    static int s_summon_counter = 0;
    static std::mt19937 s_rng(std::random_device{}());
    std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
    std::uniform_real_distribution<float> radius_dist(2.0f, 5.0f);

    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const float angle = angle_dist(s_rng);
        const float radius = radius_dist(s_rng);
        const glm::vec3 pos = around + glm::vec3(std::cos(angle) * radius, 1.0f, std::sin(angle) * radius);
        auto animal = std::make_unique<Passive_Animal>(kind,
        std::string("Summoned ") + passive_stats(kind).label + " #" + std::to_string(++s_summon_counter), pos);
        if (!animal->load_model()) break;
        passive_list(kind).push_back(std::move(animal));
        ++spawned;
    }
    return spawned;
}
int Mobs_Update::summon_hostile(Hostile_Kind kind, int count, const glm::vec3& around) {
    static int s_summon_counter = 0;
    static std::mt19937 s_rng(std::random_device{}());
    std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
    std::uniform_real_distribution<float> radius_dist(8.0f, 14.0f);

    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const float angle = angle_dist(s_rng);
        const float radius = radius_dist(s_rng);
        const glm::vec3 pos = around + glm::vec3(std::cos(angle) * radius, 1.0f, std::sin(angle) * radius);
        auto hostile = std::make_unique<Hostile_Mob>(kind,
        std::string("Summoned ") + hostile_stats(kind).label + " #" + std::to_string(++s_summon_counter), pos);
        if (!hostile->load_model()) break;
        m_hostiles.push_back(std::move(hostile));
        ++spawned;
    }
    return spawned;}

bool Mobs_Update::is_spawn_egg(Block_Types type) {
    switch (type) {
        case Block_Types::Pig_Spawn_Egg: case Block_Types::Cow_Spawn_Egg:
        case Block_Types::Chicken_Spawn_Egg: case Block_Types::Sheep_Spawn_Egg: case Block_Types::Horse_Spawn_Egg:
        case Block_Types::Zombie_Spawn_Egg: case Block_Types::Skeleton_Spawn_Egg:
        case Block_Types::Spider_Spawn_Egg: case Block_Types::SporeCrawler_Spawn_Egg: case Block_Types::RiftScarab_Spawn_Egg: case Block_Types::Witch_Spawn_Egg: case Block_Types::Slime_Spawn_Egg: case Block_Types::Stone_Colossus_Spawn_Egg:
        case Block_Types::Shadow_Stalker_Spawn_Egg: case Block_Types::Knight_Spawn_Egg:
        case Block_Types::Moon_Princess_Spawn_Egg: case Block_Types::Sun_Princess_Spawn_Egg:
        case Block_Types::Crested_Whistler_Spawn_Egg:
            return true;
        default: return false;
    }
}

bool Mobs_Update::hatch_chicks(const glm::vec3& feet,unsigned count) {
    if(count!=1&&count!=4)return false;
    auto& chickens=passive_list(Passive_Kind::Chicken);
    std::array<std::unique_ptr<Passive_Animal>,4> staged{};
    for(unsigned i=0;i<count;++i){
        auto chick=std::make_unique<Passive_Animal>(Passive_Kind::Chicken,"Hatched chick",feet);
        if(!chick->load_model())return false;
        chick->breeding().make_baby();
        staged[i]=std::move(chick);
    }
    if(chickens.size()+count>chickens.capacity())
        chickens.reserve(std::max(chickens.size()+count,chickens.capacity()*2u));
    for(unsigned i=0;i<count;++i)chickens.push_back(std::move(staged[i]));
    return true;
}

bool Mobs_Update::spawn_from_egg(Block_Types type, const glm::vec3& feet, Chunk_Manager& chunks) {
    if(type==Block_Types::Crested_Whistler_Spawn_Egg){
        constexpr auto kind=Aquatic::Kind::CrestedWhistler;
        if(!aquatic_fits(chunks,feet,Aquatic::get(kind))||remaining_wild_spawn_slots()<=0)return false;
        return add_aquatic(kind,feet,++m_aquatic_school);
    }
    static int egg_counter = 0;
    const std::string name = "Egg spawn #" + std::to_string(++egg_counter);
    if (type == Block_Types::Pig_Spawn_Egg) {
        auto mob = std::make_unique<Pig>(name, feet);
        if (!mob->load_model("assets/mobs/pig.glb")) return false;
        m_pigs.push_back(std::move(mob)); return true;
    }
    if (type == Block_Types::Cow_Spawn_Egg || type == Block_Types::Sheep_Spawn_Egg || type == Block_Types::Chicken_Spawn_Egg) {
        const Passive_Kind kind = type == Block_Types::Chicken_Spawn_Egg ? Passive_Kind::Chicken : type == Block_Types::Sheep_Spawn_Egg ? Passive_Kind::Sheep : Passive_Kind::Cow;
        auto mob = std::make_unique<Passive_Animal>(kind, name, feet);
        if (!mob->load_model()) return false;
        passive_list(kind).push_back(std::move(mob)); return true;
    }
    if (type == Block_Types::Horse_Spawn_Egg) {
        auto mob = std::make_unique<Horse>(name, feet);
        if (!mob->load_model("assets/mobs/horse.glb")) return false;
        m_horses.push_back(std::move(mob)); return true;
    }
    Hostile_Kind kind;
    if (type == Block_Types::Zombie_Spawn_Egg) kind = Hostile_Kind::Zombie;
    else if (type == Block_Types::Skeleton_Spawn_Egg) kind = Hostile_Kind::Skeleton;
    else if (type == Block_Types::Spider_Spawn_Egg) kind = Hostile_Kind::Spider;
    else if (type == Block_Types::SporeCrawler_Spawn_Egg) kind = Hostile_Kind::SporeCrawler;
    else if (type == Block_Types::RiftScarab_Spawn_Egg) kind = Hostile_Kind::RiftScarab;
    else if (type == Block_Types::Witch_Spawn_Egg) kind = Hostile_Kind::Witch;
    else if (type == Block_Types::Slime_Spawn_Egg) kind = Hostile_Kind::Slime;
    else if (type == Block_Types::Stone_Colossus_Spawn_Egg ||
             type == Block_Types::Shadow_Stalker_Spawn_Egg ||
             type == Block_Types::Moon_Princess_Spawn_Egg ||
             type == Block_Types::Sun_Princess_Spawn_Egg) {
        // Spawn eggs appear at the clicked position; /boss deliberately spawns farther away.
        const Boss_Kind boss_kind = type == Block_Types::Stone_Colossus_Spawn_Egg ? Boss_Kind::Stone_Colossus :
            type == Block_Types::Shadow_Stalker_Spawn_Egg ? Boss_Kind::Shadow_Stalker :
            type == Block_Types::Moon_Princess_Spawn_Egg ? Boss_Kind::Moon_Princess : Boss_Kind::Sun_Princess;
        auto boss = std::make_unique<Boss>(boss_kind, name,
            feet + (boss_kind == Boss_Kind::Moon_Princess || boss_kind == Boss_Kind::Sun_Princess
                    ? glm::vec3(0.0f,3.0f,0.0f) : glm::vec3(0.0f)));
        if (!boss->load_model()) return false;
        m_bosses.push_back(std::move(boss));
        return true;
    } else if (type == Block_Types::Knight_Spawn_Egg) {
        // Knight needs a safe 5x5-chunk arena: reuse its existing safe spawn finder.
        return summon_boss(Boss_Kind::Knight, feet, chunks);
    }
    else return false;
    if (!m_hostiles_enabled) return false;
    auto mob = std::make_unique<Hostile_Mob>(kind, name, feet);
    if (!mob->load_model()) return false;
    m_hostiles.push_back(std::move(mob)); return true;
}

int Mobs_Update::summon_pigs(int count, const glm::vec3& around) {
    static int s_summon_counter = 0;
    static std::mt19937 s_rng(std::random_device{}());
    std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
    std::uniform_real_distribution<float> radius_dist(2.0f, 5.0f);

    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const float angle = angle_dist(s_rng);
        const float radius = radius_dist(s_rng);
        const glm::vec3 pos = around + glm::vec3(std::cos(angle) * radius, 1.0f, std::sin(angle) * radius);
        auto pig = std::make_unique<Pig>("Summoned #" + std::to_string(++s_summon_counter), pos);
        if (!pig->load_model("assets/mobs/pig.glb")) break;
        m_pigs.push_back(std::move(pig));
        ++spawned;
    }
    return spawned;
}
int Mobs_Update::summon_cows(int count, const glm::vec3& around) {
    return summon_passive(Passive_Kind::Cow, count, around);
}
int Mobs_Update::summon_chickens(int count, const glm::vec3& around) {return summon_passive(Passive_Kind::Chicken,count,around);}
int Mobs_Update::summon_sheep(int count, const glm::vec3& around) {
    return summon_passive(Passive_Kind::Sheep, count, around);
}

int Mobs_Update::summon_zombies(int count, const glm::vec3& around) {
    return summon_hostile(Hostile_Kind::Zombie, count, around);
}

int Mobs_Update::summon_skeletons(int count, const glm::vec3& around) {
    return summon_hostile(Hostile_Kind::Skeleton, count, around);
}

int Mobs_Update::summon_spiders(int count, const glm::vec3& around) {
    return summon_hostile(Hostile_Kind::Spider, count, around);
}

int Mobs_Update::summon_horses(int count, const glm::vec3& around) {
    static int s_summon_counter = 0;
    static std::mt19937 s_rng(std::random_device{}());
    std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
    std::uniform_real_distribution<float> radius_dist(3.0f, 6.0f);

    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const float angle = angle_dist(s_rng);
        const float radius = radius_dist(s_rng);
        const glm::vec3 pos = around + glm::vec3(std::cos(angle) * radius, 1.0f, std::sin(angle) * radius);
        auto horse = std::make_unique<Horse>("Summoned horse #" + std::to_string(++s_summon_counter), pos);
        if (!horse->load_model("assets/mobs/horse.glb")) break;
        m_horses.push_back(std::move(horse));
        ++spawned;
    }
    return spawned;
}

namespace {
    // Центр тела моба: от ступней на половину высоты ~ 0.5 блока.
    glm::vec3 body_center(const glm::vec3& feet) { return feet + glm::vec3(0.0f, 0.5f, 0.0f); }
}

void Mobs_Update::visit_cloud_targets(const std::function<void(glm::vec3,float,Status_Effects&)>& visit){
    const auto list=[&](const auto& mobs,auto height){
        for(auto& m:mobs)if(!m->is_dying())visit(m->get_position(),height(*m),m->effects());
    };
    list(m_pigs,[](const auto& m){return Config::pig_height*m.breeding().size_factor();});
    const auto passive=[](const auto& m){return m.stats().height*m.breeding().size_factor();};
    list(m_cows,passive);list(m_sheep,passive);list(m_chickens,passive);
    list(m_horses,[](const auto& m){return Config::horse_height*m.breeding().size_factor();});
    list(m_hostiles,[](const auto& m){return m.stats().height;});
    list(m_knights,[](const auto&){return Knight_Ai::VISUAL_HEIGHT;});
    list(m_bosses,[](const auto& m){glm::vec3 lo,hi;m.compute_hitbox(lo,hi);return hi.y-lo.y;});
    for(auto& a:m_aquatic)if(!a->is_dying())
        visit(a->position,Aquatic::get(a->kind).height*(a->pet.baby?.6f:1.f),a->effects());
}

int Mobs_Update::splash_potion(const glm::vec3& center,float radius,const Potion_Info& potion,const std::function<bool(glm::vec3,glm::vec3)>& visible) {
    int affected=0;
    const auto duration=[&](glm::vec3 lo,glm::vec3 hi){
        float d=glm::distance(center,glm::clamp(center,lo,hi));
        if(d>radius||(visible&&!visible(center,glm::clamp(center,lo+glm::vec3(.01f),hi-glm::vec3(.01f)))))return 0.f;
        return potion.duration*std::clamp(1.f-d/radius,.25f,1.f);
    };
    const auto splash=[&](auto& mobs){for(auto& mob:mobs){
        if(mob->is_dying()||glm::distance(mob->get_position(),center)>radius+12.f)continue;
        glm::vec3 lo,hi;mob->compute_hitbox(lo,hi);const float time=duration(lo,hi);
        if(time>0){mob->effects().apply(potion.effect,time,potion.amplifier);++affected;}
    }};
    splash(m_pigs);splash(m_cows);splash(m_sheep);splash(m_chickens);splash(m_horses);splash(m_hostiles);splash(m_bosses);
    for(auto& m:m_knights){if(m->is_dying()||glm::distance(m->get_position(),center)>radius+12.f)continue;
        glm::vec3 lo,hi;m->compute_hitbox(lo,hi);const float time=duration(lo,hi);
        if(time>0){m->apply_effect(potion.effect,time,potion.amplifier);++affected;}}
    for(auto& m:m_aquatic){if(m->is_dying()||glm::distance(m->position,center)>radius+5.f)continue;
        auto a=Aquatic::get(m->kind);const float scale=m->pet.baby?.6f:1.f;
        glm::vec3 lo=m->position-glm::vec3(a.radius*scale,0,a.radius*scale),hi=m->position+glm::vec3(a.radius*scale,a.height*scale,a.radius*scale);
        const float time=duration(lo,hi);if(time>0){m->effects().apply(potion.effect,time,potion.amplifier);++affected;}}
    return affected;
}

bool Mobs_Update::mob_near(const glm::vec3& point, float radius) const {
    const auto near = [&](const auto& mobs) {
        for (const auto& mob : mobs) {
            if (mob->is_dying()) continue;
            if (glm::distance(body_center(mob->get_position()), point) <= radius) return true;
        }
        return false;
    };
    if (near(m_aquatic) || near(m_pigs) || near(m_cows) || near(m_sheep) || near(m_chickens) || near(m_horses) || near(m_hostiles)) return true;
    for (const auto& boss : m_bosses) {
        if (!boss->is_dying() && glm::distance(boss->get_position() + glm::vec3(0.0f, 1.5f, 0.0f), point) <= radius) return true;
    }
    for (const auto& knight : m_knights) {
        if (!knight->is_dying() && glm::distance(knight->get_position() + glm::vec3(0.0f, 1.55f, 0.0f), point) <= radius) return true;
    }
    return false;
}

int Mobs_Update::breed_all(const std::string& species) {
    int affected = 0;
    const auto love = [&](auto& animals) {
        for (auto& animal : animals) {
            if (!animal->is_dying() && animal->breeding().can_be_fed()) {
                animal->breeding().start_love();
                ++affected;
            }
        }
    };
    if (species == "pig") love(m_pigs);
    else if (species == "cow") love(m_cows);
    else if (species == "horse") love(m_horses);
    else if (species == "sheep") love(m_sheep);
    else if (species == "chicken") love(m_chickens);
    return affected;
}

// --- Спавн и размножение (внутренние) --------------------------------------------------------

// Считаем только живых диких животных текущего измерения. Список спящих
// не входит в бюджет: его записи восстанавливаются независимо от лимита.
int Mobs_Update::remaining_wild_spawn_slots() const {
    int remaining = Config::max_wild_passive_count;
    const auto count = [&](const auto& list, auto eligible) {
        for (const auto& mob : list) {
            if (!remaining) break;
            if (!mob->is_dying() && eligible(*mob)) --remaining;
        }
    };
    const auto all = [](const auto&) { return true; };
    count(m_pigs, all); count(m_cows, all); count(m_sheep, all); count(m_chickens, all);
    count(m_horses, [](const auto& h) { return !h.is_tamed(); });
    count(m_aquatic, [](const auto& a) { return !a.owned && !a.pet.tamed; });
    return remaining;
}

void Mobs_Update::spawn_missing_pigs(const glm::vec3& player_position, Chunk_Manager& chunks) {
    static int s_pig_counter = 0; // для уникальных имён в логах ("Хрюша #3")
    static std::mt19937 s_rng(std::random_device{}());

    if (static_cast<int>(m_pigs.size()) >= Config::min_pig_count) return;
    if (m_pig_respawn_cooldown > 0.0f) return; // недавно кого-то убили — даём миру опустеть

    const int missing = std::min(Config::min_pig_count - static_cast<int>(m_pigs.size()),
                                 remaining_wild_spawn_slots());
    for (int i = 0; i < missing; ++i) {
        std::optional<glm::vec3> spawn_position;
        for (int attempt = 0; attempt < k_spawn_attempts && !spawn_position; ++attempt) {
            spawn_position = find_ground_spawn(player_position, std::min(16.0f, m_spawn_radius * 0.7f),
                                               m_spawn_radius, Spawn_Group::Animal, true,
                                               1.0f, chunks, s_rng);
        }
        if (!spawn_position) break; // подходящего места пока нет — следующий кадр

        if (!natural_spawn_allowed("Pig", *spawn_position)) break;
        auto pig = std::make_unique<Pig>("Хрюша #" + std::to_string(++s_pig_counter), *spawn_position);
        if (!pig->load_model("assets/mobs/pig.glb")) {
            LOG_ERROR("spawn_missing_pigs: failed to load assets/mobs/pig.glb");
            break; // модель битая/отсутствует — нет смысла пытаться ещё раз в этом же вызове
        }
        m_pigs.push_back(std::move(pig));
    }
}
void Mobs_Update::spawn_missing_passive(Passive_Kind kind, const glm::vec3& player_position, Chunk_Manager& chunks) {
    static std::mt19937 s_rng(std::random_device{}());
    const Passive_Stats& st = passive_stats(kind);
    auto& list = passive_list(kind);
    const int index = index_of(kind);

    if (static_cast<int>(list.size()) >= st.min_count) return;
    if (m_passive_respawn_cooldown[index] > 0.0f) return;

    const int remaining = remaining_wild_spawn_slots();
    if (remaining == 0) return;

    // New species has a fixed spawn budget: at most one candidate group per second.
    if (kind == Passive_Kind::Chicken) m_passive_respawn_cooldown[index] = 1.f;
    const int missing = std::min(remaining, kind == Passive_Kind::Chicken ? 1 :
                                 st.min_count - static_cast<int>(list.size()));
    for (int i = 0; i < missing; ++i) {
        std::optional<glm::vec3> spawn_position;
        for (int attempt = 0; attempt < k_spawn_attempts && !spawn_position; ++attempt) {
            spawn_position = find_ground_spawn(player_position, std::min(16.0f, m_spawn_radius * 0.7f), m_spawn_radius,
                                               Spawn_Group::Animal, true, 1.0f, chunks, s_rng);
        }
        if (!spawn_position) break;
        if (!natural_spawn_allowed(st.label, *spawn_position)) break;

        static int s_counter[3] = {};
        auto animal = std::make_unique<Passive_Animal>(kind,
        std::string(st.label) + " #" + std::to_string(++s_counter[index]), *spawn_position);
        if (!animal->load_model()) {
            LOG_ERROR(std::string("spawn_missing_passive: failed to load ") + st.model_path);
            m_passive_respawn_cooldown[index] = 30.0f; // не долбим диск битой моделью каждый кадр
            break;
        }
        list.push_back(std::move(animal));
    }
}

namespace {
    // Где вид НЕ появляется сам (natural spawn, /summon не трогает). Ключ — имя вида как в логах
    // ("Pig", "Cow", "Sheep", "Horse", "Zombie", "Skeleton", "Spider"). Имена биомов — как в
    // World_Generator::biome_name. Пример: {"Horse", {"Stone Desert"}} — лошади там не спавнятся.
    struct Spawn_Ban {
        const char* species;
        std::vector<std::string> biomes;
    };
    const std::vector<Spawn_Ban> kSpawnBans = {
        // Пусто: правила задаются здесь.
    };
}

bool Mobs_Update::natural_spawn_allowed(const char* species, const glm::vec3& position) const {
    // The biome lookup can trigger world-generation work. With no configured bans
    // its result cannot affect the decision, so avoid it entirely.
    if (kSpawnBans.empty() || !m_biome_at) return true;
    const std::string biome = m_biome_at(static_cast<int>(std::floor(position.x)),
                                         static_cast<int>(std::floor(position.y)),
                                         static_cast<int>(std::floor(position.z)));
    for (const Spawn_Ban& ban : kSpawnBans) {
        if (std::string(ban.species) != species) continue;
        if (std::find(ban.biomes.begin(), ban.biomes.end(), biome) != ban.biomes.end()) return false;
    }
    return true;
}

void Mobs_Update::spawn_missing_hostiles(Hostile_Kind kind, const glm::vec3& player_position, Chunk_Manager& chunks,
                                         float sky_brightness, int night_light_floor) {
    static std::mt19937 s_rng(std::random_device{}());
    const Hostile_Stats& st = hostile_stats(kind);
    const int index = index_of(kind);

    int count = 0;
    for (const auto& hostile : m_hostiles) {
        if (hostile->kind() == kind && !hostile->is_dying()) ++count;
    }
    const int target_count = !m_night ? st.min_count :
        (m_difficulty == 0 ? std::max(1, st.min_count / 2) : st.min_count * m_difficulty);
    if (count >= target_count) return;
    if (m_hostile_respawn_cooldown[index] > 0.0f) return;
    if(kind>=Hostile_Kind::SporeCrawler)m_hostile_respawn_cooldown[index]=1.f;

    // Одна попытка за тик: точка в кольце вокруг игрока, поверхность под ней и биом.
    std::optional<glm::vec3> spawn_position;
    { OC_ZONE("Hostile spawn::find ground"); spawn_position = find_ground_spawn(
        player_position, std::min(16.0f, m_spawn_radius * 0.7f), m_spawn_radius, Spawn_Group::Hostile, false, 1.0f, chunks, s_rng);
    }
    if (!spawn_position) return; // незагруженный чанк или неподходящий биом — в другой раз
    { OC_ZONE("Hostile spawn::species restrictions");
      if (!natural_spawn_allowed(st.label, *spawn_position)) return; }

    // Враги появляются только там, где освещение меньше порога: свет в клетке над землёй —
    // максимум из блочного света и солнечного (солнечный гаснет к ночи вместе с sky_brightness).
    const int bx = static_cast<int>(std::floor(spawn_position->x));
    const int bz = static_cast<int>(std::floor(spawn_position->z));
    const int feet_y = static_cast<int>(std::floor(spawn_position->y));
    if(const auto* generator=chunks.world_generator();generator && generator->get_dimension_id()==Dimension_Id::Nether){
        const int biome=generator->get_nether_biome(bx,bz);
        if(!Nether_Fauna::habitat_allows(kind,biome))return;
    }
    const uint8_t packed_light = chunks.get_packed_light_world(bx, feet_y, bz);
    const int block_light = packed_light & 0x0F;
    const int sky_light = packed_light >> 4;
    const int sky_part = static_cast<int>(std::lround(static_cast<float>(sky_light) * sky_brightness));
    const int light = std::max({block_light, sky_part, night_light_floor});
    if (light > Config::hostile_spawn_max_light) return;

    // Wide non-humanoid bodies need clear resident cells, not a single free column.
    if(kind==Hostile_Kind::RiftScarab||kind==Hostile_Kind::SporeCrawler||Nether_Fauna::is_native(kind)){
        const auto p=*spawn_position;const float r=st.width*.5f-.001f;
        for(int y=int(std::floor(p.y));y<=int(std::floor(p.y+st.height-.001f));++y)
            for(int z=int(std::floor(p.z-r));z<=int(std::floor(p.z+r));++z)
                for(int x=int(std::floor(p.x-r));x<=int(std::floor(p.x+r));++x){
                    auto c=chunks.get_chunk_coords_for_world(x,y,z);
                    if(!chunks.is_chunk_loaded(c.x,c.y,c.z))return;
                    const auto& b=get_block_props(chunks.get_block_world(x,y,z));
                    if(b.is_solid||b.state==Block_State::Liquid)return;
                }
    }
    if(kind==Hostile_Kind::DuskHarrow){
        const auto* g=chunks.world_generator();auto b=g?g->try_biome_id(bx,feet_y-1,bz):std::optional<Biome_Id>{};
        if(!b||(*b!=Biome_Id::Taiga&&*b!=Biome_Id::Snowy_Taiga&&*b!=Biome_Id::Forest))return;
    }
    if(kind==Hostile_Kind::Slime){const auto* g=chunks.world_generator();if(g && g->get_dimension_id()==Dimension_Id::Nether){if(g->get_nether_biome(bx,bz)!=4)return;}else{auto b=g?g->try_biome_id(bx,feet_y-1,bz):std::optional<Biome_Id>{};if(!b||(*b!=Biome_Id::Slime&&*b!=Biome_Id::Swamp&&*b!=Biome_Id::Mangrove_Swamp))return;}}
    static int s_counter[static_cast<size_t>(Hostile_Kind::Count)] = {};
    auto hostile = std::make_unique<Hostile_Mob>(kind,
        std::string(st.label) + " #" + std::to_string(++s_counter[index]), *spawn_position);
    bool model_loaded;
    { OC_ZONE("Hostile spawn::load model"); model_loaded = hostile->load_model(); }
    if (!model_loaded) {
        LOG_ERROR(std::string("spawn_missing_hostiles: failed to load ") + st.model_path);
        m_hostile_respawn_cooldown[index] = 30.0f;
        return;
    }
    m_hostiles.push_back(std::move(hostile));
}

void Mobs_Update::spawn_missing_horses(const glm::vec3& player_position, Chunk_Manager& chunks) {
    static int s_horse_counter = 0;
    static std::mt19937 s_rng(std::random_device{}());

    if (std::count_if(m_horses.begin(),m_horses.end(),[](const auto& h){return !h->is_tamed()&&!h->is_dying();}) >= Config::min_horse_count) return;
    if (m_horse_respawn_cooldown > 0.0f) return; // недавно кого-то убили — даём миру опустеть

    if (remaining_wild_spawn_slots() == 0) return;

    // Одна попытка за кадр: лошадь встаёт на траву (два свободных блока над ней) в подходящем биоме.
    const std::optional<glm::vec3> spawn_position = find_ground_spawn(
        player_position, std::min(16.0f, m_spawn_radius * 0.7f), m_spawn_radius,
        Spawn_Group::Horse, true, 1.02f, chunks, s_rng);
    if (!spawn_position) return;

    if (!natural_spawn_allowed("Horse", *spawn_position)) return;
    auto horse = std::make_unique<Horse>("Horse #" + std::to_string(++s_horse_counter), *spawn_position);
    if (!horse->load_model("assets/mobs/horse.glb")) {
        LOG_ERROR("spawn_missing_horses: failed to load assets/mobs/horse.glb");
        m_horse_respawn_cooldown = 30.0f; // не долбим диск загрузкой битой модели каждый кадр
        return;
    }
    m_horses.push_back(std::move(horse));
}

void Mobs_Update::update_breeding(const glm::vec3& player_position) {
    // --- Свиньи ---
    {
        std::vector<std::unique_ptr<Pig>> babies;
        for (auto [a, b] : find_breeding_pairs(m_pigs)) {
            if (!a->breeding().in_love() || !b->breeding().in_love()) continue; // уже участвовали в другой паре
            a->breeding().finish_breeding();
            b->breeding().finish_breeding();
            const glm::vec3 pos = (a->get_position() + b->get_position()) * 0.5f + glm::vec3(0.0f, 0.3f, 0.0f);
            auto baby = std::make_unique<Pig>("Piglet", pos);
            if (baby->load_model("assets/mobs/pig.glb")) {
                LOG_INFO("Pig born");
                baby->breeding().make_baby();
                babies.push_back(std::move(baby));
            }
        }
        for (auto& baby : babies) m_pigs.push_back(std::move(baby));
    }
    // --- Коровы и овцы: пары ищутся внутри одного вида ---
    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep, Passive_Kind::Chicken}) {
        const Passive_Stats& st = passive_stats(kind);
        auto& list = passive_list(kind);
        std::vector<std::unique_ptr<Passive_Animal>> babies;
        for (auto [a, b] : find_breeding_pairs(list)) {
            if (!a->breeding().in_love() || !b->breeding().in_love()) continue; // уже участвовали в другой паре
            a->breeding().finish_breeding();
            b->breeding().finish_breeding();
            const glm::vec3 pos = (a->get_position() + b->get_position()) * 0.5f + glm::vec3(0.0f, 0.3f, 0.0f);
            auto baby = std::make_unique<Passive_Animal>(kind, std::string(st.label) + " baby", pos);
            if (baby->load_model()) {
                LOG_INFO(std::string(st.label) + " born");
                baby->breeding().make_baby();
                babies.push_back(std::move(baby));
            }
        }
        for (auto& baby : babies) list.push_back(std::move(baby));
    }
    // --- Лошади (жеребёнок запоминает, чем кормили родителей) ---
    {
        std::vector<std::unique_ptr<Horse>> babies;
        for (auto [a, b] : find_breeding_pairs(m_horses,&player_position)) {
            if (!a->breeding().in_love() || !b->breeding().in_love()) continue; // уже участвовали в другой паре
            const Block_Types food_a = a->get_last_food();
            const Block_Types food_b = b->get_last_food();
            a->breeding().finish_breeding();
            b->breeding().finish_breeding();
            const glm::vec3 pos = (a->get_position() + b->get_position()) * 0.5f + glm::vec3(0.0f, 0.3f, 0.0f);
            auto baby = std::make_unique<Horse>("Foal", pos);
            if (baby->load_model("assets/mobs/horse.glb")) {
                LOG_INFO(std::string("Horse born; parents last food: ") + get_block_props(food_a).name + " / " +
                         get_block_props(food_b).name);
                baby->breeding().make_baby();
                baby->set_parent_foods(food_a, food_b);
                babies.push_back(std::move(baby));
            }
        }
        for (auto& baby : babies) m_horses.push_back(std::move(baby));
    }
}

// --- Отрисовка -------------------------------------------------------------------------------

std::vector<glm::vec3> Mobs_Update::hostile_positions() const {
    std::vector<glm::vec3> positions;
    positions.reserve(m_hostiles.size());
    for(const auto& hostile:m_hostiles)
        if(!hostile->is_dying()&&!hostile->effects().has(Status_Effect::Invisibility)) positions.push_back(hostile->get_position());
    return positions;
}

float Mobs_Update::trace_guardian_shot(glm::vec3 origin,glm::vec3 direction,float reach,float damage,Dropped_Item_Manager* drops) const{
    Hostile_Mob* nearest=nullptr;
    float best=reach;
    for(const auto& hostile:m_hostiles){
        if(hostile->is_dying())continue;
        const auto hit=hostile->raycast_body_part(origin,direction,best);
        if(hit&&hit.distance<=best){best=hit.distance;nearest=hostile.get();}
    }
    if(!nearest)return -1.f;
    if(damage>0.f&&drops)
        with_hostile_armor(*nearest,*drops,[&](Death_Admission a){return nearest->take_damage(damage,origin,a);});
    return best;
}

bool Mobs_Update::damage_hostile_near(const glm::vec3& from,float radius,float damage,Dropped_Item_Manager& drops) {
    Hostile_Mob* nearest=nullptr;
    float best=radius*radius;
    for(const auto& hostile:m_hostiles) {
        if(hostile->is_dying()||hostile->effects().has(Status_Effect::Invisibility))continue;
        const glm::vec3 d=hostile->get_position()-from;
        const float distance2=glm::dot(d,d);
        if(distance2<best){best=distance2;nearest=hostile.get();}
    }
    if(!nearest)return false;
    with_hostile_armor(*nearest,drops,[&](Death_Admission a){return nearest->take_damage(damage,from,a);});
    return true;
}

void Mobs_Update::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient, Effect_Particles* particles, std::vector<Mob_Effect_Source>* sources) const {
    auto append_effect=[&](const Status_Effects& effects, glm::vec3 position, float height, float radius) {
        if(particles) particles->append(effects,position,height,radius);
        if(sources && !effects.empty()) sources->push_back({effects,position,height,radius});
    };
    auto nearby=[&](glm::vec3 p){const auto q=glm::vec3(view*glm::vec4(p,1.f));return glm::dot(q,q)<=96.f*96.f;};
    for(const auto& a:m_aquatic) if(!a->is_dying()&&(!a->owned||nearby(a->position))){
        if(particles||sources){const auto& st=Aquatic::get(a->kind);const float scale=a->pet.baby?.6f:1.f;append_effect(a->effects(),a->position,st.height*scale,st.radius*scale+.12f);}
        if(!a->effects().has(Status_Effect::Invisibility))a->model.render(shader,view,projection,ambient);
        if(a->cargo)for(size_t i=0;i<a->cargo->slots.size()/27;++i){
            const float yaw=glm::radians(a->yaw),x=(float(i)-float(a->cargo->slots.size()/27-1)*.5f)*.88f,z=-.88f;
            a->chest_model.set_position(a->position+glm::vec3(x*std::cos(yaw)+z*std::sin(yaw),3.0f,-x*std::sin(yaw)+z*std::cos(yaw)));
            a->chest_model.set_yaw_degrees(a->yaw);
            a->chest_model.render(shader,view,projection,ambient);
        }
    }
    for (const auto& boss : m_bosses) {
        if((particles||sources)&&!boss->is_dying()&&!boss->effects().empty()){glm::vec3 lo,hi;boss->compute_hitbox(lo,hi);append_effect(boss->effects(),boss->get_position(),hi.y-lo.y,(hi.x-lo.x)*.5f+.12f);}
        boss->render(shader, view, projection, ambient);
    }
    for (const auto& knight : m_knights) {
        if((particles||sources)&&!knight->is_dying())append_effect(knight->effects(),knight->get_position(),Knight_Ai::VISUAL_HEIGHT,1.75f);
        if(!knight->effects().has(Status_Effect::Invisibility))knight->render(shader, view, projection, ambient);
    }
    auto emit=[&](const auto& mob){if((particles||sources)&&!mob->is_dying()&&!mob->effects().empty()){const auto lo=mob->get_hitbox_min(),hi=mob->get_hitbox_max();append_effect(mob->effects(),mob->get_position(),hi.y-lo.y,std::max(hi.x-lo.x,hi.z-lo.z)*.5f+.12f);}};
    for (const auto& pig : m_pigs) {
        emit(pig);
        if(!pig->effects().has(Status_Effect::Invisibility))pig->render(shader, view, projection, ambient);
    }
    for (const auto& cow : m_cows) {
        emit(cow);
        if(!cow->effects().has(Status_Effect::Invisibility))cow->render(shader, view, projection, ambient);
    }
    for (const auto& sheep : m_sheep) {
        emit(sheep);
        if(!sheep->effects().has(Status_Effect::Invisibility))sheep->render(shader, view, projection, ambient);
    }
    for (const auto& chicken : m_chickens){emit(chicken);if(!chicken->effects().has(Status_Effect::Invisibility))chicken->render(shader,view,projection,ambient);}
    for (const auto& horse : m_horses) {
        if(horse->is_tamed()&&!nearby(horse->get_position()))continue;
        emit(horse);
        if(!horse->effects().has(Status_Effect::Invisibility))horse->render(shader, view, projection, ambient);
    }
    for (const auto& hostile : m_hostiles) {
        emit(hostile);
        if(!hostile->effects().has(Status_Effect::Invisibility))hostile->render(shader, view, projection, ambient);
    }
}

namespace {
// Без транзакции награды летальный экологический урон не завершает бой.
bool damage_knight_with_crown(Knight_Ai& knight,float damage,glm::vec3 attacker,Dropped_Item_Manager& drops) {
    std::function<void()> publish;
    const auto loot=std::array{Item_Stack{Thorn_Crown::item,1}};
    auto prepare=[&] {return drops.prepare_mob_rewards(knight.get_position(),loot,0,publish);};
    try {
        const bool killed=knight.take_damage(damage,attacker,Death_Admission::from(prepare));
        if (killed&&publish) publish();
        return killed;
    } catch (const std::bad_alloc&) {return false;}
}
}

void Mobs_Update::damage_environment(const glm::vec3& center,const Chunk_Manager& chunks,Dropped_Item_Manager& drops){
    auto nearby=[&](glm::vec3 p){auto d=p-center;return glm::dot(d,d)<=144.f*144.f;};
    auto ground=[&](auto& list,auto size){for(auto& m:list){if(m->is_dying()||!nearby(m->get_position()))continue;const auto [radius,height]=size(*m);const auto n=Environment_Damage::contact_body(chunks,m->get_position(),radius,height,m->effects());if(n)m->take_drowning_damage(float(n));}};
    ground(m_pigs,[](const auto& m){return std::pair{Config::pig_width*.5f*m.breeding().size_factor(),Config::pig_height*m.breeding().size_factor()};});
    auto passive=[](const auto& m){return std::pair{m.stats().width*.5f*m.breeding().size_factor(),m.stats().height*m.breeding().size_factor()};};
    ground(m_cows,passive);ground(m_sheep,passive);ground(m_chickens,passive);
    ground(m_horses,[](const auto& m){return std::pair{Config::horse_width*.5f*m.breeding().size_factor(),Config::horse_height*m.breeding().size_factor()};});
    // Emberback and Basalt Hopper are native to lava-scoured areas, not ordinary fire victims.
    for(auto& m:m_hostiles){
        if(m->is_dying()||m->innate_fire_immunity()||!nearby(m->get_position()))continue;
        const int n=Environment_Damage::contact_body(chunks,m->get_position(),m->stats().width*.5f,m->stats().height,m->effects());
        if(n)with_hostile_armor(*m,drops,[&](Death_Admission admission){return m->take_drowning_damage(float(n),admission);});
    }
    for(auto& a:m_aquatic){if(a->is_dying()||!nearby(a->position))continue;const auto& st=Aquatic::get(a->kind);const float scale=a->pet.baby?.6f:1.f;const auto n=Environment_Damage::contact_body(chunks,a->position,st.radius*scale,st.height*scale,a->effects());if(n)a->health=std::max(0.f,a->health-n*a->effects().damage_factor());}
    auto boss=[&](auto& list){
        for (auto& m:list) {
            if (m->is_dying()||!nearby(m->get_position())) continue;
            glm::vec3 lo,hi;
            m->compute_hitbox(lo,hi);
            const int n=Environment_Damage::contact_box(chunks,lo,hi,m->effects());
            if (!n) continue;
            if constexpr(std::is_same_v<std::remove_cvref_t<decltype(*m)>,Knight_Ai>)
                damage_knight_with_crown(*m,float(n),m->get_position(),drops);
            else if (m->take_damage(float(n),m->get_position())) set_celestial_reward(*m,false,false);
        }
    };
    boss(m_knights);boss(m_bosses);
}

std::optional<Celestial_Death::Solar_Light> Mobs_Update::nearest_solar_death_light(glm::vec3 eye) const {
    std::optional<Celestial_Death::Solar_Light> selected;
    float best = 0.f;
    for (const auto& boss : m_bosses) {
        const auto light = boss->solar_death_light();
        if (!light) continue;
        const auto delta = light->center - eye;
        const float distance_squared = glm::dot(delta, delta);
        if (distance_squared > 54.f * 54.f) continue;
        const float score = light->intensity / (1.f + .015f * distance_squared);
        if (score > best) { best = score; selected = light; }
    }
    return selected;
}

void Mobs_Update::damage_in_radius(const glm::vec3& center,float radius,float damage,Dropped_Item_Manager& drops,bool fire) {
    if (radius <= 0.0f || damage <= 0.0f) return;
    bool someone_hit = false;
    bool someone_killed = false;
    auto hit = [&](const glm::vec3& pos, auto& mob) {
        const float d = glm::distance(pos, center);
        if (d >= radius || mob->is_dying() || (fire&&mob->effects().has(Status_Effect::Fire_Resistance))) return;
        const float before = mob->get_health();
        const float amount=damage*(1.f-d/radius);
        if constexpr(std::is_same_v<std::remove_cvref_t<decltype(*mob)>,Hostile_Mob>)
            with_hostile_armor(*mob,drops,[&](Death_Admission admission){return mob->take_damage(amount,center,admission);});
        else if constexpr(std::is_same_v<std::remove_cvref_t<decltype(*mob)>,Knight_Ai>)
            damage_knight_with_crown(*mob,amount,center,drops);
        else if constexpr(std::is_same_v<std::remove_cvref_t<decltype(*mob)>,Boss>) {
            if (mob->take_damage(amount,center)) set_celestial_reward(*mob,false,false);
        } else mob->take_damage(amount,center);
        if (mob->get_health() < before) {
            someone_hit = true;
            someone_killed |= mob->is_dying();
        }
    };
    for (auto& m : m_aquatic) hit(m->get_position(),m);
    for (auto& m : m_pigs) hit(m->get_position(), m);
    for (auto& m : m_cows) hit(m->get_position(), m);
    for (auto& m : m_sheep) hit(m->get_position(), m);
    for (auto& m : m_chickens) hit(m->get_position(), m);
    for (auto& m : m_horses) hit(m->get_position(), m);
    for (auto& m : m_hostiles) if(!fire || !m->innate_fire_immunity()) hit(m->get_position(), m);
    for (auto& m : m_bosses) hit(m->get_position(), m);
    for (auto& m : m_knights) hit(m->get_position(), m);
    // One shared event, not N*N notifications when a blast hits a crowd.
    if (someone_hit) notify_peaceful_mobs(center, center, someone_killed);
}

// Propagates an audible alarm to all living peaceful mobs, regardless of species.
// More severe reaction for witnessing a kill. Inactive/dead bodies cannot panic.
void Mobs_Update::notify_peaceful_mobs(const glm::vec3& event_position,
                                      const glm::vec3& attacker, bool killed) {
    const float radius = killed ? 22.0f : 12.0f;
    const float r2 = radius * radius;
    const auto nearby = [&](const glm::vec3& at) {
        const glm::vec3 d = at - event_position;
        return glm::dot(d, d) <= r2;
    };
    for (auto& pig : m_pigs)
        if (!pig->is_dying() && nearby(pig->get_position())) pig->on_nearby_threat(attacker, killed);
    for (auto* group : {&m_cows, &m_sheep, &m_chickens})
        for (auto& animal : *group)
            if (!animal->is_dying() && nearby(animal->get_position())) animal->on_nearby_threat(attacker, killed);
    for (auto& horse : m_horses)
        if (!horse->is_dying() && nearby(horse->get_position())) horse->on_nearby_threat(attacker, killed);
}

// Local cohesion for naturally gregarious species. Deliberately not used for
// zombies, bosses or new solitary kinds. Neighbors are same-kind only; a herd
// shares a general area but does not try to occupy the same block.
void Mobs_Update::update_herds(float dt) {
    m_herd_update_timer -= dt;
    if (m_herd_update_timer > 0.0f) return;
    m_herd_update_timer = 0.6f;
    const auto guide = [this](auto& group) {
        m_herd_bins.clear(); m_herd_bins.reserve(group.size());
        for(size_t i=0;i<group.size();++i) if(!group[i]->is_dying()) {
            const auto p=group[i]->get_position(); m_herd_bins.add(p.x,p.z,i);
        }
        m_herd_bins.finish();
        for (size_t own=0;own<group.size();++own) {
            auto& mob=group[own];
            if (mob->is_dying() || mob->is_panicking() || mob->breeding().in_love()) continue;
            const glm::vec3 me = mob->get_position();
            glm::vec3 center(0.0f);
            int nearby = 0;
            float closest = 1e10f;
            glm::vec3 separation(0.f);
            int close_count=0;
            m_herd_bins.visit(me.x,me.z,10.f,[&](size_t i){
                const auto& other=group[i];
                if(mob.get()==other.get()) return false;
                const glm::vec3 delta=other->get_position()-me;
                const float d2=delta.x*delta.x+delta.z*delta.z;
                if(std::abs(delta.y)>3.f || d2>=100.f) return false;
                center+=other->get_position(); ++nearby; closest=std::min(closest,d2);
                if(d2<2.25f) {
                    if(d2>.0001f) {const float d=std::sqrt(d2);separation-=glm::vec3(delta.x,0.f,delta.z)*(1.5f-d)/d;}
                    else separation+=glm::vec3(own<i?-1.f:1.f,0.f,0.f);
                    ++close_count;
                }
                return nearby>=24; // bounded steering sample, not authoritative collision
            });
            if(close_count && glm::dot(separation,separation)>.04f) {
                mob->seek_towards(me+glm::normalize(separation)*2.5f);
                continue;
            }
            // Isolated animals keep their normal idle/wander schedule.
            if (nearby == 0 || closest < 3.5f * 3.5f) continue;
            center /= static_cast<float>(nearby);
            // A maximum of ~6 blocks offset towards the group's centroid,
            // retaining spread and preventing a crowded single-point destination.
            glm::vec3 to = center - me;
            to.y = 0.0f;
            if (glm::dot(to,to) < 2.5f * 2.5f) continue;
            const float dist = glm::length(to);
            const glm::vec3 point = me + to * (std::min(dist, 5.5f) / dist);
            mob->seek_towards(point);
        }
    };
    guide(m_pigs);
    guide(m_cows);
    guide(m_sheep); guide(m_chickens);
}

std::vector<Mobs_Update::Boss_Bar_Info> Mobs_Update::boss_bars(const glm::vec3& player_position) const {
    std::vector<Boss_Bar_Info> bars;
    constexpr float radius_squared = 120.0f * 120.0f;
    for (const auto& boss : m_bosses) {
        if (boss->is_dying()) continue;
        const glm::vec3 d = player_position - boss->get_position();
        const float d2 = glm::dot(d,d);
        if (d2 > radius_squared) continue;
        Boss_Bar_Info bar;
        bar.name = boss->name();
        bar.health = boss->get_health();
        bar.max_health = boss->get_max_health();
        bar.distance_squared = d2;
        if (boss->kind() == Boss_Kind::Moon_Princess && boss->active_parts() > 0)
            bar.state = "Shields: " + std::to_string(boss->active_parts()) + "/" + std::to_string(boss->max_active_parts());
        if (boss->kind() == Boss_Kind::Sun_Princess) {
            bar.state = boss->sun_night()?"Night flare":boss->sun_relic_enrage()?"Phase II | Enraged":boss->second_phase()?"Phase II":
                        "Hands: " + std::to_string(boss->active_parts()) + "/" + std::to_string(boss->max_active_parts());
            if (boss->sun_technique() != Boss_Choreography::Sun_Move::Idle)
                bar.state += " | " + std::string(boss->sun_technique_name());
        }
        bars.push_back(std::move(bar));
    }
    for (const auto& knight : m_knights) {
        if (knight->is_dying()) continue;
        const glm::vec3 d = player_position - knight->get_position();
        const float d2 = glm::dot(d,d);
        if (d2 > radius_squared) continue;
        Boss_Bar_Info bar;
        bar.name = knight->name();
        bar.health = knight->get_health();
        bar.max_health = Knight_Ai::MAX_HEALTH;
        bar.distance_squared = d2;
        bar.state = "Phase: " + std::to_string(knight->get_phase());
        if (knight->get_learned_pattern() != Knight_Player_Pattern::None &&
            knight->get_learning_confidence() >= .5f)
            bar.state += " | " + std::string(knight_pattern_name(knight->get_learned_pattern()));
        bars.push_back(std::move(bar));
    }
    std::sort(bars.begin(),bars.end(),[](const Boss_Bar_Info& a,const Boss_Bar_Info& b) {
        return a.distance_squared < b.distance_squared;
    });
    if (bars.size() > 3) bars.resize(3);
    return bars;
}

// A single bounded species scan per ambient interval, no allocation or world lookup.
void Mobs_Update::ambient_sound(Audio::WorldAudio& audio,glm::vec3 eye,unsigned selector) const {
    using S=Audio::Sound;
    float best=28.f*28.f;glm::vec3 position{};S sound=S::Count;
    auto consider=[&](glm::vec3 p,S kind,float weight=1.f){auto d=p-eye;float d2=glm::dot(d,d);if(d2<28.f*28.f&&d2*weight<best){best=d2*weight;position=p;sound=kind;}};
    auto scan=[&](const auto& list,S kind){const size_t n=list.size(),limit=std::min<size_t>(n,128);for(size_t i=0;i<limit;++i){auto& m=list[(size_t(selector)+i)%n];if(!m->is_dying())consider(m->get_position(),kind);}};
    switch(selector%9){
        case 0:scan(m_pigs,S::Pig);break;case 1:scan(m_cows,S::Cow);break;case 2:scan(m_sheep,S::Sheep);break;case 3:scan(m_horses,S::Horse);break;
        case 4:{size_t n=m_hostiles.size();for(size_t i=0;i<std::min<size_t>(n,64);++i){auto& m=m_hostiles[(size_t(selector)+i)%n];if(!m->is_dying())consider(m->get_position(),m->kind()==Hostile_Kind::Skeleton?S::Skeleton:m->kind()==Hostile_Kind::Spider?S::Spider:m->kind()==Hostile_Kind::RiftScarab?S::RiftScarab:m->kind()==Hostile_Kind::Witch?S::Witch:m->kind()==Hostile_Kind::Slime?S::Slime:S::Hostile,unsigned(m->kind())==(selector/9)%unsigned(Hostile_Kind::Count)?.15f:1.f);}break;}
        case 5:scan(m_knights,S::Metal);break;
        case 6:{size_t n=m_aquatic.size();constexpr S cues[]={S::Fish,S::Jelly,S::Dolphin,S::Squid,S::Turtle,S::Axolotl,S::Cat,S::Dog,S::Rabbit,S::GiantJelly,S::SlimeJelly,S::Dog,S::Cat,S::Bird};static_assert(std::size(cues)==Aquatic::stats.size());for(size_t i=0;i<std::min<size_t>(n,64);++i){auto& m=m_aquatic[(size_t(selector)+i)%n];if(!m->is_dying())consider(m->position,cues[unsigned(m->kind)],unsigned(m->kind)==(selector/9)%Aquatic::stats.size()?.15f:1.f);}break;}
        case 8:scan(m_chickens,S::Chicken);break;
        case 7:{size_t n=m_bosses.size();constexpr S cues[]={S::Colossus,S::Stalker,S::Metal,S::Moon,S::Sun};for(size_t i=0;i<std::min<size_t>(n,64);++i){auto& m=m_bosses[(size_t(selector)+i)%n];if(!m->is_dying())consider(m->get_position(),cues[unsigned(m->kind())],unsigned(m->kind())==(selector/9)%5?.15f:1.f);}break;}
    }
    if(sound!=S::Count)audio.play(sound,position,.6f,1);
}

void Mobs_Update::minimap_positions(std::vector<Minimap::Marker>& out) const {
    auto append=[&](const auto& mobs,uint32_t color,const char* name,Minimap::Kind kind){for(const auto& m:mobs)if(!m->is_dying()&&!m->effects().has(Status_Effect::Invisibility)&&out.size()<4096)out.push_back({m->get_position(),color,name,kind});};
    using K=Minimap::Kind;
    for(const auto& a:m_aquatic)if(!a->is_dying()&&!a->effects().has(Status_Effect::Invisibility)&&out.size()<4096)out.push_back({a->position,0x54cfe0,Aquatic::get(a->kind).name,K::Passive});
    append(m_pigs,0xffda45,"Pig",K::Passive);append(m_cows,0xffda45,"Cow",K::Passive);append(m_sheep,0xffda45,"Sheep",K::Passive);append(m_chickens,0xffda45,"Chicken",K::Passive);append(m_horses,0xffda45,"Horse",K::Passive);
    append(m_hostiles,0xff8b25,"Hostile",K::Hostile);append(m_bosses,0xf04cf0,"Boss",K::Boss);append(m_knights,0xf04cf0,"Knight",K::Boss);
}

namespace {
// Only published CPU chunks: never invoke procedural generation for a mob.
std::optional<Block_Types> aquatic_block(const Chunk_Manager& chunks,int x,int y,int z) {
    if(y<Config::world_min_y||y>Config::world_max_y)return {};
    auto c=chunks.get_chunk_coords_for_world(x,y,z);
    const auto* chunk=chunks.get_chunk(c.x,c.y,c.z);
    if(!chunk)return {};
    return chunk->get_block(x-c.x*Config::chunk_size,y-c.y*Config::chunk_height,z-c.z*Config::chunk_size);
}
Environmental_Death::Water_Space aquatic_water_space(const Chunk_Manager& chunks,glm::vec3 p,const Aquatic::Stats& s){
    return Aquatic::water_space(p,s,[&](int x,int y,int z){
        if(y<Config::world_min_y||y>Config::world_max_y)return std::optional<Block_Types>{Block_Types::Air};
        return aquatic_block(chunks,x,y,z);
    });
}
bool aquatic_fits(const Chunk_Manager& chunks,glm::vec3 p,const Aquatic::Stats& s) {
    using H=Aquatic::Habitat;
    if(!Aquatic::fits(p,s,[&](int x,int y,int z){
        auto b=aquatic_block(chunks,x,y,z);if(!b)return false;
        if(s.habitat==H::Water)return *b==Block_Types::Water;
        const auto& prop=get_block_props(*b);return !prop.is_solid && prop.state!=Block_State::Liquid;
    }))return false;
    if(s.habitat==H::Land){auto b=aquatic_block(chunks,int(std::floor(p.x)),int(std::floor(p.y-.05f)),int(std::floor(p.z)));return b&&get_block_props(*b).is_solid;}
    if(s.habitat==H::Air){ // reserve rider headroom even when empty
        const auto seat=p+glm::vec3(0,3.02f,0);
        auto lo=glm::ivec3(glm::floor(seat-glm::vec3(.31f,0,.31f))),hi=glm::ivec3(glm::floor(seat+glm::vec3(.31f,1.8f,.31f)));
        for(int y=lo.y;y<=hi.y;++y)for(int x=lo.x;x<=hi.x;++x)for(int z=lo.z;z<=hi.z;++z){auto b=aquatic_block(chunks,x,y,z);if(!b||*b!=Block_Types::Air)return false;}
        // Cargo is carried along the rear edge of the platform.
        for(int x=int(std::floor(p.x-1.5f));x<=int(std::floor(p.x+1.5f));++x)for(int z=int(std::floor(p.z-1.5f));z<=int(std::floor(p.z+1.5f));++z){auto b=aquatic_block(chunks,x,int(std::floor(p.y+3.6f)),z);if(!b||*b!=Block_Types::Air)return false;}
        return true;
    }
    return true;
}
using Fauna::marine;using Fauna::fauna_biome;
std::optional<Biome_Id> fauna_biome_at(const Chunk_Manager& chunks,glm::vec3 p){
    auto* g=chunks.world_generator();if(!g)return {};
    const int x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
    auto biome=g->try_biome_id(x,y,z);
    if(biome&&marine(*biome)){
        auto inland=g->try_inland_water(x,y,z);if(!inland)return {};
        if(*inland)return Biome_Id::Shallow_Water;
    }
    return biome;
}
std::optional<glm::vec3> aquatic_site(const Chunk_Manager& chunks,glm::vec3 around,Aquatic::Kind kind,std::mt19937& rng,float min_radius,float max_radius,bool natural=false) {
    using H=Aquatic::Habitat;
    std::uniform_real_distribution<float> angle(0,6.2831853f),radius(min_radius,max_radius);
    float a=angle(rng),r=radius(rng);
    int x=int(std::floor(around.x+r*std::cos(a))),z=int(std::floor(around.z+r*std::sin(a)));
    const auto& s=Aquatic::get(kind);
    const int start=std::clamp(int(std::floor(around.y))+24,Config::world_min_y+14,Config::world_max_y-6);
    for(int y=start;y>=std::max(Config::world_min_y+12,start-64);--y){
        auto b=aquatic_block(chunks,x,y,z),above=aquatic_block(chunks,x,y+1,z);
        if(!b||!above||*above!=Block_Types::Air)continue;
        glm::vec3 p{x+.5f,float(y+1),z+.5f};
        if(s.habitat==H::Water){
            if(*b!=Block_Types::Water)continue;
            bool enough=true;for(int d=1;d<s.depth;++d)if(aquatic_block(chunks,x,y-d,z)!=Block_Types::Water){enough=false;break;}
            if(!enough)continue;
            p.y=float(y-s.depth+1)+.12f;
        }else{if(!get_block_props(*b).is_solid)continue;if(s.habitat==H::Air)p.y+=3.f;else if(s.habitat==H::Bird)p.y+=1.f;}
        if(!aquatic_fits(chunks,p,s))continue;
        if(natural){auto biome=fauna_biome_at(chunks,s.habitat==H::Water?glm::vec3(p.x,float(y),p.z):glm::vec3(p.x,float(y+1),p.z));if(!biome||!fauna_biome(kind,*biome))return {};}
        return p;
    }
    return {};
}
}
std::size_t Mobs_Update::wild_fauna_count() const {
    return std::count_if(m_aquatic.begin(),m_aquatic.end(),[](const auto& a){return !a->owned&&!a->is_dying();});
}
bool Mobs_Update::add_aquatic(Aquatic::Kind kind,const glm::vec3& p,uint32_t school,bool persistent) {
    if(!persistent&&!Pets::can_add(false,wild_fauna_count()))return false;
    auto a=std::make_unique<Aquatic::Creature>(kind);
    if(!a->model.load(Aquatic::get(kind).model))return false;
    using H=Aquatic::Habitat;auto h=Aquatic::get(kind).habitat;
    a->model.set_movement_mode(h==H::Water?Mob::Movement_Mode::Swimming:(h==H::Air||h==H::Bird)?Mob::Movement_Mode::Flying:Mob::Movement_Mode::Ground);
    if(kind==Aquatic::Kind::SlimeJellyfish)a->chest_model.load("assets/mobs/carrier_chest.glb");
    a->owned=persistent;a->position=a->home=p;a->school=school;a->phase=std::uniform_real_distribution<float>(0,6.2831853f)(m_aquatic_rng);
    a->think=unsigned(m_aquatic_rng()%12);a->model.set_position(p);
    m_aquatic.push_back(std::move(a));return true;
}
int Mobs_Update::summon_aquatic(Aquatic::Kind kind,int count,const glm::vec3& around,Chunk_Manager& chunks) {
    int made=0;const uint32_t school=++m_aquatic_school;
    for(int i=0;i<std::clamp(count,0,50);++i)for(int attempt=0;attempt<4;++attempt){
        auto p=aquatic_site(chunks,around,kind,m_aquatic_rng,0,12);if(!p)continue;
        bool occupied=false;for(const auto& a:m_aquatic)if(!a->is_dying()&&glm::distance(a->position,*p)<Aquatic::get(kind).radius+Aquatic::get(a->kind).radius){occupied=true;break;}
        if(!occupied&&add_aquatic(kind,*p,school)){++made;break;}
    }
    return made;
}
void Mobs_Update::update_aquatic(float dt,const Mob_Player_View& player,Chunk_Manager& chunks,Mob_Result& result,Dropped_Item_Manager& drops) {
    using K=Aquatic::Kind;using H=Aquatic::Habitat;
    ++m_pet_tick;
    for(auto& a:m_aquatic)if(a->is_dying()){
        if(a.get()==m_ridden_slime){m_ridden_slime=nullptr;result.set_riding=true;result.riding=false;}
        // A failed batch leaves a dead, non-simulated carrier with its cargo intact.
        if(a->cargo) Carrier_Death::release(a->cargo,a->position,drops);
    }
    std::erase_if(m_aquatic,[&](const auto& a){
        if(a->is_dying())return !a->cargo;
        if(a->owned||a->pet.tamed||a.get()==m_ridden_slime)return false;
        const auto p=a->position;const auto d=p-player.position;
        if(glm::dot(d,d)>96.f*96.f||!aquatic_block(chunks,int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)))){
            m_sleeping_wild.add(wild_record(*a));return true;
        }
        return false;
    });
    if(m_aquatic_spawn_ticks)--m_aquatic_spawn_ticks;
    else if(player.overworld&&!m_wild_restore_grace){
        m_aquatic_spawn_ticks=30; // at most one site search per 1.5 seconds
        auto kind=static_cast<K>(m_aquatic_kind_cursor++%Aquatic::stats.size());const auto& s=Aquatic::get(kind);
        const int remaining = remaining_wild_spawn_slots();
        int n=0;for(const auto& a:m_aquatic)n+=!a->owned&&!a->is_dying()&&a->kind==kind;
        if(remaining>0&&n<s.cap&&Pets::can_add(false,wild_fauna_count())){auto p=aquatic_site(chunks,player.position,kind,m_aquatic_rng,9,42,true);
            if(p){auto biome=fauna_biome_at(chunks,*p);int local=0,same=0;for(const auto& a:m_aquatic){if(a->owned||a->is_dying())continue;auto d=a->position-*p;if(d.x*d.x+d.z*d.z<24.f*24.f&&Aquatic::get(a->kind).habitat==s.habitat){++local;same+=a->kind==kind;}}
                const int budget=Fauna::local_budget(s.habitat,biome&&marine(*biome));
                const int allowed=std::min(remaining,Fauna::allowance(s,n,local,same,budget,kind==K::Fish));
                const auto school=++m_aquatic_school;int made=0;
                for(int i=0;i<s.school*2&&made<allowed;++i){auto q=*p+glm::vec3(i?std::uniform_real_distribution<float>(-2,2)(m_aquatic_rng):0,0,i?std::uniform_real_distribution<float>(-2,2)(m_aquatic_rng):0);
                    if(!aquatic_fits(chunks,q,s))continue;
                    auto qb=fauna_biome_at(chunks,q);if(!qb||!fauna_biome(kind,*qb))continue;
                    bool overlap=false;for(const auto& a:m_aquatic)if(!a->is_dying()&&glm::distance(a->position,q)<s.radius+Aquatic::get(a->kind).radius){overlap=true;break;}
                    if(!overlap&&add_aquatic(kind,q,school))++made;
                }
            }
        }
    }
    auto& positions=m_fauna_positions;positions.resize(m_aquatic.size());
    m_fauna_bins.clear();m_fauna_bins.reserve(m_aquatic.size());
    for(size_t i=0;i<m_aquatic.size();++i){positions[i]=m_aquatic[i]->position;const auto p=positions[i];const auto d=p-player.position;if(!m_aquatic[i]->is_dying()&&glm::dot(d,d)<=96.f*96.f)m_fauna_bins.add(p.x,p.z,i);}
    m_fauna_bins.finish();
    // Round-robin catch-up candidates: bounded resident-space probes even with thousands of pets.
    const auto n_fauna=m_aquatic.size();const auto catch_start=n_fauna?m_pet_catch_cursor%n_fauna:0;
    const auto catch_count=std::min<std::size_t>(n_fauna,8);m_pet_catch_cursor=n_fauna?(catch_start+catch_count)%n_fauna:0;
    for(size_t i=0;i<m_aquatic.size();++i){
        auto& a=*m_aquatic[i];if(a.is_dying())continue;auto s=Aquatic::get(a.kind);bool ridden=&a==m_ridden_slime;
        auto pd=a.position-player.position;
        if(a.pet.tamed&&!a.pet.sitting&&player.alive&&glm::dot(pd,pd)>18.f*18.f){
            // Bounded catch-up in resident space; stagger checks and never load chunks for pets.
            if(n_fauna&&(i+n_fauna-catch_start)%n_fauna<catch_count){auto ss=s;if(a.pet.baby){ss.radius*=.6f;ss.height*=.6f;}
                for(auto off:{glm::vec3(2,0,0),{-2,0,0},{0,0,2},{0,0,-2},{2,1,0},{-2,1,0}}){auto p=player.position+off;p.y=std::floor(p.y+.1f)+(s.habitat==H::Bird?1.f:0.f);if(!aquatic_fits(chunks,p,ss))continue;
                    bool occupied=false;
                    // Плотный пространственный индекс исключает квадратичную проверку всех питомцев.
                    m_fauna_bins.visit(p.x,p.z,4.f,[&](std::size_t j){
                        const auto& other=m_aquatic[j];if(other.get()==&a||other->is_dying())return false;
                        const auto& os=Aquatic::get(other->kind);
                        return occupied=Aquatic::overlap(p,ss.radius,ss.height,other->position,os.radius,os.height);
                    });
                    if(!occupied){a.position=a.home=p;a.velocity=a.desired=glm::vec3(0);a.model.set_position(p);a.think=0;break;}
                }
            }
        }
        pd=a.position-player.position;if(!ridden&&glm::dot(pd,pd)>72.f*72.f)continue;
        // A persistent carrier in an unloaded area sleeps, rather than dying or requesting chunks.
        if(!aquatic_block(chunks,int(std::floor(a.position.x)),int(std::floor(a.position.y)),int(std::floor(a.position.z))))continue;
        const int regen=a.status.update(dt);a.health=std::min(s.hp,a.health+float(regen));
        if(const int poison=a.status.take_poison_ticks();poison>0&&a.health>1.f)a.health=std::max(1.f,a.health-float(poison));
        const bool was_baby=a.pet.baby!=0;
        a.pet.tick();
        if(was_baby&&!a.pet.baby&&!aquatic_fits(chunks,a.position,s))a.pet.baby=1;
        if(a.pet.baby){s.radius*=.6f;s.height*=.6f;s.speed*=.8f;}
        a.model.set_scale(a.pet.baby?.6f:1.f);
        if(s.habitat==H::Land){
            a.health=std::max(0.f,a.health-Environment_Damage::drowning(chunks,a.breath,a.position,s.height,dt,a.effects()));
            if(a.is_dying())continue;
        }
        a.hurt=std::max(0.f,a.hurt-dt);a.panic=std::max(0.f,a.panic-dt);if(a.sting)--a.sting;
        a.phase+=dt*(Aquatic::stings(a.kind)?2.f:3.f);
        if(!aquatic_fits(chunks,a.position,s)){
            bool rescued=false;for(glm::vec3 off:{glm::vec3(0,-1,0),{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0}})if(aquatic_fits(chunks,a.position+off,s)){a.position+=off;rescued=true;break;}
            if(!rescued){
                if(s.habitat==H::Water){
                    auto space=aquatic_water_space(chunks,a.position,s);
                    // A possible escape into an unpublished chunk is not evidence of dryness.
                    if(space==Environmental_Death::Water_Space::Dry)
                        for(glm::vec3 off:{glm::vec3(0,-1,0),{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0}})
                            if(aquatic_water_space(chunks,a.position+off,s)==Environmental_Death::Water_Space::Unknown){space=Environmental_Death::Water_Space::Unknown;break;}
                    if(Environmental_Death::dry_tick(a.dry,dt,space))a.kill();
                }
                continue;
            }
        }
        a.dry=0;
        if(ridden){a.desired=m_ride_input.wish_dir*5.f+glm::vec3(0,m_ride_input.vertical*3.f,0);a.home=a.position;}
        else if(a.think)--a.think;
        else{a.think=4;
            if(a.pet.tamed){
                auto delta=player.position-a.position;
                if(s.habitat==H::Bird)delta.y+=player.eye_height*.75f;
                else delta.y=0;
                const float distance=glm::length(delta);
                a.desired=glm::vec3(0);
                if(!a.pet.sitting&&player.alive){
                    if(distance>(s.habitat==H::Bird?1.45f:2.5f))a.desired=delta/std::max(distance,.01f)*s.speed*(distance>8.f?1.5f:1.f);
                    if((a.kind==K::Dog||a.kind==K::Wolf)&&!a.pet.baby&&player.survival&&distance<12.f){
                        Hostile_Mob* target=nullptr;float best=8.f*8.f;
                        // Поиск врага в соседних ячейках вместо перебора всех существ мира.
                        m_hostile_bins.visit(a.position.x,a.position.z,9.f,[&](std::size_t j){
                            auto& enemy=m_hostiles[j];if(enemy->is_dying()||(enemy->kind()==Hostile_Kind::Spider&&!player.night))return false;
                            const auto to=enemy->get_position()-a.position,owner=enemy->get_position()-player.position;
                            const float d2=glm::dot(to,to),reach=Effect_Perception::range(8.f,enemy->effects().visibility_factor());
                            if(d2<reach*reach&&d2<best&&glm::dot(owner,owner)<25.f){best=d2;target=enemy.get();}
                            return false;
                        });
                        if(target&&has_line_of_sight(chunks,a.position+glm::vec3(0,s.height*.7f,0),target->get_eye())){
                            auto d=target->get_position()-a.position;d.y=0;float length=glm::length(d);
                            if(best<1.8f*1.8f&&!a.pet.bite){
                                a.pet.bite=Pets::bite_ticks;
                                std::function<void()> publish;
                                auto admit=[&]{
                                    if(!target->has_recoverable_armor()&&target->kind()!=Hostile_Kind::Skeleton)return true;
                                    try {
                                        std::vector<Item_Stack> loot;
                                        append_hostile_armor(*target,loot);
                                        if(target->kind()==Hostile_Kind::Skeleton)loot.push_back({Block_Types::Bone,1});
                                        return drops.prepare_mob_rewards(target->get_position(),loot,0,publish);
                                    } catch(const std::bad_alloc&) {return false;}
                                };
                                if(target->take_damage(4.f,a.position,Death_Admission::from(admit))&&publish)publish();
                                result.sound(Audio::Sound::Dog,a.position,.85f,3);
                            }
                            else if(length>1.2f)a.desired=d/length*s.speed*1.4f;
                        }
                    }
                }
            }else if(a.panic<=0){
            const float t=a.phase*.13f;glm::vec3 v{std::sin(t),.22f*std::sin(a.phase*.6f),std::cos(t)};
            auto delta=a.home-a.position;if(glm::length(delta)>10.f)v+=delta*.18f;
            if(a.kind==K::Fish||a.kind==K::Dolphin||a.kind==K::Dog||a.kind==K::Wolf||a.kind==K::Rabbit||a.kind==K::Axolotl){
                glm::vec3 center(0),separation(0);int count=0;m_fauna_bins.visit(positions[i].x,positions[i].z,8.f,[&](size_t j){if(j!=i&&m_aquatic[j]->school==a.school){auto d=positions[j]-positions[i];float l=glm::dot(d,d);if(l<64){center+=d;++count;}if(l>.001f&&l<2.25f)separation-=d/std::max(l,.1f);}return false;});if(count)v+=center*(.18f/float(count))+separation*.6f;
                auto d=player.position-a.position;float l=glm::length(d);if(l>.1f&&l<5.f&&(a.kind==K::Fish||a.kind==K::Rabbit||a.kind==K::Axolotl||(a.kind==K::Ocelot&&!a.trusted)))v-=d/l*1.6f;
                if(l>2.f&&l<9.f&&(a.kind==K::Dog||a.kind==K::Wolf||(a.kind==K::Dolphin&&aquatic_fits(chunks,player.position,Aquatic::get(K::Fish)))))v+=d/l*.9f;
            }
            // Осторожные мирные виды отступают от ближайших врагов даже без прямого удара.
            if((a.kind==K::Rabbit||a.kind==K::Cat||(a.kind==K::Ocelot&&!a.trusted))&&!a.pet.tamed){
                glm::vec3 closest(0);float dmin=49.f;
                m_hostile_bins.visit(a.position.x,a.position.z,7.f,[&](std::size_t j){
                    const auto& foe=*m_hostiles[j];if(foe.is_dying())return false;
                    auto d=foe.get_position()-a.position;d.y=0;float dd=glm::dot(d,d);
                    if(dd<dmin){dmin=dd;closest=d;}return false;
                });
                if(dmin<49.f&&dmin>.01f)v-=closest/std::sqrt(dmin)*2.2f;
            }
            if(a.pet.love){float best=64.f;glm::vec3 mate(0);m_fauna_bins.visit(positions[i].x,positions[i].z,8.f,[&](size_t j){if(j==i)return false;const auto& b=*m_aquatic[j];if(b.kind!=a.kind||b.is_dying()||!Pets::may_pair(a.pet,b.pet))return false;auto d=positions[j]-positions[i];float d2=glm::dot(d,d);if(d2<best){best=d2;mate=d;}return false;});if(best<64.f&&best>1.f)v=mate;}
            if(Aquatic::stings(a.kind))v.y=.55f*std::sin(a.phase);if(a.kind==K::Turtle)v.y=-.12f;if(a.kind==K::Squid)v.y=.48f*std::sin(a.phase*.7f);
            if(s.habitat==H::Air||s.habitat==H::Bird)v.y=std::clamp((a.home.y-a.position.y)*.6f+.25f*std::sin(a.phase),-.8f,.8f);
            if(s.habitat==H::Land)v.y=0;
            // Оцелоты избегают незнакомого игрока и сохраняют собственную территорию.
            if(a.kind==K::Ocelot&&!a.trusted){auto away=a.position-player.position;away.y=0.f;
                const float d2=glm::dot(away,away);
                if(d2>0.01f&&d2<64.f)v+=away/std::sqrt(d2)*2.8f;
            }
            float len=glm::length(v);a.desired=len>.001f?v/len*s.speed:glm::vec3(0);
        }}
        bool perched=false;
        if(a.pet.tamed&&a.pet.sitting){
            a.desired=a.velocity=glm::vec3(0);
            if(s.habitat==H::Bird){
                // Посадка только на загруженную опору. Не падаем в воду и не проваливаемся сквозь потолок чанка.
                perched=Bird_Perch::descend(a.position,dt,[&](glm::ivec3 p){
                    auto block=aquatic_block(chunks,p.x,p.y,p.z);
                    if(!block)return Bird_Perch::Cell::Unknown;
                    return get_block_props(*block).is_solid?Bird_Perch::Cell::Solid:Bird_Perch::Cell::Open;
                },[&](glm::vec3 p){return aquatic_fits(chunks,p,s);});
            }
        }
        if(s.habitat==H::Land)a.desired.y=0;
        a.velocity=glm::mix(a.velocity,a.desired*a.status.speed_factor(),std::min(1.f,dt*4.f));auto step=a.velocity*dt;
        if(aquatic_fits(chunks,a.position+step,s))a.position+=step;
        else if(s.habitat==H::Land && aquatic_fits(chunks,a.position+step+glm::vec3(0,1,0),s))a.position+=step+glm::vec3(0,1,0);
        else if(s.habitat==H::Land && aquatic_fits(chunks,a.position+step-glm::vec3(0,1,0),s))a.position+=step-glm::vec3(0,1,0);
        else if(a.pet.tamed&&!a.pet.sitting&&glm::dot(step,step)>.00001f){
            const glm::vec3 side(-step.z,0,step.x);bool moved=false;
            for(auto off:{step+side,step-side,side,-side})if(aquatic_fits(chunks,a.position+off,s)){a.position+=off;moved=true;break;}
            if(!moved)a.velocity=glm::vec3(0);
        }else for(int axis=0;axis<3;++axis){glm::vec3 off(0);off[axis]=step[axis];if(aquatic_fits(chunks,a.position+off,s))a.position+=off;else{a.velocity[axis]=0;a.desired[axis]*=-1.f;}}
        if(glm::length(glm::vec2(a.velocity.x,a.velocity.z))>.05f){a.yaw=glm::degrees(std::atan2(a.velocity.x,a.velocity.z));a.model.set_yaw_degrees(a.yaw);}
        a.model.set_position(a.position);a.model.set_hurt_flash(a.hurt/.4f);
        a.model.set_roll_degrees(s.habitat!=H::Water?0.f:std::sin(a.phase)*4.f);
        if(s.habitat==H::Bird)a.model.play_animation(perched?"Sit":"Fly",true);
        // Скелетные клипы включаются только при наличии в исходной GLB-модели.
        if(s.habitat==H::Land){
            const float speed=glm::length(glm::vec2(a.velocity.x,a.velocity.z));
            const char* clip=(a.pet.tamed&&a.pet.sitting)?"Sit":
                             (a.pet.bite>Pets::bite_ticks-5)?"Attack":
                             speed>2.2f?"Run":speed>.12f?"Walk":"Idle";
            if(a.model.has_animation(clip))a.model.play_animation(clip,true);
            else if(a.model.has_animation("Idle"))a.model.play_animation("Idle",true);
        }
        a.model.update(dt);
        if(ridden){m_last_seat_position=a.seat();result.set_player_position=true;result.player_position=m_last_seat_position;}
        if(Aquatic::stings(a.kind)&&player.alive&&player.survival&&!a.sting&&Aquatic::overlap(a.position,s.radius,s.height,player.position,Config::player_width*.5f,player.body_height)){
            a.sting=Aquatic::sting_cooldown_ticks;result.jellyfish_hits.push_back(Aquatic::sting_damage(player.iron_armor_pieces)+(a.kind==K::GiantJellyfish?2:0));}
    }
    // At most one birth per tick. Only fed adults participate; no allocations until a valid birth.
    {
        const auto wild=wild_fauna_count();
        bool born=false;
        for(size_t i=0;i<m_aquatic.size()&&!born;++i){auto& a=*m_aquatic[i];
            if(a.is_dying()||!a.pet.love||glm::distance(a.position,player.position)>32.f||!Pets::can_add(a.pet.tamed,wild))continue;
            m_fauna_bins.visit(a.position.x,a.position.z,6.f,[&](size_t j){if(j<=i)return false;auto& b=*m_aquatic[j];
                if(b.is_dying()||a.kind!=b.kind||!Pets::may_pair(a.pet,b.pet)||glm::distance(a.position,b.position)>4.f)return false;
                auto baby_stats=Aquatic::get(a.kind);baby_stats.radius*=.6f;baby_stats.height*=.6f;
                for(auto off:{glm::vec3(1.6f,0,0),{-1.6f,0,0},{0,0,1.6f},{0,0,-1.6f}}){
                    const auto p=a.position+off;if(!aquatic_fits(chunks,p,baby_stats))continue;
                    bool occupied=false;
                    m_fauna_bins.visit(p.x,p.z,4.f,[&](std::size_t k){
                        const auto& other=m_aquatic[k];const auto& os=Aquatic::get(other->kind);
                        return occupied=!other->is_dying()&&Aquatic::overlap(p,baby_stats.radius,baby_stats.height,other->position,os.radius,os.height);
                    });
                    if(occupied||!add_aquatic(a.kind,p,a.school,a.pet.tamed))continue;
                    auto& child=*m_aquatic.back();child.pet.baby=Pets::grow_ticks;child.pet.tamed=a.pet.tamed;child.owned=child.pet.tamed;child.model.set_scale(.6f);
                    a.pet.bred();b.pet.bred();result.sound(Audio::Sound::Bird,p,.65f,2);born=true;break;
                }
                return born;
            });
        }
    }
}
void Mobs_Update::save_carriers(std::ostream& out) const {
    out<<Carrier_Save::magic<<'\n';
    for(const auto& a:m_aquatic)if(a->kind==Aquatic::Kind::SlimeJellyfish&&a->owned&&(!a->is_dying()||a->cargo))
        Carrier_Save::write(out,a->position,a->is_dying()?0.f:a->health,a->cargo.get(),a->is_dying()?std::string{}:a->effects().serialize(),a->is_dying()?std::string{}:a->custom_name);
}
void Mobs_Update::load_carriers(std::istream& in){
    std::string magic;if(!(in>>magic)||(magic!=Carrier_Save::magic&&magic!=Carrier_Save::legacy_magic))return;
    while(in){
        Carrier_Save::Record record;
        if(!Carrier_Save::read(in,record,Block_Registry::get_instance().get_registered_block_count(),magic==Carrier_Save::magic))break;
        if(record.health==0.f){
            // Pending cargo does not require a render model and cannot revive.
            auto a=std::make_unique<Aquatic::Creature>(Aquatic::Kind::SlimeJellyfish);
            a->owned=true;a->health=0.f;a->position=a->home=record.position;
            a->cargo=std::make_shared<Block_Entity>(std::move(record.cargo));
            m_aquatic.push_back(std::move(a));
            continue;
        }
        if(add_aquatic(Aquatic::Kind::SlimeJellyfish,record.position,++m_aquatic_school,true)){
            auto& a=*m_aquatic.back();a.owned=true;a.health=record.health;a.custom_name=std::move(record.custom_name);if(!record.effects.empty())a.effects().deserialize(record.effects);a.cargo=std::make_shared<Block_Entity>(std::move(record.cargo));
        }
    }
}

Mobs_Update::Portal_Companions Mobs_Update::take_portal_companions(const glm::vec3& departure, float radius) {
    Portal_Companions companions;
    const float radius_squared = radius * radius;
    auto near = [&](const glm::vec3& p) { const auto d=p-departure; return glm::dot(d,d)<=radius_squared; };
    // No allocations or serialization once extraction starts. The same objects
    // (including models, equipment and effects) travel across the dimension.
    const auto animal_selected = [&](const auto& a) noexcept {
        return !a->is_dying() && a->pet.tamed && !a->pet.sitting && Aquatic::tamable(a->kind) && near(a->position);
    };
    const auto horse_selected = [&](const auto& h) noexcept {
        return !h->is_dying() && h->is_tamed() && near(h->get_position()) && h.get()!=m_ridden_horse;
    };
    Portal_Transfer::prepare(companions.animals,m_aquatic,animal_selected);
    Portal_Transfer::prepare(companions.horses,m_horses,horse_selected);
    Portal_Transfer::extract_prepared(companions.animals,m_aquatic,animal_selected,[&](auto* a) noexcept {
        if(m_target_aquatic==a){m_target_aquatic=nullptr;m_target_kind=Target_Kind::None;}
    });
    Portal_Transfer::extract_prepared(companions.horses,m_horses,horse_selected,[&](auto* h) noexcept {
        if(m_target_horse==h){m_target_horse=nullptr;m_target_kind=Target_Kind::None;}
    });
    return companions;
}

void Mobs_Update::restore_portal_companions(Portal_Companions& companions) noexcept {
    Portal_Transfer::append_prepared(m_aquatic,companions.animals);
    Portal_Transfer::append_prepared(m_horses,companions.horses);
}

bool Mobs_Update::place_portal_companions(Portal_Companions& companions, const glm::vec3& landing, Chunk_Manager& chunks) {
    if(companions.empty())return true;
    // Reserve BOTH destination lists before moving either kind. A failed reserve
    // leaves ownership in the batch and a subsequent call may retry.
    std::vector<glm::vec3> positions;
    try {
        Portal_Transfer::reserve_arrival(m_aquatic,companions.animals);
        Portal_Transfer::reserve_arrival(m_horses,companions.horses);
        positions.reserve(companions.animals.size()+companions.horses.size());
        std::size_t slot=0;
        auto position_for=[&](const Aquatic::Stats& st){
            constexpr glm::vec3 offsets[]={{2,0,0},{-2,0,0},{0,0,2},{0,0,-2},{2,0,2},{-2,0,2},{2,0,-2},{-2,0,-2}};
            const std::size_t start=slot++;
            for(std::size_t i=0;i<8;++i){auto base=landing+offsets[(start+i)%8];
                for(float dy:{0.f,1.f,-1.f,2.f}){auto p=base+glm::vec3(0,dy,0);if(aquatic_fits(chunks,p,st))return p;}
            }
            return landing+offsets[start%8];
        };
        for(const auto& a:companions.animals){
            auto st=Aquatic::get(a->kind);if(a->pet.baby){st.radius*=.6f;st.height*=.6f;}
            positions.push_back(position_for(st));
        }
        for(const auto& h:companions.horses){
            (void)h;
            positions.push_back(position_for(Aquatic::Stats{"Horse", "", 1.f,.72f,1.7f,0.f,0,0,0,Aquatic::Habitat::Land}));
        }
    } catch(const std::bad_alloc&) {return false;}
    std::size_t i=0;
    for(auto& a:companions.animals){
        a->position=a->home=positions[i++];a->velocity=a->desired=glm::vec3(0);
        a->school=++m_aquatic_school;a->think=0;a->model.set_position(a->position);
    }
    for(auto& h:companions.horses)h->relocate_for_portal(positions[i++]);
    restore_portal_companions(companions);
    return true;
}

void Mobs_Update::save_pets(std::ostream& out) const {
    out<<Pet_Save::magic<<'\n';
    for(const auto& a:m_aquatic)if(a->pet.tamed&&!a->is_dying()&&Aquatic::tamable(a->kind))Pet_Save::write(out,{a->kind,a->position,a->health,a->pet,a->effects().serialize(),a->custom_name});
    for(const auto& h:m_horses)if(h->is_tamed()&&!h->is_dying())Horse_Save::write(out,{h->get_position(),h->get_health(),h->get_yaw_degrees(),h->breeding(),h->get_last_food(),h->get_parent_food_a(),h->get_parent_food_b(),h->effects().serialize(),h->custom_name});
}
bool Mobs_Update::load_pets(std::istream& in){
    const auto old_animals=m_aquatic.size(), old_horses=m_horses.size();
    const auto old_school=m_aquatic_school;
    const auto old_rng=m_aquatic_rng;
    bool ok=true;
    try {
        ok=Owned_Animal_Save::read_all(in,[&](const Pet_Save::Record& r){
            if(!ok)return;
            if(add_aquatic(r.kind,r.position,++m_aquatic_school,true)){auto& a=*m_aquatic.back();a.pet=r.state;a.owned=true;a.health=r.health;a.custom_name=r.custom_name;if(!r.effects.empty())a.effects().deserialize(r.effects);a.model.set_scale(a.pet.baby?.6f:1.f);}
            else ok=false;
        },[&](const Horse_Save::Record& h){
            if(!ok)return;
            auto horse=std::make_unique<Horse>("Tamed Horse",h.position);
            if(horse->load_model("assets/mobs/horse.glb")){horse->restore_tamed(h.hp,h.yaw,h.breeding,h.last,h.a,h.b);horse->custom_name=h.custom_name;if(!h.effects.empty())horse->effects().deserialize(h.effects);m_horses.push_back(std::move(horse));}
            else ok=false;
        }) && ok;
    } catch (...) {ok=false;}
    if(!ok){
        m_aquatic.resize(old_animals);m_horses.resize(old_horses);
        m_aquatic_school=old_school;m_aquatic_rng=old_rng;
    }
    return ok;
}

bool Mobs_Update::prepare_pets(std::istream* input,Prepared_Pets& result) noexcept {
    const auto old_rng=m_aquatic_rng;
    const auto old_school=m_aquatic_school;
    m_aquatic_school=0;
    const bool ok=Portal_Transfer::stage_lists(m_aquatic,m_horses,result.pets.animals,result.pets.horses,
        [&]{return !input||load_pets(*input);});
    if(ok){result.rng=m_aquatic_rng;result.school=m_aquatic_school;}
    m_aquatic_rng=old_rng;m_aquatic_school=old_school;
    return ok;
}

void Mobs_Update::install_prepared_pets(Prepared_Pets&& prepared) noexcept {
    // Called directly after clear(), before loading other destination mobs.
    m_aquatic.swap(prepared.pets.animals);m_horses.swap(prepared.pets.horses);
    m_aquatic_rng=prepared.rng;m_aquatic_school=prepared.school;
}

void Mobs_Update::save_bosses(std::ostream& out) const {
    out<<Boss_State_Save::magic<<'\n';
    for (const auto& boss:m_bosses) {
        const auto state=boss->persistent_state();
        // Обычные поверженные боссы без отложенного финала уже отдали лут.
        if (boss->is_dying()&&!state.death) continue;
        if (!Boss_State_Save::valid(state)) {
            out.setstate(std::ios::failbit);
            return;
        }
        Boss_State_Save::write(out,state);
    }
    for (const auto& knight:m_knights) if (!knight->is_dying()) {
        const auto state=knight->persistent_state();
        if (!Boss_State_Save::valid(state)) {
            out.setstate(std::ios::failbit);
            return;
        }
        Boss_State_Save::write(out,state);
    }
}

bool Mobs_Update::prepare_bosses(std::istream* input,Prepared_Bosses& result) noexcept {
    try {
        Prepared_Bosses staged;
        if (input) {
            std::string header;
            if (!std::getline(*input,header) ||
                (header!=Boss_State_Save::magic && header!=Boss_State_Save::legacy_magic)) return false;
            const bool legacy=header==Boss_State_Save::legacy_magic;
            std::string line;
            while (std::getline(*input,line)) {
                const bool ok=[&] {
                    if (line.size()>12288 || line.size()<4) return false;
                    std::istringstream row(line);
                    if (line[0]=='B') {
                        Boss_State_Save::Boss_Record record;
                        if (!Boss_State_Save::read(row,record) || (legacy&&record.death)) return false;
                        auto boss=std::make_unique<Boss>(static_cast<Boss_Kind>(record.kind),record.name,record.position);
                        if (!boss->load_model()||!boss->restore_state(record)) return false;
                        staged.bosses.push_back(std::move(boss));
                    } else if (line[0]=='K') {
                        Boss_State_Save::Knight_Record record;
                        if (!Boss_State_Save::read(row,record)) return false;
                        auto knight=std::make_unique<Knight_Ai>(record.name,record.position);
                        if (!knight->load_model()||!knight->restore_state(record)) return false;
                        staged.knights.push_back(std::move(knight));
                    } else return false;
                    return true;
                }();
                // Запись нового формата может владеть единственной копией
                // награды. Не загружаем половину списка и не теряем её.
                if (!ok && !legacy) return false;
            }
            if (input->bad()||!input->eof()) return false;
        }
        result=std::move(staged);
        return true;
    } catch (...) { return false; }
}

void Mobs_Update::install_prepared_bosses(Prepared_Bosses&& prepared) noexcept {
    m_target_boss=nullptr;
    m_target_knight=nullptr;
    m_solar_blast_proposer=nullptr;
    m_bosses.swap(prepared.bosses);
    m_knights.swap(prepared.knights);
}

void Mobs_Update::save_wild(std::ostream& out)const{
    out<<Wild_Mob_Save::magic<<'\n';
    m_sleeping_wild.save(out);
    auto write=[&](const auto& list,auto eligible){for(const auto& m:list)if(!m->is_dying()&&eligible(*m)){auto r=wild_record(*m);if(Wild_Mob_Save::valid(r))Wild_Mob_Save::write(out,r);}};
    auto all=[](const auto&){return true;};
    write(m_pigs,all);write(m_cows,all);write(m_sheep,all);write(m_chickens,all);write(m_hostiles,all);
    for(const auto& mob:m_hostiles)if(mob->splits_on_death()){
        auto r=Wild_Mob_Save::pending_split(mob->get_position(),mob->slime_tier());
        if(Wild_Mob_Save::valid(r))Wild_Mob_Save::write(out,r);
    }
    write(m_horses,[](const auto& h){return !h.is_tamed();});
    write(m_aquatic,[](const auto& a){return (!a.owned||a.trusted)&&!a.pet.tamed;});
}
void Mobs_Update::wake_wild(const Mob_Player_View& player,Chunk_Manager& chunks){
    const float range=std::min(128.f,m_spawn_radius*1.25f);
    m_sleeping_wild.wake(player.position,range,16,[&](const Record& r){
        const auto d=r.position-player.position;
        if(d.x*d.x+d.z*d.z>range*range||std::abs(d.y)>96.f)return false;
        if(r.group==Group::Fauna&&(!player.overworld||glm::dot(d,d)>72.f*72.f))return false;
        if(Wild_Mob_Save::hostile_record(r)&&!m_hostiles_enabled)return false;
        if(r.group==Group::PendingSplit){
            if(!publish_slime_split(m_hostiles,r.tier,r.position,player.position,chunks))return false;
            m_wild_restore_grace=20;return true;
        }
        auto sample=[&](glm::vec3 p){return aquatic_block(chunks,int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));};
        auto foot=sample(r.position);if(!foot)return false;
        // Test complete conservative body volume in resident chunks before creating a model.
        auto fits=[&](float width,float height){const auto lo=glm::ivec3(glm::floor(r.position-glm::vec3(width*.5f,0,width*.5f))),hi=glm::ivec3(glm::floor(r.position+glm::vec3(width*.5f,std::max(.05f,height-.001f),width*.5f)));for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){auto b=aquatic_block(chunks,x,y,z);if(!b||get_block_props(*b).is_solid)return false;}return true;};
        auto restore=[&](auto& m){m.custom_name=r.custom_name;if(!r.effects.empty())m.effects().deserialize(r.effects);m_wild_restore_grace=20;};
        switch(r.group){
        case Group::PendingSplit:return false;
        case Group::Pig:{const float scale=r.breeding.size_factor();if(!fits(Config::pig_width*scale,Config::pig_height*scale))return false;auto m=std::make_unique<Pig>("Pig",r.position);if(!m->load_model("assets/mobs/pig.glb"))return false;m->restore_wild(r.hp,r.yaw,r.breeding);m->leash=r.leash;restore(*m);m_pigs.push_back(std::move(m));return true;}
        case Group::Passive:{auto k=Passive_Kind(r.kind);const auto& st=passive_stats(k);const float scale=r.breeding.size_factor();if(!fits(st.width*scale,st.height*scale))return false;auto m=std::make_unique<Passive_Animal>(k,st.label,r.position);if(!m->load_model())return false;m->restore_wild(r.hp,r.yaw,r.breeding,r.wool,r.wool_timer,r.egg_timer);m->leash=r.leash;restore(*m);passive_list(k).push_back(std::move(m));return true;}
        case Group::Horse:{const float scale=r.breeding.size_factor();if(!fits(Config::horse_width*scale,Config::horse_height*scale))return false;auto m=std::make_unique<Horse>("Horse",r.position);if(!m->load_model("assets/mobs/horse.glb"))return false;m->restore_wild(r.hp,r.yaw,r.breeding,Block_Types(r.last_food),Block_Types(r.parent_a),Block_Types(r.parent_b));restore(*m);m_horses.push_back(std::move(m));return true;}
        case Group::Hostile:{auto k=Hostile_Kind(r.kind);const auto& st=hostile_stats(k,r.tier);if(!fits(st.width,st.height))return false;auto m=std::make_unique<Hostile_Mob>(k,st.label,r.position,r.tier,false);if(!m->load_model())return false;m->restore_wild(r.hp,r.yaw);Mob_Equipment gear;if(!Wild_Mob_Save::restore_equipment(r,gear))return false;m->restore_equipment(std::move(gear));restore(*m);m_hostiles.push_back(std::move(m));return true;}
        case Group::Fauna:{auto k=Aquatic::Kind(r.kind);auto st=Aquatic::get(k);if(r.pet.baby){st.radius*=.6f;st.height*=.6f;}if(!aquatic_fits(chunks,r.position,st))return false;
            // Restoration is not natural spawning: do not lose existing animals to a population cap.
            if(!add_aquatic(k,r.position,++m_aquatic_school,true))return false;auto& m=*m_aquatic.back();m.owned=r.trusted;m.trusted=r.trusted;m.pet=r.pet;m.health=std::min(r.hp,st.hp);m.yaw=r.yaw;m.model.set_yaw_degrees(r.yaw);m.model.set_scale(r.pet.baby?.6f:1.f);restore(m);return true;}
        }
        return false;
    });
}

bool Mobs_Update::equip_hostile_armor_in_cell(glm::ivec3 p,Item_Stack& source) {
    using namespace Piston_Entities;
    const Box outlet{glm::vec3(p),glm::vec3(p)+glm::vec3(1.f)};
    for(auto& h:m_hostiles){
        if(h->is_dying()||!overlaps(outlet,feet_box(h->get_position(),h->stats().width*.5f,h->stats().height)))continue;
        if(h->equip_armor_from(source))return true;
    }
    return false;
}

void Mobs_Update::visit_pressure_bodies(const std::function<void(glm::vec3,float)>& visit) const {
    const auto ground=[&](const auto& list,auto radius){
        for(const auto& m:list)if(!m->is_dying())visit(m->get_position(),radius(*m));
    };
    ground(m_pigs,[](const auto& m){return Config::pig_width*.5f*m.breeding().size_factor();});
    const auto passive=[](const auto& m){return m.stats().width*.5f*m.breeding().size_factor();};
    ground(m_cows,passive);ground(m_sheep,passive);ground(m_chickens,passive);
    ground(m_horses,[](const auto& m){return Config::horse_width*.5f*m.breeding().size_factor();});
    ground(m_hostiles,[](const auto& m){return m.stats().width*.5f;});
    for(const auto& a:m_aquatic)if(!a->is_dying())
        visit(a->position,Aquatic::get(a->kind).radius*(a->pet.baby?.6f:1.f));
    const auto bosses=[&](const auto& list){
        for(const auto& b:list)if(!b->is_dying()){
            glm::vec3 lo,hi;b->compute_hitbox(lo,hi);
            visit({(lo.x+hi.x)*.5f,lo.y,(lo.z+hi.z)*.5f},.5f*std::max(hi.x-lo.x,hi.z-lo.z));
        }
    };
    bosses(m_bosses);bosses(m_knights);
}

void Mobs_Update::stage_piston_entities(Piston_Entities::Transaction& tx,
        std::optional<Piston_Entities::Box> rider, const std::function<void(Piston_Entities::Push)>& move_rider){
    using namespace Piston_Entities;
    if(rider&&((m_ridden_horse&&m_ridden_horse->is_dying())||(m_ridden_slime&&m_ridden_slime->is_dying())))
        tx.consider(*rider,[](Push){},false);
    auto ground=[&](auto& list,auto size){
        for(auto& m:list){if(!tx.valid())return;if(m->is_dying())continue;
            const auto [radius,height]=size(*m);auto* body=m.get();
            const auto box=feet_box(body->get_position(),radius,height);
            const bool ridden=static_cast<const void*>(body)==static_cast<const void*>(m_ridden_horse);
            if(ridden&&rider&&move_rider)tx.consider_pair(box,*rider,[this,body,move_rider](Push p){
                body->piston_displace(p.delta,p.slime);m_last_seat_position+=p.delta;move_rider(p);
            });
            else tx.consider(box,[body](Push p){body->piston_displace(p.delta,p.slime);},!ridden);
        }
    };
    ground(m_pigs,[](const auto& m){return std::pair{Config::pig_width*.5f*m.breeding().size_factor(),Config::pig_height*m.breeding().size_factor()};});
    auto passive=[](const auto& m){return std::pair{m.stats().width*.5f*m.breeding().size_factor(),m.stats().height*m.breeding().size_factor()};};
    ground(m_cows,passive);ground(m_sheep,passive);ground(m_chickens,passive);
    ground(m_horses,[](const auto& m){return std::pair{Config::horse_width*.5f*m.breeding().size_factor(),Config::horse_height*m.breeding().size_factor()};});
    ground(m_hostiles,[](const auto& m){return std::pair{m.stats().width*.5f,m.stats().height};});
    for(auto& a:m_aquatic){if(!tx.valid())return;if(a->is_dying())continue;
        const auto& st=Aquatic::get(a->kind);const float scale=a->pet.baby?.6f:1.f;auto* body=a.get();
        const auto box=feet_box(a->position,st.radius*scale,st.height*scale);
        const auto move=[body](Push p){
            body->position+=p.delta;body->model.set_position(body->position);
            if(p.slime)for(int i=0;i<3;++i)if(p.delta[i]!=0)body->velocity[i]=p.delta[i]>0?20.f:-20.f;
        };
        if(body==m_ridden_slime&&rider&&move_rider)tx.consider_pair(box,*rider,[this,move,move_rider](Push p){
            move(p);m_last_seat_position+=p.delta;move_rider(p);
        });
        else tx.consider(box,move,body!=m_ridden_slime);
    }
    // Boss choreography / arena constraints are not yet displacement-aware.
    auto bosses=[&](auto& list){for(auto& b:list){if(!tx.valid())return;if(b->is_dying())continue;glm::vec3 lo,hi;b->compute_hitbox(lo,hi);tx.consider({lo,hi},[](Push){},false);}};
    bosses(m_knights);bosses(m_bosses);
}
