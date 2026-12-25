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
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <vector>
#include <glm/glm.hpp>
#include "world/blocks/Block_Types.h"
#include "world/logic/Piston_Motion.h"
#include "world/logic/Pressure_Plate.h"
#include "world/logic/Copper_Resident_Node_Index.h"

using Copper_Logic_Key = std::array<int, 3>;

class Chunk_Manager;

class Logic_Manager {
public:
    using Block_Reader = std::function<Block_Types(int x, int y, int z)>;
    using Meta_Reader = std::function<uint8_t(int x, int y, int z)>;
    using Block_Writer = std::function<void(int x, int y, int z, Block_Types type, uint8_t meta)>;
    using Loaded_Check = std::function<bool(int x, int y, int z)>;

    struct Actuator_Result {
        bool finished;
        std::optional<glm::ivec3> container, paired_container;
        Actuator_Result(bool done):finished(done){}
    };

    struct Block_Edit { glm::ivec3 pos; Block_Types type; uint8_t meta; };
    // Доступ к миру. Передаётся извне: менеджер не знает про Chunk_Manager и проверяется без него.
    struct World_Access {
        Block_Reader type;
        Meta_Reader meta;
        Block_Writer write;
        Loaded_Check loaded;
        std::function<void(glm::ivec3)> ensure_hopper;
        std::function<std::optional<int>(glm::ivec3)> container_signal;
        std::function<void(const std::function<bool(glm::ivec3)>&,
                           const std::function<void(glm::ivec3)>&)> update_hoppers;
        // True: pulse finished (including a normal empty/full/blocked outcome).
        // False: temporary failure, no item consumed; retry on a resident tick.
        std::function<Actuator_Result(glm::ivec3,Block_Types,uint8_t)> fire_actuator;
        std::function<int(glm::ivec3,bool)> daylight_signal;
        std::function<bool(glm::ivec3)> button_has_arrow;
        std::function<void(glm::ivec3,unsigned)> play_resonator;
        // True only after all primary edits committed. False leaves primary edits unchanged.
        // The writer must not emit NC for these edits; unrelated pending NC may be delivered.
        std::function<bool(const std::vector<Block_Edit>&)> write_batch;
        // Optional conservative player displacement, checked against the complete edit plan.
        std::function<bool(const std::vector<Block_Edit>&,glm::ivec3)> piston_clearance;
        // Stage body displacement against the complete final edit plan. The
        // returned commit runs after the block writes, never on a rejected move.
        std::function<bool(const std::vector<Block_Edit>&,const std::vector<Piston_Entities::Moving_Cell>&,
                           glm::ivec3,bool,std::function<void()>&)> piston_entities;
        // Called exactly once for each destroyed component after the batch commits.
        std::function<void(const Block_Edit&)> piston_drop;
        // Optional fast path: enumerate currently resident chunk coordinates.
        // When absent, the original full scan is retained (unit-test worlds).
        std::function<void(const std::function<void(glm::ivec3)>&)> for_each_loaded_chunk;
        // Atomic furniture edit. False means neither cell was changed.
        // On success the world owns the ordered/recoverable change notifications,
        // including when its secondary-effect journal must finish later.
        std::function<bool(glm::ivec3,glm::ivec3,Block_Types,uint8_t,uint8_t)> write_pair;
        // Prepare drops and reserve their storage BEFORE staging entity pointers.
        // Commit must not allocate or throw; no callback is retained across ticks.
        std::function<bool(const std::vector<Block_Edit>&,std::function<void()>&)> prepare_piston_drops;
        // Read the visible frame on the far face of a full support.
        std::function<std::optional<int>(glm::ivec3,glm::ivec3)> item_frame_signal;
        // A present cart has an analog cargo value 0..15; nullopt is no cart.
        std::function<std::optional<int>(glm::ivec3)> detector_cart_signal;
        std::function<void(std::span<const Pressure_Plate::Probe>,std::span<uint8_t>)> pressure_signals;
        // Необязательная опора для повторного использования решения проводов.
        // 0 у версии клетки чанка означает, что чанк не опубликован.
        const void* wire_world_scope=nullptr;
        std::function<uint64_t()> wire_resident_version;
        std::function<uint64_t(glm::ivec3)> wire_chunk_version;
        // Быстрое чтение с тем же результатом, что loaded ? value : air/0.
        // Не подставляет данные генератора для невидимых чанков.
        Block_Reader resident_type;
        Meta_Reader resident_meta;
        // Stage carts for relocation; set the out flag only if a rider is staged with
        // its cart and must not receive a second, independent piston shove.
        std::function<bool(const std::vector<Block_Edit>&,std::span<const glm::ivec3>,
                           glm::ivec3,bool&,std::function<void()>&)> piston_rail_carts;
        std::function<void(glm::ivec3)> observe_cauldron;
        // At the point of delivery, all neighboring columns must be resident.
        // A headless simulation may supply its own residency policy.
        std::function<bool(glm::ivec3)> echo_delivery_ready;
    };

