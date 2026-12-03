#ifndef OPTICRAFT_LOGIC_MANAGER_H
#define OPTICRAFT_LOGIC_MANAGER_H

// Медная логика движка (собственная реализация по правилам Java Edition).
//
// step() runs at 20 Hz (one game tick). The traditional copper interval
// is two game ticks. Repeater delay 2/4/6/8; observer delay and width 2;
// actuator delay 4. Independent implementation from behavioral descriptions.
// Strong/weak conductive power is separated; QC latches on sampled changes or explicit adjacent edit notifications.
// Due diode/meter events use captured priorities and insertion sequence.
// Snapshot persistence covers timers, sampled BUD state, motion reservations and the NC delivery journal.
// Exact neighbor order, zero-tick events and full dust topology remain open.

#include <array>
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <map>
#include <optional>
#include <set>
#include <vector>
#include <glm/glm.hpp>
#include "world/blocks/Block_Types.h"
#include "world/logic/Piston_Motion.h"

using Copper_Logic_Key = std::array<int, 3>;

class Logic_Manager {
public:
    using Block_Reader = std::function<Block_Types(int x, int y, int z)>;
    using Meta_Reader = std::function<uint8_t(int x, int y, int z)>;
    using Block_Writer = std::function<void(int x, int y, int z, Block_Types type, uint8_t meta)>;
    using Loaded_Check = std::function<bool(int x, int y, int z)>;

    struct Block_Edit { glm::ivec3 pos; Block_Types type; uint8_t meta; };
    // Доступ к миру. Передаётся извне: менеджер не знает про Chunk_Manager и проверяется без него.
    struct World_Access {
        Block_Reader type;
        Meta_Reader meta;
        Block_Writer write;
        Loaded_Check loaded;
        std::function<void(glm::ivec3)> ensure_hopper;
        std::function<std::optional<int>(glm::ivec3)> container_signal;
        std::function<void(const std::function<bool(glm::ivec3)>&)> update_hoppers;
        std::function<void(glm::ivec3,Block_Types,uint8_t)> fire_actuator;
        std::function<int(glm::ivec3,bool)> daylight_signal;
        std::function<void(const std::vector<Block_Edit>&)> write_batch;
        // Optional conservative player displacement, checked against the complete edit plan.
        std::function<bool(const std::vector<Block_Edit>&,glm::ivec3)> piston_clearance;
        // Stage body displacement against the complete final edit plan. The
        // returned commit runs after the block writes, never on a rejected move.
        std::function<bool(const std::vector<Block_Edit>&,const std::vector<Piston_Entities::Moving_Cell>&,
                           glm::ivec3,std::function<void()>&)> piston_entities;
        // Called exactly once for each destroyed component after the batch commits.
        std::function<void(const Block_Edit&)> piston_drop;
    };

    static constexpr float k_copper_logic_tick_seconds = 0.05f;
    static constexpr int k_button_ticks = 20;       // Каменная кнопка: 20 игровых тиков
    static constexpr int k_wood_button_ticks = 30;  // Деревянная кнопка: 30 игровых тиков
    static constexpr int k_clamp_delay_ticks = 2;

    // --- Классификация блоков ---
    static bool is_wire(Block_Types type);
    static bool is_interactable(Block_Types type); // lever, button and repeater; NOT observer/piston
    // Любой элемент медной логики (провод, рычаг, кнопка, зажиматель, повторитель, и их состояния).
    static bool is_node(Block_Types type);
    // Крепятся к грани блока-опоры (рычаг, кнопка, зажиматель). Грань — в метаданных (0..5).
    static bool is_attached(Block_Types type);
    // Опора: твёрдый блок, который не является элементом логики.
    static bool is_support(Block_Types type);
    // Предмет, который выпадает при поломке: Lever_On → Lever, Repeater_On → Repeater, и т.д.
    static Block_Types item_of(Block_Types type);
    // Блок-опора узла (для провода и повторителя — блок снизу, для прикреплённых — по грани).
    static glm::ivec3 support_of(glm::ivec3 pos, Block_Types type, uint8_t meta);

    // --- Установка ---
    // Можно ли поставить тип в place, прикрепив к clicked (блок, на грань которого ставят).
    // repeater_facing — направление выхода повторителя (Block_Meta::facing_*). out_meta — метаданные.
    static bool placement(Block_Types type, const World_Access& world, glm::ivec3 place,
                          glm::ivec3 clicked, uint8_t repeater_facing, uint8_t& out_meta);

    // Есть ли у узла опора (для проверки после ломания).
    static bool has_support_for(const World_Access& world, glm::ivec3 pos, Block_Types type, uint8_t meta);

    // --- Ломание опоры ---
    // Узлы рядом с клеткой pos, которые остались без опоры после того, как pos сломали.
    // Их нужно сломать и выбросить предмет (item_of). Сам pos уже должен быть воздухом.
    static std::vector<glm::ivec3> nodes_without_support(const World_Access& world, glm::ivec3 pos);

