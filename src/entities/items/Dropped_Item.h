#include "rendering/Item_Tint_Range.h"
//
// Dropped_Item — предмет, лежащий в мире: выпал из сломанного блока, из убитого моба или
// из разрушенного контейнера. Как в Minecraft: подпрыгивает, падает, скользит по земле,
// крутится и покачивается, сливается с такими же соседями, подбирается игроком и сам
// исчезает через Config::dropped_item_lifetime секунд, если его никто не взял.
//
// Предмет в этом движке — запись реестра блоков (см. Item_Stack в Inventory.h), поэтому
// выпавший блок рисуется маленьким кубиком с теми же текстурами, что и в мире, а предмет
// без блока (мясо, уголь) и «цветочные» блоки — плоским спрайтом.
//
// Ничего не знает про OpenGL: build_mesh() лишь наполняет массив Chunk_Vertex, который затем
// рисует Renderer::render_dropped_items() тем же атласом блоков. Поэтому весь класс
// проверяется без окна и GL-контекста.
//
#ifndef OPTICRAFT_DROPPED_ITEM_H
#define OPTICRAFT_DROPPED_ITEM_H

#include "entities/effects/Ember_Arrow.h"
#include <span>
#include "core/game/Game_Entity_Frame_Exchange.h"
#include "world/logic/Piston_Entities.h"
#include "world/logic/Signal_Target.h"
#include "entities/items/Dropped_Item_Residency.h"
#include "entities/hostile/Rime_Archer.h"
#include "utils/configs/Config_Items.h"
#include <functional>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <map>
#include <array>
#include <glm/glm.hpp>
#include <random>
#include <vector>
#include "entities/player/Inventory.h" // Item_Stack
#include "world/chunks/Chunk.h"        // Chunk_Vertex

class Chunk_Manager;
struct Block_Entity;

struct Arrow_Button_Anchor {
    glm::ivec3 pos;
    Block_Types type;
    uint8_t mount;
    bool operator==(const Arrow_Button_Anchor&) const = default;
};

enum class Arrow_Recovery : uint8_t { Normal, No_Item };

struct Dropped_Item {
    Item_Stack stack;
    int experience = 0; // XP orb (not a normal inventory item); 0 = conventional drop
    glm::vec3 position{0.0f};  // центр НИЖНЕЙ грани хитбокса (как у игрока и свиней)
    glm::vec3 velocity{0.0f};
    float age = 0.0f;          // секунд с момента выпадения; по достижении lifetime удаляется
    float pickup_delay = 0.0f; // пока > 0 — подобрать нельзя
    float phase = 0.0f;        // сдвиг фазы вращения/покачивания, чтобы предметы не крутились в унисон
    bool on_ground = false;
    // Transient proof of a stationary fixed point at Tick::SECONDS. Never serialized.
    uint64_t rest_instance = 0, rest_blocks_version = 0;

    // Брошенный зелье-шарик: летит, не подбирается и не сливается, разбивается о блок или моба.
    bool thrown = false;
    bool hostile_throw=false, automated_throw=false, guardian_throw=false;
    bool llama_spit=false; // transient fauna projectile, never collectible
    uint64_t archer_owner=0; // transient exact skeleton identity, never saved
    // In-flight hostile origin only; thrown instances are never persisted or picked up.
    Rime_Archer::Arrow_Mark arrow_mark=Rime_Archer::Arrow_Mark::None;
    float projectile_damage=0.f;
    bool shattered = false;    // разбился — будет удалён на этом же шаге
    std::optional<Arrow_Button_Anchor> button_anchor;

    // Предмет уже отдан инвентарю и «долетает» до игрока (чисто визуально), затем исчезает.
    bool collecting = false;
    float collect_time = 0.0f;
    glm::vec3 collect_from{0.0f};
    Entity_Visual_Id visual_identity; // transient, never serialized
    Arrow_Recovery recovery=Arrow_Recovery::Normal;
    Ember_Arrow::Shot ember=Ember_Arrow::Shot::None;
    float lifetime() const noexcept {
        return thrown||button_anchor?Config::dropped_projectile_lifetime:Config::dropped_item_lifetime;
    }
    bool expired()const noexcept {return age>=lifetime();}
};

