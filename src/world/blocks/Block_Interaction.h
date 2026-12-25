#ifndef OPTICRAFT_BLOCK_INTERACTION_H
#define OPTICRAFT_BLOCK_INTERACTION_H

#include <glm/glm.hpp>
#include <optional>
#include <functional>
#include <utility>
#include <vector>
#include "physics/Raycast.h"
#include "world/blocks/Broken_Block_Effects.h"
#include "world/blocks/Coffer_Gas.h"
#include "world/blocks/Block_Types.h"
#include "entities/player/Inventory.h" // Item_Stack

class Chunk_Manager;
class Logic_Manager;
class Input_Manager;
class Renderer;
class Player;
class Crop_Manager;
class Sapling_Manager;
class Dropped_Item_Manager;
class Tnt_Queue;
class Falling_Blocks;

// Совместимый хук после изменения блока: перестройку уже назначает Chunk_Manager.
// Не сбрасывать GPU cache при редактировании: активное COW-поколение должно оставаться видимым.
void invalidate_block_mesh(int wx, int wy, int wz, Chunk_Manager& chunk_manager, Renderer& renderer);

// Сломанный блок: первичный дроп уже опубликован; Game обрабатывает вторичные события.
// Содержимое контейнера снимается ДО удаления блока — потом Block_Entity уже стёрт.
struct Broken_Block_Event {
    glm::ivec3 position{0};
    Block_Types type = Block_Types::Air;
    std::vector<Item_Stack> container_contents;
    // false — инструмент не подходит для этого блока (руда без нужной кирки): дропа нет.
    bool harvested = true;
    int fortune_level = 0;
    // Creative тоже отправляет событие, чтобы очистить служебное состояние растений/логики,
    // но не создаёт предметы и не выбрасывает содержимое контейнеров.
    bool allow_drops = true;
    bool play_sound = true; // companion removal is part of the same mining action
    uint8_t effects_cursor = 0; // retained until mandatory secondary effects finish
    uint8_t previous_meta = 0;
    bool disarmed_tension = false;
    bool release_stone_borer = false; // one committed ordinary Survival break
};

struct Block_Sound_Event { glm::ivec3 position; Block_Types type; bool toggle=false; bool placed=false; };

class Block_Interaction {
public:
    Block_Interaction();

    // entity_hit_distance — расстояние до ближайшего моба на луче взгляда (<0 — моба нет).
    // Если моб ближе блока, он «перехватывает» взгляд: блок не ломается, не подсвечивается
    // и ничего на него не ставится (атакой занимается Game).
    void update(float delta_time,
                const glm::vec3& eye_position,
                const glm::vec3& look_direction,
                const Input_Manager& input,
                Player& player,
                Chunk_Manager& chunk_manager,
                Renderer& renderer,
                Inventory& inventory,
                Dropped_Item_Manager& items,
                float entity_hit_distance = -1.0f,
                const std::function<std::optional<bool>(glm::ivec3)>& assemble_golem={},
                bool* unused_secondary_click=nullptr,Logic_Manager* logic=nullptr);

    const Raycast_Hit& get_current_hit() const { return m_current_hit; }
    bool has_target() const { return m_current_hit.hit; }
    bool is_entity_targeted() const { return m_entity_targeted; }
    void set_place_block(Block_Types type) { m_place_block = type; }

    // Время добычи блока голыми руками в Survival, секунды (0 — мгновенно). Берётся из поля
    // break_time блока в blocks.json, а если его нет — hardness * Config::survival_break_seconds_per_hardness.
    // held — предмет в руке: подходящий инструмент ускоряет добычу в tool_speed раз.
    static float get_survival_break_time(Block_Types block, const Item_Stack& held = Item_Stack{});
    // Даст ли блок дроп, если ломать его этим предметом (руды требуют кирку нужного уровня).
    static bool can_harvest(Block_Types block, const Item_Stack& held);

    // Менеджер посевов (посадка по ПКМ семенами/морковью на грядку). nullptr — посадка выключена.
    void set_crop_manager(Crop_Manager* crops) { m_crop_manager = crops; }
    void set_sapling_manager(Sapling_Manager* saplings) { m_sapling_manager = saplings; }

    // Прогресс добычи текущего блока 0..1 (0 — не копаем) — для полоски под прицелом.
    float get_break_progress() const { return m_break_progress; }
    // Прогресс поедания 0..1 (0 — не едим).
    float get_eat_progress() const { return m_eat_progress; }
    bool take_food_consumed() noexcept {return std::exchange(m_food_consumed,false);}