    // --- Действия игрока ---
    // ПКМ по рычагу (переключает), кнопке (нажимает), повторителю (меняет задержку).
    // true — узел обработан, и ставить блок по ПКМ не нужно.
    bool interact(const World_Access& world, glm::ivec3 pos);

    // --- Симуляция ---
    // Запомнить узел для симуляции (ставится при установке и при обнаружении в мире).
    void track(glm::ivec3 pos);
    // Найти узлы в кубе вокруг center (радиус radius) и запомнить их. Дорого: вызывать раз в секунду.
    void discover(const World_Access& world, glm::ivec3 center, int radius);
    void discover_slice(const World_Access& world, glm::ivec3 center, int radius, int first_y, int last_y);
    // Накопить время и выполнить нужное число медно-тиков.
    void update(const World_Access& world, float dt);
    // Один игровой тик (вызывается из update; открыто для тестов).
    void step(const World_Access& world);

    // Снимок после завершённого игрового тика; блоки чанков сохраняются отдельно.
    void save(std::ostream& out) const;
    // Transactional parser: malformed or truncated snapshots leave this instance unchanged.
    bool load(std::istream& in);

    size_t tracked_count() const { return m_nodes.size(); }
    // Transitional motion window: world occupancy is already committed, but
    // other pistons may not capture a cell until the two-tick window ends.
    // Source descriptors are retained for a future interpolated render path.
    static constexpr int k_piston_motion_ticks = 2;
    struct Piston_Motion_State {
        glm::ivec3 direction;
        bool extending;
        int remaining;
        std::vector<Block_Edit> sources;
        std::vector<Copper_Logic_Key> reserved;
        float progress() const { return 1.f-float(remaining)/k_piston_motion_ticks; }
    };
    const Piston_Motion_State* piston_motion(glm::ivec3 base) const;
    size_t moving_piston_count() const { return m_piston_motions.size(); }
    // Электрическое состояние перемещаемого блока отделено от блока,
    // уже записанного в конечную клетку. В течение движения такой блок
    // не выдаёт питание и не исполняет логику установленного устройства.
    struct Moving_Piston_Block {
        glm::ivec3 base;
        glm::ivec3 source;
        glm::ivec3 destination;
        Block_Types type;
        uint8_t meta;
        float progress;
    };
    bool is_moving_piston_block(glm::ivec3 pos) const;
    // Запрос для визуализации и диагностики; не используется в горячем обходе сети.
    std::optional<Moving_Piston_Block> moving_piston_block(glm::ivec3 pos) const;
    // Read the last completed solve; no world access, mesh work or simulation.
    // Missing entry means not yet evaluated, not a measured zero.
    std::optional<int> wire_signal(glm::ivec3 pos) const;
    struct Powered_Wire { glm::ivec3 pos; int level; };
    // Visual-only query: nearest powered wires, never reads world data.
    std::vector<Powered_Wire> nearby_powered_wires(glm::ivec3 center,int radius,size_t budget) const;
    // Явное уведомление о правке, даже если её отменили до следующего шага.
    // Журнал сохраняет повторные NC, а индекс пробуждений — порядок первого NC.
    // Это ещё не полный рекурсивный исполнитель PP/NC.
    void notify_block_changed(glm::ivec3 pos);
    // Снимок источника фиксируется во время правки блока, а не при следующем тике.
    // Это позволяет сохранить короткий входной фронт повторителя даже после
    // обратного изменения источника до исполнения очереди.
    void notify_block_changed(glm::ivec3 pos, Block_Types source_type, uint8_t source_meta);
    // Number of ordered NC deliveries awaiting consumption. Repeated deliveries
    // are retained, unlike the coalesced mechanism wake-up index.
    size_t pending_neighbor_deliveries() const { return m_neighbor_deliveries.size(); }

    // Клетки, которые менеджер изменил с прошлого вызова (для обновления мешей). Забирает Game.
    std::vector<glm::ivec3> take_changed();
    // Динамит, по соседству с которым появился сигнал (взрыв делает Game). Забирает Game.
    std::vector<glm::ivec3> take_triggered();

private:
    // Передаёт соседям уведомление об изменении уровня провода даже без замены блока.
    // Маска задаёт выходы провода в порядке W, E, D, U, N, S.
    void notify_change_internal(glm::ivec3 pos, Block_Types type, uint8_t meta,
                                int wire_level, uint8_t wire_connections);
    // Единственная точка записи в мир: запоминает изменённые клетки.
    void write_block(const World_Access& world, glm::ivec3 pos, Block_Types type, uint8_t meta);

