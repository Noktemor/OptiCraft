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

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <random>

#include "utils/logging/Logger.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/Shader.h"
#include "world/generation/World_Generator.h"

#include <optional>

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
            return glm::vec3(x, static_cast<float>(y) + height_above_ground, z);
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
    // Шаг 0.5 блока — достаточно, чтобы не проскочить тонкую стену.
    bool has_line_of_sight(const Chunk_Manager& chunks, const glm::vec3& from, const glm::vec3& to) {
        const glm::vec3 delta = to - from;
        const float length = glm::length(delta);
        const int steps = std::max(1, static_cast<int>(length / 0.5f));
        for (int i = 1; i < steps; ++i) {
            const glm::vec3 p = from + delta * (static_cast<float>(i) / static_cast<float>(steps));
            const Block_Types block = chunks.get_block_world(
            static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y)), static_cast<int>(std::floor(p.z)));
            if (get_block_props(block).is_solid) return false;
        }
        return true;
    }
    // Общая логика размножения для любого вида (Pig/Passive_Animal/Horse имеют breeding(), get_position(),
    // seek_towards() и is_dying()/kill()). Возвращает пары, у которых родился детёныш.
    template <class Animal>
    std::vector<std::pair<Animal*, Animal*>> find_breeding_pairs(std::vector<std::unique_ptr<Animal>>& animals) {
        std::vector<std::pair<Animal*, Animal*>> born;
        for (size_t i = 0; i < animals.size(); ++i) {
            Animal& a = *animals[i];
            if (a.is_dying() || !a.breeding().in_love()) continue;

            // Ближайший влюблённый партнёр того же вида в радиусе поиска.
            Animal* partner = nullptr;
            float best = Config::animal_breed_search_radius;
            for (size_t j = 0; j < animals.size(); ++j) {
                if (i == j) continue;
                Animal& b = *animals[j];
                if (b.is_dying() || !b.breeding().in_love()) continue;
                const float d = glm::length(glm::vec2(b.get_position().x - a.get_position().x,
                                                      b.get_position().z - a.get_position().z));
                if (d < best) { best = d; partner = &b; }
            }
            if (!partner) continue;

            a.seek_towards(partner->get_position());
            // Пара считается один раз (индекс i < индекса партнёра).
            if (best < 1.6f && &a < partner) born.emplace_back(&a, partner);
        }
        return born;
    }
    int index_of(Passive_Kind kind) { return static_cast<int>(kind); }
    int index_of(Hostile_Kind kind) { return static_cast<int>(kind); }
}

// --- Жизненный цикл ---------------------------------------------------------------------------

void Mobs_Update::clear() {
    m_navigation.clear();
    m_bosses.clear();
    m_knights.clear();
    m_target_boss = nullptr;
    m_target_knight = nullptr;
    m_pigs.clear();
    m_cows.clear();
    m_sheep.clear();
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
    m_passive_respawn_cooldown = {0.0f, 0.0f};
    m_hostile_respawn_cooldown = {0.0f, 0.0f, 0.0f};
    m_horse_respawn_cooldown = 0.0f;
}

void Mobs_Update::set_hostiles_enabled(bool enabled) {
    m_hostiles_enabled = enabled;
    if (!enabled) {
        m_hostiles.clear();
        m_target_hostile = nullptr;
        if (m_target_kind == Target_Kind::Hostile) m_target_kind = Target_Kind::None;
    }
}

std::vector<std::unique_ptr<Passive_Animal>>& Mobs_Update::passive_list(Passive_Kind kind) {
    return kind == Passive_Kind::Sheep ? m_sheep : m_cows;
}

// --- Тики ------------------------------------------------------------------------------------