    // ПКМ по блоку-контейнеру (сундук/верстак/печь — см. Block_Entity.h) не ставит
    // блок на его грань, а запрашивает открытие экрана контейнера — см. update().
    // Забирается вызывающим кодом (Game) не чаще раза за клик: consume() очищает
    // запрос, поэтому повторный кадр без нового клика уже ничего не вернёт.
    bool has_container_open_request() const { return m_container_open_request.has_value(); }
    glm::ivec3 consume_container_open_request() {
        const glm::ivec3 pos = *m_container_open_request;
        m_container_open_request.reset();
        return pos;
    }

    // Медная логика: ПКМ по рычагу/кнопке/повторителю и только что поставленный узел.
    // Sleeping is handled by Game: it owns the clock, dimension and player spawn.
    std::optional<glm::ivec3> take_bed_sleep_request() {
        auto result=m_bed_sleep_request;
        m_bed_sleep_request.reset();
        return result;
    }

    std::optional<glm::ivec3> take_copper_logic_interact() {
        auto r = m_copper_logic_interact;
        m_copper_logic_interact.reset();
        return r;
    }
    std::optional<glm::ivec3> take_copper_logic_placed() {
        auto r = m_copper_logic_placed;
        m_copper_logic_placed.reset();
        return r;
    }

    // Взрыв в центре center радиусом radius: лучи от центра расходуют «энергию» на
    // blast_resistance блоков (как в Minecraft). Ломает пробитые блоки, кроме unbreakable.
    // False: no primary blast writes or drops; the charge can retry.
    bool explode(const glm::ivec3& center, float radius, Chunk_Manager& chunk_manager,
                 Dropped_Item_Manager& items, Tnt_Queue& tnt, Falling_Blocks& falling,
                 uint64_t tick,bool consume_source_bed=false);

    // Primary edits are already committed. Never remove a notification before
    // its mandatory secondary effects have been acknowledged.
    template<class Apply>
    bool resume_broken_blocks(Apply&& apply) noexcept {
        return Broken_Block_Effects::drain(m_broken_blocks,apply);
    }

    // Сбросить накопленное (смена режима, пауза, открытие экрана): иначе полоска добычи/еды
    // «зависла» бы на прежнем значении.
    std::optional<Block_Sound_Event> take_sound_event() { auto e=m_sound_event; m_sound_event.reset(); return e; }
    void cancel_actions();
    void tick_coffer_gas(float dt) noexcept {m_coffer_vents.tick(dt);}
    std::optional<Coffer_Gas::Vent> take_coffer_vent() noexcept {return std::exchange(m_coffer_vent,std::nullopt);}
    const auto& coffer_vents()const noexcept{return m_coffer_vents;}
    void clear_coffer_gas() noexcept {m_coffer_vent.reset();m_coffer_vents={};}

private:
    std::optional<Block_Sound_Event> m_sound_event;
    std::optional<Coffer_Gas::Vent> m_coffer_vent;
    Coffer_Gas::Vents m_coffer_vents;
    Raycast_Hit m_current_hit;
    float m_action_cooldown = 0.0f;
    static constexpr float k_action_delay = 0.15f;
    // После поломки блока в Survival — пауза до начала добычи следующего (как в Minecraft, 5 тиков).
    static constexpr float k_break_cooldown = 0.25f;
    static constexpr float k_max_reach = 6.0f;

    Block_Types m_place_block = Block_Types::Stone;
    Crop_Manager* m_crop_manager = nullptr;
    Sapling_Manager* m_sapling_manager = nullptr;
    std::optional<glm::ivec3> m_container_open_request;
    std::optional<glm::ivec3> m_bed_sleep_request;
    std::optional<glm::ivec3> m_copper_logic_interact;
    std::optional<glm::ivec3> m_copper_logic_placed;

    // Добыча в Survival
    bool m_is_mining = false;
    glm::ivec3 m_mining_pos{0};
    Block_Types m_mining_type = Block_Types::Air;
    Item_Stack m_mining_held{};
    float m_mining_time = 0.0f;
    float m_mining_elapsed = 0.0f;
    float m_break_progress = 0.0f;
    bool m_entity_targeted = false;

    // Еда
    bool m_food_consumed=false;
    float m_eat_timer = 0.0f;
    float m_eat_progress = 0.0f;
    Block_Types m_eating_type = Block_Types::Air;
    int m_eating_slot = -1;

    std::vector<Broken_Block_Event> m_broken_blocks;
};

#endif