    std::vector<glm::ivec3> m_changed;
    std::vector<glm::ivec3> m_triggered;
    std::set<Copper_Logic_Key> m_nodes;
    // Derived resident diode index. Allows direct NC to preserve scheduling
    // order without subscribing every wire/source to neighbor notifications.
    // Rebuilt from block types on step(), never serialized.
    std::set<Copper_Logic_Key> m_diode_nodes;
    struct Pending {
        int remaining = 0;
        Block_Types target = Block_Types::Air;
        int priority = 0;
        uint64_t sequence = 0;
    };
    std::map<Copper_Logic_Key, Pending> m_pending;   // отложенные переключения зажимателя и повторителя
    struct Button_Pulse {
        int remaining = 0;
        uint64_t sequence = 0;  // Порядок постановки запланированного тика
    };
    std::map<Copper_Logic_Key, Button_Pulse> m_pulses;  // Таймеры нажатых кнопок
    struct Observer_Snapshot { Copper_Logic_Key watched; uint32_t value; };
    std::map<Copper_Logic_Key, Observer_Snapshot> m_observed_state;
    std::set<Copper_Logic_Key> m_observer_wakes; // explicit edits to watched face only
    struct Observer_Pulse {
        int remaining = 0;
        uint64_t sequence = 0; // Порядок назначения следующего переключения
    };
    std::map<Copper_Logic_Key, Observer_Pulse> m_observer_pulse; // Два тика до фронта или спада
    std::set<Copper_Logic_Key> m_powered_doors;       // only copper_logic-controlled doors, keyed by bottom half

    bool piston_set(const World_Access& world, glm::ivec3 pos, Block_Types type, uint8_t meta,
                    bool extend, bool& busy, bool drop_load = false);
    // Only extensions with a real load completing in the current tick qualify.
    std::set<Copper_Logic_Key> advance_piston_motions(const World_Access& world);
    std::set<Copper_Logic_Key> m_short_retractions;
    std::map<Copper_Logic_Key,Piston_Motion_State> m_piston_motions;
    std::set<Copper_Logic_Key> m_piston_reserved;
    // Производный индекс конечных клеток реального груза (без головки и основания).
    // В файл не записывается: восстанавливается по P-записям.
    std::set<Copper_Logic_Key> m_piston_moving_destinations;
    // Наблюдатели, завершившие перемещение на данном игровом тике.
    std::set<Copper_Logic_Key> m_just_landed_observers;
    std::set<Copper_Logic_Key> m_restored_motions; // wait for streamed final cells before resuming
    struct Actuator_Pending { Block_Types type; int remaining; };
    std::map<Copper_Logic_Key,Actuator_Pending> m_actuators;
    std::map<Copper_Logic_Key,Pending> m_meter_pending;
    uint64_t m_event_sequence = 0;
    struct Mechanism_Snapshot {
        Block_Types type = Block_Types::Air;
        uint8_t facing = 0;
        int direct = 0;
        std::array<uint64_t,6> neighbors{};
        bool operator==(const Mechanism_Snapshot&) const = default;
    };
    std::map<Copper_Logic_Key,Mechanism_Snapshot> m_mechanism_snapshots;
    std::set<Copper_Logic_Key> m_neighbor_wakes;
    // Coalesced first NC wake (fast scheduling index); duplicates live in the delivery journal.
    // Uses the same monotonically increasing sequence as scheduled diode events.
    std::map<Copper_Logic_Key,uint64_t> m_neighbor_wake_order;
    struct Neighbor_Delivery {
        Copper_Logic_Key source;
        Copper_Logic_Key target;
        uint64_t sequence;
        // -1 означает отсутствие снимка (старый формат или проводник).
        int8_t direct_sample = -1;
    };
    std::vector<Neighbor_Delivery> m_neighbor_deliveries;
    // Во время собственной записи мира Chunk_Manager вызывает тот же слушатель.
    // Подавляем только повторный вызов, но не ручное уведомление после записи.
    bool m_internal_world_write = false;
    // Записи недавних выключений факела и момент завершения выгорания.
    // Отсутствие записи означает обычный непрерывный сигнал без лишних расходов.
    std::map<Copper_Logic_Key,std::vector<uint64_t>> m_torch_off_history;
    std::map<Copper_Logic_Key,uint64_t> m_torch_burn_until;
    uint64_t m_logic_tick = 0;
    std::map<Copper_Logic_Key,int> m_wire_power;
    std::set<Copper_Logic_Key> m_retry_pistons;
    std::set<Copper_Logic_Key> m_relocated;
    std::vector<glm::ivec3> m_retrack;
    unsigned m_daylight_phase=0;
    float m_accumulator = 0.0f;
};

// Доступ к миру через Chunk_Manager (для игры). Тесты задают World_Access сами.
class Chunk_Manager;
Logic_Manager::World_Access make_chunk_world(Chunk_Manager& chunks);

#endif //OPTICRAFT_LOGIC_MANAGER_H