struct Dropped_Item_Codec {
    static bool write(std::ostream&,const Dropped_Item&);
    static bool read(std::istream&,Dropped_Item&);
    static bool equal(const Dropped_Item&,const Dropped_Item&) noexcept;
};

// Что выпадает из блока при добыче в Survival (учитывает поля drop/drop_count/drop_chance из
// blocks.json). Пустой стак — ничего не выпало.
Item_Stack roll_block_drop(Block_Types block, std::mt19937& rng);

// Место, где брошенный шарик разбился, и его тип (по нему выбирается эффект).
enum class Archer_Target_Domain : uint8_t {Hostile,Animal,Village};

struct Thrown_Hit {
    glm::vec3 position;
    Block_Types type;
    bool hostile=false;
    bool entity=false;
    glm::vec3 segment_start{},direction{};
    float reach=0.f;
    float damage=0.f;
    bool automated=false;
    bool guardian=false;
    std::optional<Arrow_Button_Anchor> button_anchor;
    std::optional<Signal_Target::Impact> signal_impact;
    std::optional<glm::vec3> impact_origin;
    Rime_Archer::Arrow_Mark arrow_mark=Rime_Archer::Arrow_Mark::None;
    Arrow_Recovery recovery=Arrow_Recovery::Normal;
    Ember_Arrow::Shot ember=Ember_Arrow::Shot::None;
    bool llama_spit=false;
    uint64_t archer_owner=0, archer_target=0; // distinct from player_hit
    Archer_Target_Domain archer_domain=Archer_Target_Domain::Hostile;
};

struct Archer_Arrow_Hit {float distance=-1.f;uint64_t target=0;Archer_Target_Domain domain=Archer_Target_Domain::Hostile;};
using Archer_Arrow_Trace=std::function<Archer_Arrow_Hit(glm::vec3,glm::vec3,float,uint64_t)>;
using Projectile_Trace=std::function<float(glm::vec3,glm::vec3,float,bool)>;

#include "world/fishing/Fishing_Item_Hook.h"

class Dropped_Item_Manager {
public:
    Dropped_Item_Manager();

    // Брошенный шарик: летит по баллистике с гравитацией. Разбивается, когда задел блок,
    // когда mob_hit(позиция) вернул true (моб рядом) или по истечении potion_thrown_lifetime.
    bool spawn_thrown(const Item_Stack& stack, const glm::vec3& position, const glm::vec3& velocity,
                      bool hostile=false,float damage=0.f,bool automated=false,bool guardian=false,
                      Rime_Archer::Arrow_Mark mark=Rime_Archer::Arrow_Mark::None,
                      Arrow_Recovery recovery=Arrow_Recovery::Normal,
                      Ember_Arrow::Shot ember=Ember_Arrow::Shot::None,bool llama_spit=false,uint64_t archer_owner=0);
    // Забирает места разбитых шариков (и очищает список).
    std::vector<Thrown_Hit> take_thrown_hits();

    // Кладёт предмет в мир, не уничтожая ранее выпавшие ресурсы.
    void spawn(const Item_Stack& stack, const glm::vec3& position, const glm::vec3& velocity,
               float pickup_delay = Config::dropped_item_pickup_delay);

    // Дроп разрушенного блока: обычный дроп по таблице + всё содержимое контейнера
    // (сундук/печь/верстак), которое иначе пропало бы вместе с блоком.
    // The active world owns this switch; it applies only to generated tile loot.
    void set_tile_drops(bool enabled) noexcept {m_tile_drops=enabled;}
    bool tile_drops() const noexcept {return m_tile_drops;}
    bool prepare_tile_drop(const glm::vec3& position,const Item_Stack& stack,std::function<void()>& commit);
    void spawn_block_drops(const glm::ivec3& block_pos, Block_Types block,
                           const std::vector<Item_Stack>& container_contents);