Mob_Result Mobs_Update::update_tick(float dt, const Mob_Player_View& player, Chunk_Manager& chunks) {
    Mob_Result result;
    m_spawn_radius = player.spawn_radius;
    m_difficulty = player.difficulty;
    m_night = player.night;
    const float limit = m_spawn_radius * 1.5f;
    const auto far = [&](const auto& mob) {
        const auto d = mob->get_position() - player.position;
        return d.x * d.x + d.z * d.z > limit * limit;
    };
    // Сброс прицела до удаления объектов, на которые он может указывать.
    m_target_kind = Target_Kind::None;
    m_target_boss_part = -1;
    m_target_pig = nullptr; m_target_passive = nullptr;
    m_target_horse = nullptr; m_target_hostile = nullptr;
    const auto prune = [&](auto& list) {
        list.erase(std::remove_if(list.begin(), list.end(), far), list.end());
    };
    prune(m_pigs); prune(m_cows); prune(m_sheep); prune(m_hostiles);
    { OC_ZONE("Mobs tick::navigation snapshots"); m_navigation.tick(chunks,player.position); }
    m_horses.erase(std::remove_if(m_horses.begin(), m_horses.end(),
        [&](const auto& horse) { return horse.get() != m_ridden_horse && far(horse); }), m_horses.end());
    { OC_ZONE("Mobs tick::hostiles"); update_hostiles(dt, player, chunks, result); }
    if (!m_knights.empty()) {
        OC_ZONE("Mobs tick::knights");
        Knight_Player_View knight_view;
        knight_view.position = player.position;
        knight_view.velocity = player.velocity;
        knight_view.forward = player.forward;
        knight_view.eye_height = player.eye_height;
        knight_view.alive = player.alive;
        for (auto& knight : m_knights) {
            result.add_player_hit(knight->update(dt, knight_view, chunks, &m_navigation).player_damage);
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
        for (auto& boss : m_bosses) {
            result.add_player_hit(boss->update(dt, boss_view, &chunks, &m_navigation).player_damage);
        }
        m_bosses.erase(std::remove_if(m_bosses.begin(), m_bosses.end(),
                       [this](const std::unique_ptr<Boss>& boss) {
                           if (!boss->is_removable()) return false;
                           if (m_target_boss == boss.get()) {
                               m_target_boss = nullptr;
                               if (m_target_kind == Target_Kind::Boss) m_target_kind = Target_Kind::None;
                           }
                           return true;
                       }),
                       m_bosses.end());
    }
    m_pig_respawn_cooldown = std::max(0.0f, m_pig_respawn_cooldown - dt);
    { OC_ZONE("Mobs tick::spawn pigs"); spawn_missing_pigs(player.position, chunks); }
    { OC_ZONE("Mobs tick::update pigs");
        Tick::parallel_for(m_pigs.size(), 8, [&](std::size_t i) { m_pigs[i]->update(dt, chunks, &m_navigation); });
    }

    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep}) {
        const int i = index_of(kind);
        m_passive_respawn_cooldown[i] = std::max(0.0f, m_passive_respawn_cooldown[i] - dt);
        { OC_ZONE("Mobs tick::spawn passive"); spawn_missing_passive(kind, player.position, chunks); }
        { OC_ZONE("Mobs tick::update passive");
            auto& animals = passive_list(kind);
            Tick::parallel_for(animals.size(), 8, [&](std::size_t index) { animals[index]->update(dt, chunks, &m_navigation); });
        }
}

    { OC_ZONE("Mobs tick::herds"); update_herds(dt); }
    { OC_ZONE("Mobs tick::breeding"); update_breeding(); }

    // Убитые животные исчезают, когда доиграна анимация падения (мясо выпало ещё в момент удара).
    m_pigs.erase(std::remove_if(m_pigs.begin(), m_pigs.end(),
                     [](const std::unique_ptr<Pig>& pig) { return pig->is_removable(); }),
                 m_pigs.end());

    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep}) {
        auto& list = passive_list(kind);
        list.erase(std::remove_if(list.begin(), list.end(),
        [](const std::unique_ptr<Passive_Animal>& animal) { return animal->is_removable(); }),
        list.end());
    }
    return result;
}

// --- Враги -----------------------------------------------------------------------------------