    // Owner Input scope: command or player edit happens before the next
    // logical world clock tick. Do not use for other simulation callbacks.
    class Input_Edit_Scope {
        bool& flag; const bool previous;
        explicit Input_Edit_Scope(bool& f,bool before_tick=true):flag(f),previous(f){flag=before_tick;}
        friend class Logic_Manager;
    public:
        ~Input_Edit_Scope(){flag=previous;}
        Input_Edit_Scope(const Input_Edit_Scope&)=delete;
        Input_Edit_Scope& operator=(const Input_Edit_Scope&)=delete;
        Input_Edit_Scope(Input_Edit_Scope&&)=delete;
    };
    [[nodiscard]] Input_Edit_Scope input_edit_scope(){return Input_Edit_Scope(m_owner_input_edit);}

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
    std::optional<glm::ivec3> redirect_lightning(const World_Access& world,glm::ivec3 impact,
        const std::function<bool(glm::ivec3)>& open_sky);
    bool hit_signal_target(const World_Access& world,glm::ivec3 pos,uint8_t strength,bool arrow);
    void notify_impact_vibration(const World_Access& world,glm::vec3 origin);
    void notify_step_vibration(const World_Access& world,glm::vec3 feet);
    void notify_landing_vibration(const World_Access& world,glm::vec3 feet);
    void notify_blast_vibration(const World_Access& world,glm::ivec3 pos);
    void notify_gate_vibration(const World_Access& world,glm::ivec3 pos,bool opened);
    void notify_block_vibration(const World_Access& world,glm::ivec3 pos,Block_Types material,bool placed);
    bool has_echo_sensors() const { return m_echo_index.indexed_chunk_count()!=0; }

    // --- Симуляция ---
    // Запомнить узел для симуляции (ставится при установке и при обнаружении в мире).
    void track(glm::ivec3 pos);
    // Confirmed successful player inventory/block commit, not a raw edit.
    void track_player_placement(const World_Access& world,glm::ivec3 pos);
    // Exact physical block write inside the successful item transaction.
    bool apply_player_repeater_edit(const World_Access& world,glm::ivec3 pos,uint8_t meta,
                                    const std::function<bool()>& commit);
    // Найти узлы в кубе вокруг center (радиус radius) и запомнить их. Дорого: вызывать раз в секунду.
    // The chunk owner supplies authoritative cells before resident publication.
    // Registers only positions; no gameplay action is performed until step().
    static bool arrival_candidate(Block_Types type);
    void discover_resident_block(glm::ivec3 p,Block_Types type,uint8_t meta);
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
    // Считывание при доставке NC: нужна только часть type/meta/loaded.
    using Previous_Block=std::pair<Block_Types,uint8_t>;
    void notify_block_changed(glm::ivec3 pos, Block_Types type, uint8_t meta, const World_Access& at_edit,
                              std::optional<Previous_Block> previous={});
    void notify_block_changed(glm::ivec3 pos, Block_Types type, uint8_t meta, Chunk_Manager& chunks,
                              std::optional<Previous_Block> previous={});
    // Command writes use normal world callbacks. Additional command timing
    // is published only after the world actually accepts the write.
    // A server tick-function edit occurs after clock advance, unlike a
    // player's Input phase. Replay both explicitly rather than shifting observations.
    enum class Command_Edit_Phase {Owner_Input,Tick_Function};
    bool apply_command_edit(const World_Access& world,glm::ivec3 pos,Block_Types type,
                            const std::function<bool()>& commit,Command_Edit_Phase phase=Command_Edit_Phase::Owner_Input);
    // In-tick owner, before this tick's diode processing.
    void notify_chest_signal(const World_Access& world,glm::ivec3 chest);
    // Committed UI inventory edit between completed simulation ticks.
    void notify_chest_signal_between_ticks(const World_Access& world,glm::ivec3 chest);
    // Снимок нити, удалённой обычным способом; ножницы этот фронт не создают.
    void notify_tripwire_cut(const World_Access& world,glm::ivec3 cut,uint8_t previous_meta);
    struct Signal_Chest_View {
        std::span<const glm::ivec3> cells;
        uint8_t strength=0;
    };
    void open_signal_chest(const World_Access& world,std::optional<glm::ivec3> pos,
                           std::optional<glm::ivec3> partner={},unsigned viewers=1);
    // Drain committed piston notifications before a world checkpoint.
    bool flush_piston_effects() noexcept;
    // Number of ordered NC deliveries awaiting consumption. Repeated deliveries
    // are retained, unlike the coalesced mechanism wake-up index.
    size_t pending_neighbor_deliveries() const { return m_neighbor_deliveries.size()-m_neighbor_delivery_tombstones; }
    // Runtime diagnostics: transient NC compaction and wire-solver costs.
    size_t physical_neighbor_deliveries() const { return m_neighbor_deliveries.size(); }
    size_t nc_compaction_scanned_last_step() const { return m_nc_compaction_scanned_last_step; }
    size_t nc_cleanup_scanned_last_step() const { return m_nc_cleanup_scanned_last_step; }
    size_t wire_solves_last_step() const { return m_wire_solves_last_step; }