    // Prepare mining loot, including container contents and XP, before any world edit.
    // Commit synchronously on the simulation owner, with no further allocations.
    bool prepare_player_drops(glm::ivec3 pos, Block_Types block, bool harvested,
                              int fortune, const std::vector<Item_Stack>& contents,
                              std::function<void()>& commit,bool silk=false,uint32_t furnace_xp=0);
    // Stage loot and its RNG state; reserve before piston entity staging.
    bool prepare_piston_drops(const std::vector<std::pair<glm::ivec3,Block_Types>>& blocks,
                              std::function<void()>& commit);
    bool prepare_stack_batch(std::span<const Item_Stack> stacks,const glm::vec3& position,
                             const glm::vec3& velocity,float pickup_delay,std::function<void()>& commit);
    struct Blast_Loot { glm::ivec3 pos; Block_Types block; std::vector<Item_Stack> contents; };
    // Prepare physical drops before editing world; commit destroys only pre-existing loot.
    bool prepare_blast_drops(const std::vector<Blast_Loot>& loot, glm::vec3 center,
                             float radius, std::function<void()>& commit);
    // Дроп из моба: слегка подбрасывается вверх и в стороны.
    void spawn_from_mob(const glm::vec3& mob_position, const Item_Stack& stack);
    // Подготовка единичного дропа до изменения существа; commit без аллокаций.
    bool prepare_mob_drop(const glm::vec3& position, const Item_Stack& stack,
                          std::function<void()>& commit);
    // Atomic owner-thread publication of all items and XP from one death.
    bool prepare_mob_rewards(const glm::vec3& position, std::span<const Item_Stack> loot,
                             int experience, std::function<void()>& commit,bool compact_xp=false);
    void spawn_experience(const glm::vec3& position, int amount);

    // Физика, слияние, подбор, время жизни. pickup_inventory == nullptr — подбирать нельзя
    // (Creative или игрок мёртв): предметы просто лежат и исчезают по таймеру.
    void update(float delta_time,
                const Chunk_Manager& chunk_manager,
                const glm::vec3& player_position,
                float player_height,
                Inventory* pickup_inventory,
                const Projectile_Trace& mob_hit = {},const Archer_Arrow_Trace& archer_hit = {});

    // Value-only render data: sampled on the owning simulation thread, including
    // block-light values. Rendering this revision never touches m_items or chunks.
    struct Visual_Item {
        Block_Types type = Block_Types::Air;
        int count = 0;
        glm::vec3 position{}, velocity{}, collect_from{};
        float phase = 0.f, collect_time = 0.f, light = 0.f;
        bool thrown = false, collecting = false;
        Entity_Visual_Motion motion;
        float visual_time=0.f, previous_visual_time=0.f;
        uint32_t pigment=0;
        bool llama_spit=false;
        [[nodiscard]] bool same_motion_kind(const Visual_Item& other) const noexcept {
            return type==other.type && thrown==other.thrown && collecting==other.collecting&&llama_spit==other.llama_spit;
        }
    };
    struct Visual_Snapshot {
        float time = 0.f;
        glm::vec3 collect_target{};
        std::vector<Visual_Item> items;
    };
    [[nodiscard]] Visual_Snapshot capture_visual(const Chunk_Manager& chunk_manager) const;
    static void build_visual_mesh(std::vector<Chunk_Vertex>& out, const Visual_Snapshot& data, float alpha=1.f,std::vector<Item_Tint_Range>* tints=nullptr);

    // Legacy owner-thread route, retained for callers outside the Game frame.
    void build_mesh(std::vector<Chunk_Vertex>& out, const Chunk_Manager& chunk_manager) const;