void Mobs_Update::update_hostiles(float dt, const Mob_Player_View& player, Chunk_Manager& chunks, Mob_Result& result) {
    OC_ZONE("Mobs::update_hostiles");
    for (Hostile_Kind kind : {Hostile_Kind::Zombie, Hostile_Kind::Skeleton, Hostile_Kind::Spider}) {
        const int i = index_of(kind);
        m_hostile_respawn_cooldown[i] = std::max(0.0f, m_hostile_respawn_cooldown[i] - dt);
        if (m_hostiles_enabled) {
            OC_ZONE("Mobs tick::spawn hostiles");
            spawn_missing_hostiles(kind, player.position, chunks, player.sky_brightness, player.night_light_floor);
        }
    }
    if (m_hostiles.empty()) return;

    // 1) Кто видит игрока: дистанция (вдвое меньше, если он крадётся) и луч через блоки.
    //    Пауки игрока видят только ночью.
    const glm::vec3 player_eye = player.position + glm::vec3(0.0f, player.eye_height, 0.0f);
    std::vector<unsigned char> seen(m_hostiles.size(), 0);
    Tick::parallel_for(m_hostiles.size(), 8, [&](std::size_t i) {
        const Hostile_Mob& hostile = *m_hostiles[i];
        if (hostile.is_dying() || !player.alive) return;
        if (hostile.kind() == Hostile_Kind::Spider && !player.night) return;
        const float range = hostile.stats().detect_range * (player.sneaking ? 0.5f : 1.0f);
        const glm::vec3 d = player.position - hostile.get_position();
        const float horizontal = glm::length(glm::vec2(d.x, d.z));
        if (horizontal > range || std::abs(d.y) > range * 0.5f) return;
        seen[i] = has_line_of_sight(chunks, hostile.get_eye(), player_eye);
    });
    // One alert per recipient; repeating the same alert from every witness has no effect.
    std::vector<size_t> witnesses;
    for (size_t i=0; i<seen.size(); ++i) if (seen[i]) witnesses.push_back(i);
    constexpr float alert_sq = Config::hostile_alert_radius * Config::hostile_alert_radius;
    for (size_t j=0; j<m_hostiles.size(); ++j) {
        if (m_hostiles[j]->is_dying()) continue;
        const auto pos = m_hostiles[j]->get_position();
        for (auto i : witnesses) {
            if (i == j) continue;
            const auto d = m_hostiles[i]->get_position() - pos;
            if (d.x*d.x+d.z*d.z <= alert_sq) { m_hostiles[j]->alert(player.position); break; }
        }
    }

    // 3) Добыча пауков: ближайшая живая лошадь в радиусе обнаружения паука.
    std::vector<Horse*> spider_prey(m_hostiles.size(), nullptr);
    for (size_t i = 0; i < m_hostiles.size(); ++i) {
        const Hostile_Mob& hostile = *m_hostiles[i];
        if (hostile.is_dying() || hostile.kind() != Hostile_Kind::Spider) continue;
        float best = hostile.stats().detect_range;
        for (const auto& horse : m_horses) {
            if (horse->is_dying()) continue;
            const glm::vec3 d = horse->get_position() - hostile.get_position();
            const float dist = glm::length(glm::vec2(d.x, d.z));
            if (dist <= best) {
                best = dist;
                spider_prey[i] = horse.get();
            }
        }
    }

    // 4) Обновление: погоня, удар в упор, блуждание. Удар по лошади — отдельно от удара по игроку.
    Hostile_Context context;
    context.player_position = player.position;
    context.player_alive = player.alive;
    context.player_speed = player.horizontal_speed;
    std::vector<Hostile_Context> contexts(m_hostiles.size());
    std::vector<Hostile_Result> results(m_hostiles.size());
    for (size_t i = 0; i < m_hostiles.size(); ++i) {
        Hostile_Mob& hostile = *m_hostiles[i];
        context.player_seen = seen[i];
        context.player_targetable = hostile.kind() != Hostile_Kind::Spider || player.night;
        Horse* prey = spider_prey[i];
        context.prey_valid = prey != nullptr;
        if (prey) {
            context.prey_min = prey->get_hitbox_min();
            context.prey_max = prey->get_hitbox_max();
            context.prey_position = 0.5f * (context.prey_min + context.prey_max);
        }
        contexts[i] = context;
    }
    Tick::parallel_for(m_hostiles.size(), 8, [&](std::size_t i) {
        results[i] = m_hostiles[i]->update(dt, chunks, contexts[i], &m_navigation);
    });
    for (std::size_t i=0; i<m_hostiles.size(); ++i) {
        auto& hostile = *m_hostiles[i];
        auto* prey = spider_prey[i];
        const auto& r = results[i];
        result.add_player_hit(r.player_damage);
        if (r.hit_horse && prey && !prey->is_dying()) {
            const glm::vec3 pos = prey->get_position();
            const float before = prey->get_health();
            if (prey->take_damage(r.horse_damage, hostile.get_position())) {
                m_horse_respawn_cooldown = Config::horse_respawn_delay;
            }
            if (prey->get_health() < before) notify_peaceful_mobs(pos, hostile.get_position(), prey->is_dying());
        }
    }

    m_hostiles.erase(std::remove_if(m_hostiles.begin(), m_hostiles.end(),
                         [](const std::unique_ptr<Hostile_Mob>& hostile) { return hostile->is_removable(); }),
                     m_hostiles.end());
}

// --- По кадрам: лошади и езда (КОМПРОМИСС) ---------------------------------------------------