    // Клетки, которые менеджер изменил с прошлого вызова (для обновления мешей). Забирает Game.
    std::vector<glm::ivec3> take_changed();
    // Динамит, по соседству с которым появился сигнал (взрыв делает Game). Забирает Game.
    std::vector<glm::ivec3> take_triggered();

private:
    using Input_At_Edit = std::function<bool(glm::ivec3,Block_Types,glm::ivec3,int&)>;
    bool m_owner_input_edit=false; // transient owner phase, not serialized
    std::optional<Copper_Logic_Key> m_command_edit_target; // actual setblock commit only
    std::optional<Copper_Logic_Key> m_player_repeater_edit_target; // scoped verified front-dot placement only
    bool eligible_player_repeater_input(const World_Access& world,glm::ivec3 pos,uint8_t meta) const;
    std::optional<Copper_Logic_Key> m_cosmetic_wire_receiver; // exact bookkeeping callback only
    void admit_native_repeater_placement(const World_Access& world,glm::ivec3 pos,Block_Types type,
                                         std::optional<Previous_Block> previous);
    void admit_repeater_installation(const World_Access& world,glm::ivec3 pos,Block_Types type);
    void schedule_owner_direct_repeater(const World_Access& world,glm::ivec3 pos,Block_Types type,uint8_t meta,
                                        std::optional<Previous_Block> previous);
    void normalize_wire_dot_on_edit(const World_Access& world,glm::ivec3 pos,Block_Types type,
                                     uint8_t meta,std::optional<Previous_Block> previous);
    void notify_edited_block(glm::ivec3 pos, Block_Types type, uint8_t meta,
                             const Input_At_Edit& qc, bool known_type=true,
                             const World_Access* edit_world=nullptr);
    bool capture_mechanism_input(const World_Access& world, glm::ivec3 target, Block_Types expected, glm::ivec3 source, int& sample) const;
    // Complete bounded settled floor-wire components on proven owner edits.
    void refresh_owner_wire_component(const World_Access& world,glm::ivec3 source,Previous_Block before);
    bool near_cached_wire(glm::ivec3 source) const;
    template<class Sample> void deliver_wire_level_change(glm::ivec3 p,uint8_t meta,uint8_t level,
                                                          uint8_t connections,const Sample& sample);
    void capture_source_wire_edges(const World_Access& world, glm::ivec3 source,Block_Types t,uint8_t m,
                                   std::optional<Previous_Block> previous);
    // Передаёт соседям уведомление об изменении уровня провода даже без замены блока.
    // Маска задаёт выходы провода в порядке W, E, D, U, N, S.
    void notify_change_internal(glm::ivec3 pos, Block_Types type, uint8_t meta,
                                int wire_level, uint8_t wire_connections,
                                const Input_At_Edit& qc = {},const World_Access* edit_world=nullptr,bool observe=true);
    // Единственная точка записи в мир: запоминает изменённые клетки.
    void write_block(const World_Access& world, glm::ivec3 pos, Block_Types type, uint8_t meta);