    bool take_xp_sound(){bool value=m_xp_sound;m_xp_sound=false;return value;}
    bool take_pickup_sound(){bool value=m_pickup_sound;m_pickup_sound=false;return value;}
    using Hopper_Index=std::map<std::array<int,3>,std::vector<size_t>>;
    Hopper_Index hopper_index() const;
    bool collect_hopper(glm::ivec3 p,Block_Entity& entity,const Hopper_Index& index,const Chunk_Manager* world=nullptr);
    bool collect_cart_hopper(glm::vec3 origin,Block_Entity& entity,const Hopper_Index& index,const Chunk_Manager* world=nullptr);
    // Owner-only: accept moves exactly one valid armor item into a mob.
    // A bounded rotating scan touches only active items, never disk records.
    unsigned collect_ground_equipment(const Chunk_Manager& world,
        const std::function<bool(glm::vec3,Item_Stack&)>& accept);
    unsigned collect_ground_village_food(const Chunk_Manager& world,
        const std::function<bool(glm::vec3,Item_Stack&)>& accept);
    void stage_piston_entities(Piston_Entities::Transaction& tx);
    // Снимок физических предметов и опыта. Визуальные копии и снаряды не сохраняются.
    void save(std::ostream& out) const;
    bool load(std::istream& in);
    // Lifecycle route: import persistent records directly to bounded disk batches.
    bool load_streaming(std::istream& in,std::FILE* (*scratch_factory)()=std::tmpfile);
    // get_items() is an active-only view for the minimap and simulation.
    size_t size() const { return m_items.size()+m_dormant.size(); }
    size_t dormant_size() const { return m_dormant.size(); }
    size_t dormant_disk_size() const { return m_dormant.disk_size(); }
    size_t dormant_ram_size() const { return m_dormant.ram_size(); }
    bool spill_dormant_batch() { return m_dormant.spill_one(); }
    // Call before copper physics, with the chunk set stable on its owner.
    bool refresh_residency(const Chunk_Manager& chunks);
    template<class Loaded,class Enumerate>
    bool refresh_residency(size_t loaded_count,Loaded&& loaded,Enumerate&& enumerate){
        const bool ready=m_dormant.wake(m_items,loaded_count,loaded,enumerate);
        m_dormant.park(m_items,loaded,[](const Dropped_Item& i){
            return i.recovery==Arrow_Recovery::Normal && !i.thrown && !i.collecting && !i.shattered && !i.stack.is_empty() &&
                !i.expired() && i.position.y>=float(Config::world_min_y)-8.f;
        });
        return ready;
    }
    template<class Loaded,class Enumerate>
    bool refresh_residency_async(size_t loaded_count,Loaded&& loaded,Enumerate&& enumerate){
        const bool ready=m_dormant.wake_async(m_items,loaded_count,loaded,enumerate);
        m_dormant.park(m_items,loaded,[](const Dropped_Item& i){
            return i.recovery==Arrow_Recovery::Normal && !i.thrown && !i.collecting && !i.shattered && !i.stack.is_empty() &&
                !i.expired() && i.position.y>=float(Config::world_min_y)-8.f;
        });
        return ready;
    }
    const std::vector<Dropped_Item>& get_items() const { return m_items; }
    std::optional<Fishing_Item_Hook::Contact> trace_fishing_item(glm::vec3 start,glm::vec3 travel,float cap) const;
    std::optional<glm::vec3> hooked_item_center(std::uint64_t id) const;
    bool reel_fishing_item(std::uint64_t id,glm::vec3 eye,float reach);
    void clear() { m_items.clear(); m_dormant.clear(); m_thrown_hits.clear(); m_pickup_sound=m_xp_sound=false; m_xp_pickup_delay=0.f; }

private:
    bool m_pickup_sound=false,m_xp_sound=false;
    bool m_tile_drops=true;
    std::vector<Dropped_Item> m_items;
    Dropped_Item_Residency::Store<Dropped_Item,Dropped_Item_Codec> m_dormant;
    std::vector<Thrown_Hit> m_thrown_hits;
    std::mt19937 m_rng;
    float m_time = 0.0f;
    float m_merge_timer = 0.0f;
    float m_xp_pickup_delay = 0.0f; // owner-only; two fixed simulation ticks between orbs
    size_t m_equipment_cursor=0,m_village_food_cursor=0;
    glm::vec3 m_collect_target{0.0f}; // куда летят подбираемые предметы (грудь игрока)

    bool collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager, bool* cactus=nullptr, bool* thermal=nullptr) const;
    bool is_chunk_loaded_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const;
    const Chunk* resident_chunk_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const;
    void simulate(Dropped_Item& item, float delta_time, const Chunk_Manager& chunk_manager, const Chunk& resident);
    void try_pickup(Dropped_Item& item, const glm::vec3& player_position, float player_height,
                    Inventory& inventory);
    void merge_nearby(const Chunk_Manager& chunks);
    void simulate_thrown(Dropped_Item& item, float delta_time, const Chunk_Manager& chunk_manager,
                         const Projectile_Trace& mob_hit,const Archer_Arrow_Trace& archer_hit,const glm::vec3& player,float height);
    void reserve_publication(size_t additional);
};

#endif //OPTICRAFT_DROPPED_ITEM_H