Mob_Result Mobs_Update::update_frame(float dt, const Mob_Player_View& player, const Mob_Blocked_Fn& blocked,
                                     Chunk_Manager& chunks) {
    OC_ZONE("Mobs::update_frame");
    Mob_Result result;
    Mob_Player_View current = player;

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

    spawn_missing_horses(current.position, chunks);

    m_horse_herd_timer -= dt;
    if (m_horse_herd_timer <= 0.0f) {
        m_horse_herd_timer = 0.65f;
        for (auto& horse : m_horses) {
            const Horse_State state = horse->get_ai().get_state();
            if (horse->is_dying() || horse->has_rider() || horse->is_tamed() || horse->breeding().in_love() ||
                state == Horse_State::Flee || state == Horse_State::Scared ||
                state == Horse_State::Taming || state == Horse_State::Ridden) continue;
            // Keep spider hunting above herd cohesion in the original horse AI.
            bool hunting = false;
            for (const auto& hostile : m_hostiles) {
                if (hostile->is_dying() || hostile->kind() != Hostile_Kind::Spider) continue;
                const glm::vec3 delta = hostile->get_position() - horse->get_position();
                if (glm::dot(delta, delta) < Config::horse_hunt_range * Config::horse_hunt_range) {
                    hunting = true;
                    break;
                }
            }
            if (hunting) continue;
            float nearest_dist = 100.0f;
            const Horse* nearest = nullptr;
            for (const auto& other : m_horses) {
                if (horse.get() == other.get() || other->is_dying()) continue;
                const glm::vec3 d = other->get_position() - horse->get_position();
                const float r2 = d.x * d.x + d.z * d.z;
                if (std::abs(d.y) < 3.0f && r2 < nearest_dist) {
                    nearest_dist = r2;
                    nearest = other.get();
                }
            }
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
        Horse_Context horse_context = context;
        Hostile_Mob* prey = nullptr;
        if (!horse->is_dying()) {
            float best = Config::horse_hunt_range;
            for (const auto& hostile : m_hostiles) {
                if (hostile->is_dying() || hostile->kind() != Hostile_Kind::Spider) continue;
                const glm::vec3 d = hostile->get_position() - horse->get_position();
                const float dist = glm::length(glm::vec2(d.x, d.z));
                if (dist <= best) {
                    best = dist;
                    prey = hostile.get();
                }
            }
        }
        if (prey) {
            horse_context.prey_valid = true;
            horse_context.prey_min = prey->get_hitbox_min();
            horse_context.prey_max = prey->get_hitbox_max();
        }
        horse->update(dt, chunks, horse_context, horse.get() == m_ridden_horse ? ride : no_input, &m_navigation);
        const Horse_Attack_Result hit = horse->consume_attack();
        if (hit.hit && prey && !prey->is_dying() && prey->take_damage(hit.damage, horse->get_position())) {
            m_hostile_respawn_cooldown[index_of(Hostile_Kind::Spider)] = Config::hostile_respawn_delay;
        }
    }

    if (m_ridden_horse) {
        if (m_ridden_horse->consume_throw_request()) {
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
    if (m_ridden_horse || !player.alive) return result;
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
    counts.passive = alive(m_pigs) + alive(m_cows) + alive(m_sheep) + alive(m_horses);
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
    return kind == Passive_Kind::Cow ? "Cow" : "Sheep";
}

const char* hostile_kind_name(Hostile_Kind kind) {
    switch (kind) {
        case Hostile_Kind::Zombie: return "Zombie";
        case Hostile_Kind::Skeleton: return "Skeleton";
        case Hostile_Kind::Spider: return "Spider";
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
            lines.emplace_back("Target: Knight "" + m_target_knight->name() + """);
            lines.push_back("HP: " + format_float("%.1f", m_target_knight->get_health()) + " / " + format_float("%.1f", Knight_Ai::MAX_HEALTH));
            lines.push_back("Phase: " + std::to_string(m_target_knight->get_phase()));
            lines.push_back(std::string("AI state: ") + knight_state_name(m_target_knight->get_state())
                            + "  Attack: " + knight_attack_name(m_target_knight->get_current_attack()));
            lines.push_back(std::string("Learned tactic: ") + knight_pattern_name(m_target_knight->get_learned_pattern())
                            + "  Confidence: " + format_float("%.0f", m_target_knight->get_learning_confidence() * 100.0f)
                            + "%  Evidence: " + format_float("%.1f", m_target_knight->get_pattern_evidence()));
            if (m_target_knight->is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Boss: {
            if (!m_target_boss) break;
            lines.push_back(std::string("Target: ") + boss_stats(m_target_boss->kind()).label);
            lines.push_back("HP: " + format_float("%.1f", m_target_boss->get_health()) + " / " + format_float("%.1f", boss_stats(m_target_boss->kind()).max_health));
            if (m_target_boss->is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::None:
            break;
    }
    return lines;
}

// --- Взаимодействие игрока (по кадрам) -------------------------------------------------------


float Mobs_Update::aim(const glm::vec3& eye, const glm::vec3& look_dir) {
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
        }
    };

    for (auto& pig : m_pigs) {
        if (pig->is_dying()) continue;
        const Mob_Hit_Result d = pig->raycast_body_part(eye, look_dir, Config::player_attack_reach);
        consider(d, Target_Kind::Pig, pig.get(), nullptr, nullptr, nullptr);
    }
    for (auto* list : {&m_cows, &m_sheep}) {
        for (auto& animal : *list) {
            if (animal->is_dying()) continue;
            const Mob_Hit_Result d = animal->raycast_body_part(eye, look_dir, Config::player_attack_reach);
            consider(d, Target_Kind::Passive, nullptr, animal.get(), nullptr, nullptr);
        }
    }
    // Лошадь, на которой сидим, не целим — хитбокс вокруг камеры мешал бы.
    for (auto& horse : m_horses) {
        if (horse->is_dying() || horse.get() == m_ridden_horse) continue;
        const Mob_Hit_Result d = horse->raycast_body_part(eye, look_dir, Config::player_attack_reach);
        consider(d, Target_Kind::Horse, nullptr, nullptr, horse.get(), nullptr);
    }
    for (auto& hostile : m_hostiles) {
        if (hostile->is_dying()) continue;
        const Mob_Hit_Result d = hostile->raycast_body_part(eye, look_dir, Config::player_attack_reach);
        consider(d, Target_Kind::Hostile, nullptr, nullptr, nullptr, hostile.get());
    }
    for (auto& boss : m_bosses) {
        if (boss->is_dying()) continue;
        const Mob_Hit_Result d = boss->raycast_body_part(eye, look_dir, Config::player_attack_reach);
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
        if (knight->is_dying()) continue;
        const Mob_Hit_Result d = knight->raycast_body_part(eye, look_dir, Config::player_attack_reach);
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
    return best;
}

Mob_Result Mobs_Update::interact(const Mob_Interact_Input& input, Dropped_Item_Manager& drops) {
    Mob_Result result;


    if (!input.block_targets_entity || m_target_kind == Target_Kind::None) return result;
    const bool survival = input.survival;

    // --- Кормление (ПКМ едой, которую животное ест) ----------------------------------------
    if (input.right_click) {
        // Shears work on grown, unsheared sheep, without dealing damage.
        if (m_target_passive && m_target_passive->kind() == Passive_Kind::Sheep &&
            input.held_block == Block_Types::Shears && m_target_passive->shear()) {
            static std::mt19937 wool_rng(std::random_device{}());
            const int amount = std::uniform_int_distribution<int>(1, 3)(wool_rng);
            drops.spawn_from_mob(m_target_passive->get_position(), Item_Stack{Block_Types::White_Wool, amount});
            result.damage_held_tool = survival;
            result.cancel_block_actions = true;
            if (input.chat) input.chat("Sheep sheared: +" + std::to_string(amount) + " white wool");
            return result;
        }
        bool fed = false;
        if (m_target_pig && Pig::accepts_food(input.held_block) && m_target_pig->breeding().can_be_fed()) {
            m_target_pig->breeding().start_love();
            fed = true;
        } else if (m_target_passive && m_target_passive->accepts_food(input.held_block) &&
            m_target_passive->breeding().can_be_fed()) {
            m_target_passive->breeding().start_love();
            fed = true;
        } else if (m_target_horse && Horse::accepts_food(input.held_block) && m_target_horse->feed(input.held_block)) {
            fed = true;
            if (input.chat) input.chat(std::string("Horse ate: ") + get_block_props(input.held_block).name);
        }

        if (fed) {
            result.consume_held_item = survival;
            result.cancel_block_actions = true;
        } else if (m_target_horse && !m_ridden_horse && !m_target_horse->is_baby()) {
            // Не еда — садимся верхом (жеребёнка оседлать нельзя).
            result = mount(*m_target_horse, input.player);
        }
    }

    // --- Удар (ЛКМ) -------------------------------------------------------------------------
    if (input.left_click && m_attack_cooldown == 0) {
        // Оружие/инструмент в руке задаёт свою перезарядку и свой коэффициент скорости; кулак — по Config.
        const Block_Properties* held_props = nullptr;
        if (survival && !input.held_stack.is_empty()) held_props = &get_block_props(input.held_stack.type);
        const bool armed = held_props && held_props->attack_damage > 0.0f;

        m_attack_cooldown = std::max(1u, Tick::cooldown_ticks((armed && held_props->attack_cooldown >= 0.0f)
            ? held_props->attack_cooldown : Config::player_attack_cooldown));
        result.exhaustion += Config::exhaustion_attack;

        // Урон: в Creative — с одного удара; в Survival — кулак или оружие/инструмент в руке.
        float damage = Config::player_fist_damage;
        if (armed) damage = std::max(damage, held_props->attack_damage) + 0.75f * input.held_stack.enchant_sharpness;
        // Скорость игрока добавляет урону сверх ходьбы; потолка нет. Коэффициент — у оружия.
        const float speed_scale = armed ? held_props->speed_damage_scale : 1.0f;
        const float over_walk = std::max(0.0f, input.player.horizontal_speed - Config::player_move_speed);
        damage *= 1.0f + over_walk * Config::melee_speed_bonus_per_speed * speed_scale;
        // Creative mode stays instant-kill; only survival damage is regional.
        damage *= mob_hit_zone_damage_multiplier(m_target_hit_zone);

        static std::mt19937 s_drop_rng(std::random_device{}());
        const auto roll = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(s_drop_rng); };

        // XP is awarded once per death, never on damage and never for /killall.
        auto reward_xp=[&](const glm::vec3& at, int low, int high) {
            if (survival) drops.spawn_experience(at, roll(low,high));
        };
        bool hit = false;
        float health_before = 0.0f;
        glm::vec3 attacked_position(0.0f);
        if (m_target_pig) {
            health_before = m_target_pig->get_health();
            attacked_position = m_target_pig->get_position();
            const float d = survival ? damage : Config::pig_max_health * 100.0f;
            hit = true;
            if (m_target_pig->take_damage(d, input.player.position)) {
                reward_xp(m_target_pig->get_position(),1,3);
                m_pig_respawn_cooldown = Config::pig_respawn_delay;
                if (survival) {
                    drops.spawn_from_mob(m_target_pig->get_position(),
                        Item_Stack{Block_Types::Raw_Porkchop, roll(Config::pig_drop_min, Config::pig_drop_max + input.held_stack.enchant_looting)});
                }
            }
        } else if (m_target_passive) {
            health_before = m_target_passive->get_health();
            attacked_position = m_target_passive->get_position();
            const Passive_Stats& st = m_target_passive->stats();
            const float d = survival ? damage : st.max_health * 100.0f;
            hit = true;
            if (m_target_passive->take_damage(d, input.player.position)) {
                reward_xp(m_target_passive->get_position(),1,3);
                m_passive_respawn_cooldown[index_of(m_target_passive->kind())] = st.respawn_delay;
                if (survival && st.drop_item != Block_Types::Air &&
                    (m_target_passive->kind() != Passive_Kind::Sheep || m_target_passive->has_wool())) {
                    drops.spawn_from_mob(m_target_passive->get_position(),
                        Item_Stack{st.drop_item, roll(st.drop_min, st.drop_max + input.held_stack.enchant_looting)});
                }
                if (survival && m_target_passive->kind() == Passive_Kind::Cow) {
                    drops.spawn_from_mob(m_target_passive->get_position(),
                        Item_Stack{Block_Types::Leather, roll(Config::cow_leather_min, Config::cow_leather_max)});
                }
            }
        } else if (m_target_horse) {
            health_before = m_target_horse->get_health();
            attacked_position = m_target_horse->get_position();
            const float d = survival ? damage : Config::horse_max_health * 100.0f;
            hit = true;
            if (m_target_horse->take_damage(d, input.player.position)) {
                reward_xp(m_target_horse->get_position(),1,3);
                m_horse_respawn_cooldown = Config::horse_respawn_delay;
                if (survival) {
                    drops.spawn_from_mob(m_target_horse->get_position(),
                        Item_Stack{Block_Types::Raw_Horse_Meat, roll(Config::horse_drop_min, Config::horse_drop_max + input.held_stack.enchant_looting)});
                    drops.spawn_from_mob(m_target_horse->get_position(),
                        Item_Stack{Block_Types::Leather, roll(Config::horse_leather_min, Config::horse_leather_max)});
                }
            }
        } else if (m_target_hostile) {
            health_before = m_target_hostile->get_health();
            attacked_position = m_target_hostile->get_position();
            const Hostile_Stats& st = m_target_hostile->stats();
            const float d = survival ? damage : st.max_health * 100.0f;
            hit = true;
            if (m_target_hostile->take_damage(d, input.player.position)) {
                reward_xp(m_target_hostile->get_position(),4,7);
                m_hostile_respawn_cooldown[index_of(m_target_hostile->kind())] = Config::hostile_respawn_delay;
            }
        } else if (m_target_boss) {
            health_before = m_target_boss->get_health();
            attacked_position = m_target_boss->get_position();
            // В креативе босс умирает от одного удара: иначе его нельзя проверить без выживания.
            const float d = survival ? damage : boss_stats(m_target_boss->kind()).max_health * 100.0f;
            hit = true;
            if (m_target_boss->take_damage(d, input.player.position, m_target_boss_part))
                reward_xp(m_target_boss->get_position(),30,50);
        } else if (m_target_knight) {
            health_before = m_target_knight->get_health();
            attacked_position = m_target_knight->get_position();
            const float d = survival ? damage : Knight_Ai::MAX_HEALTH * 100.0f;
            hit = true;
            if (m_target_knight->take_damage(d, input.player.position)) reward_xp(m_target_knight->get_position(),30,50);
            m_target_knight->observe_player_hit(input.player.position);
        }
        if (hit) {
            float health_after = health_before;
            bool killed = false;
            if (m_target_pig) { health_after = m_target_pig->get_health(); killed = m_target_pig->is_dying(); }
            else if (m_target_passive) { health_after = m_target_passive->get_health(); killed = m_target_passive->is_dying(); }
            else if (m_target_horse) { health_after = m_target_horse->get_health(); killed = m_target_horse->is_dying(); }
            else if (m_target_hostile) { health_after = m_target_hostile->get_health(); killed = m_target_hostile->is_dying(); }
            else if (m_target_boss) { health_after = m_target_boss->get_health(); killed = m_target_boss->is_dying(); }
            else if (m_target_knight) { health_after = m_target_knight->get_health(); killed = m_target_knight->is_dying(); }
            // Ignore swings blocked by temporary invulnerability.
            if (health_after < health_before) notify_peaceful_mobs(attacked_position, input.player.position, killed);
        }
        if (hit && survival) result.damage_held_tool = true;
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
        // Ищем реальную площадку рядом с игроком и оставляем рыцарю 4 блока высоты.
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
                const auto chunk = chunks.get_chunk_coords_for_world(bx, y, bz);
            const auto head_chunk = chunks.get_chunk_coords_for_world(bx, y + 2, bz);
            if (!chunks.is_chunk_loaded(chunk.x, chunk.y, chunk.z) ||
                !chunks.is_chunk_loaded(head_chunk.x, head_chunk.y, head_chunk.z)) continue;
            const Block_Types ground = chunks.get_block_world(bx, y, bz);
                if (!get_block_props(ground).is_solid) continue;

                bool clear_column = true;
                // Включаем небольшой запас над головой: BODY_HEIGHT рыцаря > 3 блока.
                for (int dy = 1; dy <= 4; ++dy) {
                    const Block_Properties& above = get_block_props(chunks.get_block_world(bx, y + dy, bz));
                    if (above.is_solid || above.state == Block_State::Liquid) {
                        clear_column = false;
                        break;
                    }
                }
                if (!clear_column) continue;

                // Проверяем четыре угла широкой коллизии, чтобы не заспавнить его
                // наполовину в стене/скале.
                const int offsets[4][2] = {
                    {-1, -1}, {-1, 1}, {1, -1}, {1, 1}
                };
                for (const auto& offset : offsets) {
                    for (int dy = 1; dy <= 4; ++dy) {
                        const Block_Properties& edge = get_block_props(chunks.get_block_world(
                            bx + offset[0], y + dy, bz + offset[1]));
                        if (edge.is_solid || edge.state == Block_State::Liquid) {
                            clear_column = false;
                            break;
                        }
                    }
                    if (!clear_column) break;
                }
                if (!clear_column) continue;

                const glm::vec3 candidate(x, static_cast<float>(y + 1), z);
                // /boss призывает рыцаря для немедленного боя: выбираем не только
                // свободную площадку, но и точку с чистой линией обзора к игроку.
                // Сам ИИ всё равно перепроверяет видимость каждый тик и каждый удар.
                const glm::vec3 knight_eye = candidate + glm::vec3(0.0f, 2.25f, 0.0f);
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
        LOG_INFO("Summoned Knight_Ai at (" + std::to_string(spawn.x) + ", " +
                 std::to_string(spawn.y) + ", " + std::to_string(spawn.z) + ")");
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

int Mobs_Update::kill_all() {
    int killed = 0;
    for (auto& boss : m_bosses) {
        if (boss->kill()) ++killed;
    }
    for (auto& knight : m_knights) {
        if (knight->kill()) ++killed;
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
    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep}) {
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
        m_hostile_respawn_cooldown = {Config::hostile_respawn_delay, Config::hostile_respawn_delay, Config::hostile_respawn_delay};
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
        case Block_Types::Sheep_Spawn_Egg: case Block_Types::Horse_Spawn_Egg:
        case Block_Types::Zombie_Spawn_Egg: case Block_Types::Skeleton_Spawn_Egg:
        case Block_Types::Spider_Spawn_Egg: case Block_Types::Stone_Colossus_Spawn_Egg:
        case Block_Types::Shadow_Stalker_Spawn_Egg: case Block_Types::Knight_Spawn_Egg:
        case Block_Types::Moon_Princess_Spawn_Egg: case Block_Types::Sun_Princess_Spawn_Egg:
            return true;
        default: return false;
    }
}

bool Mobs_Update::spawn_from_egg(Block_Types type, const glm::vec3& feet, Chunk_Manager& chunks) {
    static int egg_counter = 0;
    const std::string name = "Egg spawn #" + std::to_string(++egg_counter);
    if (type == Block_Types::Pig_Spawn_Egg) {
        auto mob = std::make_unique<Pig>(name, feet);
        if (!mob->load_model("assets/mobs/pig.glb")) return false;
        m_pigs.push_back(std::move(mob)); return true;
    }
    if (type == Block_Types::Cow_Spawn_Egg || type == Block_Types::Sheep_Spawn_Egg) {
        const Passive_Kind kind = type == Block_Types::Sheep_Spawn_Egg ? Passive_Kind::Sheep : Passive_Kind::Cow;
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

int Mobs_Update::splash_potion(const glm::vec3& center, float radius, const Potion_Info& potion) {
    int affected = 0;
    const auto splash = [&](auto& mobs) {
        for (auto& mob : mobs) {
            if (mob->is_dying()) continue;
            if (glm::distance(body_center(mob->get_position()), center) > radius) continue;
            mob->effects().apply(potion.effect, potion.duration, potion.amplifier);
            ++affected;
        }
    };
    splash(m_pigs);
    splash(m_cows);
    splash(m_sheep);
    splash(m_horses);
    splash(m_hostiles);
    for (auto& knight : m_knights) {
        if (knight->is_dying()) continue;
        const glm::vec3 center_of_body = knight->get_position() + glm::vec3(0.0f, 1.55f, 0.0f);
        if (glm::distance(center_of_body, center) > radius) continue;
        knight->apply_effect(potion.effect, potion.duration, potion.amplifier);
        ++affected;
    }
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
    if (near(m_pigs) || near(m_cows) || near(m_sheep) || near(m_horses) || near(m_hostiles)) return true;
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
    return affected;
}

// --- Спавн и размножение (внутренние) --------------------------------------------------------

void Mobs_Update::spawn_missing_pigs(const glm::vec3& player_position, Chunk_Manager& chunks) {
    static int s_pig_counter = 0; // для уникальных имён в логах ("Хрюша #3")
    static std::mt19937 s_rng(std::random_device{}());

    if (static_cast<int>(m_pigs.size()) >= Config::min_pig_count) return;
    if (m_pig_respawn_cooldown > 0.0f) return; // недавно кого-то убили — даём миру опустеть

    const int missing = Config::min_pig_count - static_cast<int>(m_pigs.size());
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

    const int missing = st.min_count - static_cast<int>(list.size());
    for (int i = 0; i < missing; ++i) {
        std::optional<glm::vec3> spawn_position;
        for (int attempt = 0; attempt < k_spawn_attempts && !spawn_position; ++attempt) {
            spawn_position = find_ground_spawn(player_position, std::min(16.0f, m_spawn_radius * 0.7f), m_spawn_radius,
                                               Spawn_Group::Animal, true, 1.0f, chunks, s_rng);
        }
        if (!spawn_position) break;
        if (!natural_spawn_allowed(st.label, *spawn_position)) break;

        static int s_counter[2] = {0, 0};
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
        if (hostile->kind() == kind) ++count;
    }
    const int target_count = !m_night ? st.min_count :
        (m_difficulty == 0 ? std::max(1, st.min_count / 2) : st.min_count * m_difficulty);
    if (count >= target_count) return;
    if (m_hostile_respawn_cooldown[index] > 0.0f) return;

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
    const uint8_t packed_light = chunks.get_packed_light_world(bx, feet_y, bz);
    const int block_light = packed_light & 0x0F;
    const int sky_light = packed_light >> 4;
    const int sky_part = static_cast<int>(std::lround(static_cast<float>(sky_light) * sky_brightness));
    const int light = std::max({block_light, sky_part, night_light_floor});
    if (light > Config::hostile_spawn_max_light) return;

    static int s_counter[3] = {0, 0, 0};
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

    if (static_cast<int>(m_horses.size()) >= Config::min_horse_count) return;
    if (m_horse_respawn_cooldown > 0.0f) return; // недавно кого-то убили — даём миру опустеть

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

void Mobs_Update::update_breeding() {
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
    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep}) {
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
        for (auto& baby : babies) m_cows.push_back(std::move(baby));
    }
    // --- Лошади (жеребёнок запоминает, чем кормили родителей) ---
    {
        std::vector<std::unique_ptr<Horse>> babies;
        for (auto [a, b] : find_breeding_pairs(m_horses)) {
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
        if(!hostile->is_dying()) positions.push_back(hostile->get_position());
    return positions;
}

bool Mobs_Update::damage_hostile_near(const glm::vec3& from,float radius,float damage) {
    Hostile_Mob* nearest=nullptr;
    float best=radius*radius;
    for(const auto& hostile:m_hostiles) {
        if(hostile->is_dying())continue;
        const glm::vec3 d=hostile->get_position()-from;
        const float distance2=glm::dot(d,d);
        if(distance2<best){best=distance2;nearest=hostile.get();}
    }
    if(!nearest)return false;
    nearest->take_damage(damage,from);
    return true;
}

void Mobs_Update::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient) const {
    for (const auto& boss : m_bosses) {
        boss->render(shader, view, projection, ambient);
    }
    for (const auto& knight : m_knights) {
        knight->render(shader, view, projection, ambient);
    }
    for (const auto& pig : m_pigs) {
        pig->render(shader, view, projection, ambient);
    }
    for (const auto& cow : m_cows) {
        cow->render(shader, view, projection, ambient);
    }
    for (const auto& sheep : m_sheep) {
        sheep->render(shader, view, projection, ambient);
    }
    for (const auto& horse : m_horses) {
        horse->render(shader, view, projection, ambient);
    }
    for (const auto& hostile : m_hostiles) {
        hostile->render(shader, view, projection, ambient);
    }
}

void Mobs_Update::damage_in_radius(const glm::vec3& center, float radius, float damage) {
    if (radius <= 0.0f || damage <= 0.0f) return;
    bool someone_hit = false;
    bool someone_killed = false;
    auto hit = [&](const glm::vec3& pos, auto& mob) {
        const float d = glm::distance(pos, center);
        if (d >= radius || mob->is_dying()) return;
        const float before = mob->get_health();
        mob->take_damage(damage * (1.0f - d / radius), center);
        if (mob->get_health() < before) {
            someone_hit = true;
            someone_killed |= mob->is_dying();
        }
    };
    for (auto& m : m_pigs) hit(m->get_position(), m);
    for (auto& m : m_cows) hit(m->get_position(), m);
    for (auto& m : m_sheep) hit(m->get_position(), m);
    for (auto& m : m_horses) hit(m->get_position(), m);
    for (auto& m : m_hostiles) hit(m->get_position(), m);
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
    for (auto* group : {&m_cows, &m_sheep})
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
    const auto guide = [](auto& group) {
        for (auto& mob : group) {
            if (mob->is_dying() || mob->is_panicking() || mob->breeding().in_love()) continue;
            const glm::vec3 me = mob->get_position();
            glm::vec3 center(0.0f);
            int nearby = 0;
            float closest = 1e10f;
            glm::vec3 closest_pos(0.0f);
            for (auto& other : group) {
                if (mob.get() == other.get() || other->is_dying()) continue;
                const glm::vec3 delta = other->get_position() - me;
                const float d2 = delta.x * delta.x + delta.z * delta.z;
                if (std::abs(delta.y) > 3.0f || d2 >= 100.0f) continue;
                center += other->get_position();
                ++nearby;
                if (d2 < closest) { closest = d2; closest_pos = other->get_position(); }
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
    guide(m_sheep);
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
            bar.state = "Shields: " + std::to_string(boss->active_parts()) + "/4";
        if (boss->kind() == Boss_Kind::Sun_Princess) {
            bar.state = boss->second_phase() ? "Phase II" :
                        "Hands: " + std::to_string(boss->active_parts()) + "/4";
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

void Mobs_Update::minimap_positions(std::vector<Minimap::Marker>& out) const {
    auto append=[&](const auto& mobs,uint32_t color,const char* name,Minimap::Kind kind){for(const auto& m:mobs)if(!m->is_dying()&&out.size()<4096)out.push_back({m->get_position(),color,name,kind});};
    using K=Minimap::Kind;append(m_pigs,0xffda45,"Pig",K::Passive);append(m_cows,0xffda45,"Cow",K::Passive);append(m_sheep,0xffda45,"Sheep",K::Passive);append(m_horses,0xffda45,"Horse",K::Passive);
    append(m_hostiles,0xff8b25,"Hostile",K::Hostile);append(m_bosses,0xf04cf0,"Boss",K::Boss);append(m_knights,0xf04cf0,"Knight",K::Boss);
}