    std::vector<glm::ivec3> m_changed;
    // One-shot inputs awaiting a loaded simulation step, including pulses
    // that ended before the next steady-state wire solve.
    std::set<Copper_Logic_Key> m_pending_ignitions;
    std::vector<glm::ivec3> m_triggered;
    std::set<Copper_Logic_Key> m_nodes;
    Copper_Resident_Node_Index m_resident_node_index; // производный, не сериализуемый
    Copper_Resident_Node_Index m_echo_index; // строится с резидентными блоками
    void emit_resonator_note(const World_Access& world,glm::ivec3 pos,uint8_t meta);
    void queue_echo_vibration(const World_Access& world,glm::vec3 origin,uint8_t event,bool relay=false);
    uint8_t echo_event(const Copper_Logic_Key& key,uint8_t meta) const;
    std::map<Copper_Logic_Key,uint8_t> m_echo_extended_events; // редкие дополнительные классы
    // Only candidates queued since the last admitted copper tick may compete.
    // The chosen candidate already owns the persistent timer and class.
    struct Echo_Candidate {Block_Types type;float distance;uint8_t event;};
    std::map<Copper_Logic_Key,Echo_Candidate> m_fresh_echo;
    // Производная ревизия регистрации; нужна для сохранения NC порядка,
    // если обработчик механизма зарегистрировал новый узел посреди тика.
    uint64_t m_node_registration_generation = 0;
    void register_node(const Copper_Logic_Key& key);
    void gather_resident_nodes(const World_Access& world,std::vector<Copper_Logic_Key>& result) const;
    // Derived resident diode index. Allows direct NC to preserve scheduling
    // order without subscribing every wire/source to neighbor notifications.
    // Rebuilt from block types on step(), never serialized.
    std::set<Copper_Logic_Key> m_diode_nodes;
    struct Pending {
        int remaining = 0;
        Block_Types target = Block_Types::Air;
        int priority = 0;
        uint64_t sequence = 0;
        int command_sample = -1; // comparator meta at a coincident deadline
    };
    std::map<Copper_Logic_Key,uint8_t> m_presence_recheck;
    struct Tripwire_Cut_Pulse {Copper_Logic_Key hook;uint8_t facing;uint64_t last_tick;};
    std::vector<Tripwire_Cut_Pulse> m_tripwire_cut_pulses; // только действующие фронты, отсортированы по ключу
    struct Tripwire_Cut_Batch {std::array<Tripwire_Cut_Pulse,4> pulses{};size_t count=0;};
    Tripwire_Cut_Batch find_tripwire_cut(const World_Access& world,glm::ivec3 cut,uint8_t previous_meta) const;
    void publish_tripwire_cuts(std::span<const Tripwire_Cut_Pulse> cuts);
    std::map<Copper_Logic_Key, Pending> m_pending;   // отложенные переключения зажимателя и повторителя
    // Existing repeater deadlines remain keyed by position while another block occupies it.
    std::map<Copper_Logic_Key, Pending> m_parked_repeater_ticks;
    Copper_Resident_Node_Index m_parked_repeater_index;
    std::map<Copper_Logic_Key,Pending> m_parked_meter_ticks;
    Copper_Resident_Node_Index m_parked_meter_index;
    std::set<Copper_Logic_Key> m_settled_meters; // derived from a real resident analog sample
    void queue_pre_tick_meter(const World_Access& world,glm::ivec3 p,glm::ivec3 out,
                              std::optional<uint64_t> earlier_sequence={},int remaining=3);
    void queue_container_meters(const World_Access& world,glm::ivec3 source,int remaining,
                            const std::map<Copper_Logic_Key,int>& wire_power);
    void park_meter_tick(const Copper_Logic_Key& key);
    void park_pre_tick_meter_input(const World_Access& world,glm::ivec3 p,uint8_t before_meta);
    void park_repeater_tick(const Copper_Logic_Key& key);
    void park_pre_tick_repeater_input(const World_Access& world,glm::ivec3 p,uint8_t before_meta);
    struct Button_Pulse {
        int remaining = 0;
        uint64_t sequence = 0;  // Порядок постановки запланированного тика
    };
    std::map<Copper_Logic_Key, Button_Pulse> m_pulses;  // Таймеры нажатых кнопок
    Copper_Resident_Node_Index m_button_pulse_index; // производный индекс, без изменений формата сохранения
    void set_button_pulse(const Copper_Logic_Key& key,int duration);
    void clear_button_pulse(const Copper_Logic_Key& key);
    struct Observer_Snapshot { Copper_Logic_Key watched; uint32_t value; };
    std::map<Copper_Logic_Key, Observer_Snapshot> m_observed_state;
    std::map<Copper_Logic_Key,uint64_t> m_observer_wakes; // explicit edits to watched face only
    struct Observer_Pulse {
        int remaining = 0;
        uint64_t sequence = 0; // Порядок назначения следующего переключения
    };
    std::map<Copper_Logic_Key, Observer_Pulse> m_observer_pulse; // Два тика до фронта или спада
    Copper_Resident_Node_Index m_observer_pulse_index;
    void set_observer_pulse(const Copper_Logic_Key& key,int duration);
    void clear_observer_pulse(const Copper_Logic_Key& key);
    std::set<Copper_Logic_Key> m_powered_doors;
    // Keyed by the bottom half. A pulse must not operate a replacement.
    // The last queued edge is always a rise. Odd length starts HIGH,
    // even length starts LOW after a previously committed rise.
    struct Gate_Input {Block_Types type;size_t remaining=1;};
    std::map<Copper_Logic_Key,Gate_Input> m_gate_rises;
    std::set<Copper_Logic_Key> m_direct_consumer_rechecks; // створки и динамит рядом с неподвижным источником

    struct Piston_Effects {
        std::vector<Block_Edit> edits;
        std::vector<glm::ivec3> relocated_sources;
        glm::ivec3 motion{};
        size_t edit=0, direction=0, relocation=0;
    };
    std::optional<Piston_Effects> m_piston_effects;
    bool resume_piston_effects() noexcept;
    void notify_change_direction(glm::ivec3 pos, Block_Types type, uint8_t meta,
                                 int wire_level, uint8_t wire_connections, unsigned direction,
                                 const Input_At_Edit& qc = {},const World_Access* edit_world=nullptr,bool observe=true);
    using Landed_Piston_Cells = std::map<Copper_Logic_Key,Copper_Logic_Key>;
    bool piston_set(const World_Access& world, glm::ivec3 pos, Block_Types type, uint8_t meta,
                    bool extend, bool& busy, const Landed_Piston_Cells& landed_cells, bool drop_load = false);
    // Only extensions with a real load completing in the current tick qualify.
    std::set<Copper_Logic_Key> advance_piston_motions(const World_Access& world,
                                                    Landed_Piston_Cells& landed_cells,
                                                    std::vector<Copper_Logic_Key>& observer_landings);
    std::set<Copper_Logic_Key> m_short_retractions;
    std::map<Copper_Logic_Key,Piston_Motion_State> m_piston_motions;
    std::set<Copper_Logic_Key> m_piston_reserved;
    // Производный индекс конечных клеток реального груза (без головки и основания).
    // В файл не записывается: восстанавливается по P-записям.
    std::set<Copper_Logic_Key> m_piston_moving_destinations;
    // Наблюдатели, завершившие перемещение на данном игровом тике.
    std::set<Copper_Logic_Key> m_just_landed_observers;
    std::set<Copper_Logic_Key> m_restored_motions; // wait for streamed final cells before resuming
    struct Actuator_Pending { Block_Types type; int remaining; uint64_t sequence; };
    uint64_t m_actuator_sequence=0;
    std::map<Copper_Logic_Key,Actuator_Pending> m_actuators;
    Copper_Resident_Node_Index m_actuator_tick_index;
    void schedule_actuator_tick(const Copper_Logic_Key& key,Block_Types type);
    void clear_actuator_tick(const Copper_Logic_Key& key);
    std::map<Copper_Logic_Key,Pending> m_meter_pending;
    uint64_t m_event_sequence = 0;
    struct Mechanism_Snapshot {
        Block_Types type = Block_Types::Air;
        uint8_t facing = 0;
        // Биты 0..5: питание по граням, отдельно от снимков соседних блоков.
        // Бит 6: снимок доступен (старые сохранения не содержат эту маску).
        uint8_t actuator_faces = 0;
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
        // Положительный, непосредственно наблюдавшийся QC при доставке NC.
        bool actuator_qc = false;
        bool repeater_front = false; // Rear wire edge accepted before a later lock edit.
        // Derived in-memory marker, not part of OC_COPPER 8 snapshots.
        bool consumed = false;
        // Scratch position for the incremental NC journal compactor. Never serialized.
        size_t compacted_position = std::numeric_limits<size_t>::max();
    };
    std::vector<Neighbor_Delivery> m_neighbor_deliveries;
    // Per-chunk journal offsets. Chunk residency chooses candidates without
    // scanning notifications from worlds that are currently unloaded.
    std::map<Copper_Logic_Key,std::vector<size_t>> m_neighbor_delivery_chunks;
    std::set<Copper_Logic_Key> m_neighbor_cleanup_targets;
    size_t m_neighbor_delivery_tombstones = 0;
    // Double-buffered, bounded NC compaction. Live row indices remain stable
    // until the end of a step; no skipped or coalesced NC events.
    size_t m_nc_compaction_scanned_last_step = 0;
    size_t m_nc_cleanup_scanned_last_step = 0;
    size_t m_wire_solves_last_step = 0;
    struct Wire_Solve_Certificate {
        const void* scope=nullptr;
        uint64_t residents=0,node_generation=0;
        std::vector<std::pair<Copper_Logic_Key,uint64_t>> chunks;
    };
    std::optional<Wire_Solve_Certificate> m_wire_certificate;
    bool m_nc_compaction_active = false;
    size_t m_nc_compaction_cursor = 0;
    size_t m_nc_compaction_tombstones = 0;
    std::vector<Neighbor_Delivery> m_nc_compaction_entries;
    std::map<Copper_Logic_Key,std::vector<size_t>> m_nc_compaction_chunks;
    std::map<Copper_Logic_Key,std::vector<size_t>> m_nc_retired_chunks;
    void mark_neighbor_delivery_consumed(size_t index);
    void advance_neighbor_compaction();
    void append_neighbor_delivery(Neighbor_Delivery delivery);
    void record_neighbor_sample(const Copper_Logic_Key& source,const Copper_Logic_Key& key,int value,bool qc=false,bool repeater_front=false);
    void discard_neighbor_samples(const Copper_Logic_Key& key);
    void revise_direct_receiver(const World_Access* world,glm::ivec3 p,Block_Types t,
                                std::optional<Previous_Block> previous);
    void clear_neighbor_wake(const Copper_Logic_Key& key);
    void rebuild_neighbor_delivery_index();
    void compact_consumed_deliveries();
    // Во время собственной записи мира Chunk_Manager вызывает тот же слушатель.
    // Подавляем только повторный вызов, но не ручное уведомление после записи.
    bool m_internal_world_write = false;
    // Записи недавних выключений факела и момент завершения выгорания.
    // Отсутствие записи означает обычный непрерывный сигнал без лишних расходов.
    std::map<Copper_Logic_Key,std::vector<uint64_t>> m_torch_off_history;
    std::map<Copper_Logic_Key,uint64_t> m_torch_burn_until;
    uint64_t m_logic_tick = 0;
    std::array<glm::ivec3,2> m_signal_chests{};
    uint8_t m_signal_chest_count=0,m_signal_chest_level=0;
    Signal_Chest_View active_signal_chests() const {
        return {{m_signal_chests.data(),m_signal_chest_count},m_signal_chest_level};
    } // Runtime viewer count belongs to the open session, never to the save.
    std::map<Copper_Logic_Key,int> m_wire_power;
    std::set<Copper_Logic_Key> m_retry_pistons;
    std::set<Copper_Logic_Key> m_relocated;
    std::vector<glm::ivec3> m_retrack;
    unsigned m_daylight_phase=0;
    float m_accumulator = 0.0f;
};

// Доступ к миру через Chunk_Manager (для игры). Тесты задают World_Access сами.
Logic_Manager::World_Access make_chunk_world(Chunk_Manager& chunks);

#endif //OPTICRAFT_LOGIC_MANAGER_H
