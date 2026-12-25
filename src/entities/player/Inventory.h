//
// Created by noktemor on 26.08.2026.
//

#ifndef OPTICRAFT_INVENTORY_H
#define OPTICRAFT_INVENTORY_H

#include "world/enchanting/Armor_Wards.h"
#include "world/enchanting/Bristle_Ward.h"
#include "entities/player/Bowl_Meals.h"
#include "entities/animals/Horse_Barding.h"
#include <algorithm>
#include <array>
#include <vector>
#include <string>
#include <string_view>
#include <cstdint>
#include <utility>
#include <memory>
#include <functional>
#include <span>
#include "world/blocks/Block_Types.h"
#include "entities/items/Water_Splash.h"
#include "entities/effects/Might_Brews.h"
#include "entities/effects/Weakness_Brews.h"
#include "entities/effects/Instant_Brews.h"
#include "utils/text/Utf8.h"
#include "world/books/Player_Book.h"

// Режим игры. Инвентарь ОДИН для обоих режимов: хотбар и хранилище хранят реальные стаки.
// Creative добавляет палитру всех блоков как бесконечный источник: взятое оттуда попадает
// в обычный слот и остаётся там (его можно использовать в Survival, положить в сундук и т.д.).
// Survival — то же, но предметы только собираются в мире. Урон и голод — см. Player/Game.
enum class Game_Mode : uint8_t {
    Creative,
    Survival
};

// Один слот со стаком одинаковых блоков (нужен только для Survival — в Creative счётчик
// не нужен, доступ к блокам бесконечен).
inline constexpr auto k_blank_survey_map=static_cast<Block_Types>(963);
inline constexpr auto k_filled_survey_map=static_cast<Block_Types>(964);
inline constexpr uint32_t k_max_survey_ref=0x7fff'ffffu;
inline constexpr auto k_draft_book=static_cast<Block_Types>(1231);
inline constexpr auto k_signed_book=static_cast<Block_Types>(1232);
inline constexpr bool is_player_book(Block_Types t){return t==k_draft_book||t==k_signed_book;}
inline constexpr std::size_t k_future_enchant_slots=16;
struct Item_Stack {
    Block_Types type = Block_Types::Air;
    int count = 0;
    // Сколько единиц прочности уже потрачено (только у инструментов; 0 = целый).
    int damage = 0;
    // Уровень зачарования «Прочность» (0 — нет, максимум 3): +50 % к прочности за уровень.
    int enchant_durability = 0;
    int enchant_efficiency = 0;
    int enchant_fortune = 0;
    int enchant_sharpness = 0;
    int enchant_protection = 0;
    int enchant_looting = 0;
    int enchant_feather_falling = 0;

    std::string custom_name;
    std::shared_ptr<const std::string> coffer; // immutable packed contents; null for empty coffer
    uint32_t survey_id=0; // world-owned immutable map identity; zero on other items
    int enchant_silk_touch=0; // appended: existing aggregate initializers retain their meaning
    int enchant_deep_breath=0; // appended: existing aggregate initializers retain their meaning
    std::shared_ptr<const std::string> book;
    int enchant_frost_step=0;
    int enchant_mending=0;
    int enchant_depth_grip=0; // appended; preserves existing aggregate initializers
    int enchant_bow_force=0; // appended after all existing aggregate fields
    int enchant_water_call=0; // appended after all existing aggregate fields
    int enchant_sweep=0; // appended after all existing aggregate fields
    std::array<uint8_t,k_future_enchant_slots> future_enchants{}; // catalog IDs 15+, no per-effect member
    uint8_t anvil_work{0}; // Previous successful work generation, not XP cost.
    uint32_t leather_color=0; // 0 = original leather; 0x01RRGGBB = explicit RGB.
    bool is_empty() const { return count <= 0 || type == Block_Types::Air; }
};

inline constexpr bool leather_armor(Block_Types t) noexcept {
    return t==Block_Types::Leather_Helmet||t==Block_Types::Leather_Chestplate||
           t==Block_Types::Leather_Leggings||t==Block_Types::Leather_Boots;
}
inline constexpr uint32_t leather_color_flag=0x01000000u,leather_color_max=0x01ffffffu;
inline bool valid_leather_color(const Item_Stack& s) noexcept {
    return !s.leather_color||((s.leather_color&0xff000000u)==leather_color_flag&&
        leather_armor(s.type)&&s.count==1&&!s.book&&!s.coffer&&!s.survey_id);
}
inline constexpr uint8_t max_anvil_work=6;
inline bool valid_anvil_work(const Item_Stack& s) {
    if(!s.anvil_work)return true;
    if(s.anvil_work>max_anvil_work||s.is_empty()||s.count!=1||s.damage<0||s.book||s.coffer||s.survey_id)return false;
    if(s.type==Block_Types::Enchanted_Book||s.type==Block_Types::Mob_Name_Tag)return s.damage==0;
    return get_block_props(s.type).max_durability>0;
}
inline bool valid_book_payload(const Item_Stack& s) noexcept {
 if(!is_player_book(s.type))return !s.book;
 if(s.count!=1||s.damage||s.anvil_work||s.coffer||s.survey_id||!s.custom_name.empty()||s.enchant_silk_touch||
 s.enchant_sweep||s.enchant_water_call||s.enchant_bow_force||s.enchant_depth_grip||s.enchant_mending||s.enchant_frost_step||s.enchant_deep_breath||s.enchant_durability||s.enchant_efficiency||s.enchant_fortune||s.enchant_sharpness||
 s.enchant_protection||s.enchant_looting||s.enchant_feather_falling||
 std::any_of(s.future_enchants.begin(),s.future_enchants.end(),[](uint8_t v){return v!=0;}))return false;
 return s.book?Player_Book::valid(*s.book,s.type==k_signed_book):s.type==k_draft_book;
}
inline bool same_book_payload(const Item_Stack& a,const Item_Stack& b) noexcept{
 return a.book==b.book||(a.book&&b.book&&*a.book==*b.book);
}
inline bool valid_survey_ref(const Item_Stack& s) noexcept{
    if(s.type==k_filled_survey_map)return s.count==1&&s.survey_id>0&&s.survey_id<=k_max_survey_ref;
    return s.survey_id==0;
}

inline constexpr bool silk_mining_tool(Tool_Type t) noexcept{
    return t==Tool_Type::Pickaxe||t==Tool_Type::Axe||t==Tool_Type::Shovel;
}
inline bool valid_silk_touch(const Item_Stack& s){
    if(!s.enchant_silk_touch)return true;
    if(s.enchant_silk_touch!=1||s.enchant_fortune||s.is_empty()||s.count!=1)return false;
    if(s.type==Block_Types::Enchanted_Book)return true;
    const auto& properties=get_block_props(s.type);
    return properties.max_durability>0&&silk_mining_tool(properties.tool_type);
}

inline constexpr bool valid_mending(const Item_Stack& s){
    if(!s.enchant_mending)return true;
    if(s.enchant_mending!=1||s.count!=1||s.type==Block_Types::Air||s.damage<0)return false;
    if(s.type==Block_Types::Enchanted_Book)return s.damage==0;
    const auto base=int64_t(get_block_props(s.type).max_durability);
    return base>0&&s.enchant_durability>=0&&s.enchant_durability<=3&&
        int64_t(s.damage)<base+base*s.enchant_durability/2;
}
inline bool valid_frost_step(const Item_Stack& s){
    if(!s.enchant_frost_step)return true;
    if(s.enchant_frost_step<1||s.enchant_frost_step>2||s.is_empty()||s.count!=1)return false;
    if(s.type==Block_Types::Enchanted_Book)return true;
    const auto& p=get_block_props(s.type);
    return p.max_durability>0&&p.armor_slot==Armor_Slot::Feet;
}
inline bool valid_deep_breath(const Item_Stack& s){
    if(!s.enchant_deep_breath)return true;
    if(s.enchant_deep_breath<1||s.enchant_deep_breath>3||s.is_empty()||s.count!=1)return false;
    if(s.type==Block_Types::Enchanted_Book)return true;
    const auto& properties=get_block_props(s.type);
    return properties.max_durability>0&&properties.armor_slot==Armor_Slot::Head;
}

inline bool valid_depth_grip(const Item_Stack& s){
    if(!s.enchant_depth_grip)return true;
    if(s.enchant_depth_grip!=1||s.is_empty()||s.count!=1)return false;
    if(s.type==Block_Types::Enchanted_Book)return true;
    const auto& p=get_block_props(s.type);
    return p.max_durability>0&&p.armor_slot==Armor_Slot::Head;
}

inline constexpr bool valid_bow_force(const Item_Stack& s) noexcept {
    if(!s.enchant_bow_force)return true;
    return s.enchant_bow_force>=1&&s.enchant_bow_force<=5&&s.count==1&&
        (s.type==Block_Types::Bow||s.type==Block_Types::Enchanted_Book);
}

inline bool wide_swing_sword(const Item_Stack& s) {
    if(s.count!=1||s.damage<0||s.coffer||s.book||s.survey_id)return false;
    const auto& props=get_block_props(s.type);
    const auto base=int64_t(props.max_durability);
    return props.tool_type==Tool_Type::Sword&&base>0&&s.enchant_durability>=0&&s.enchant_durability<=3&&
        int64_t(s.damage)<base+base*s.enchant_durability/2;
}

inline bool valid_sweep(const Item_Stack& s) {
    if(!s.enchant_sweep)return true;
    if(s.enchant_sweep<1||s.enchant_sweep>3)return false;
    if(s.type==Block_Types::Enchanted_Book)
        return s.count==1&&s.damage==0&&!s.coffer&&!s.book&&!s.survey_id;
    return wide_swing_sword(s);
}

inline constexpr bool valid_water_call(const Item_Stack& s) noexcept {
    if(!s.enchant_water_call)return true;
    return s.enchant_water_call>=1&&s.enchant_water_call<=3&&s.count==1&&
        (s.type==Block_Types::Fishing_Rod||s.type==Block_Types::Enchanted_Book);
}

inline std::string sanitize_item_name(const std::string& input) {
    std::string out; size_t n=0;
    for(size_t i=0;i<input.size()&&n<24;){const auto cp=Utf8::next(input,i);if(Utf8::is_supported_by_font(cp)){Utf8::append(out,cp);++n;}}
    const auto first=out.find_first_not_of(' ');
    return first==std::string::npos?std::string{}:out.substr(first,out.find_last_not_of(' ')-first+1);
}

// Прочность с учётом зачарования; 0 — у предмета нет прочности.
inline int effective_max_durability(const Item_Stack& stack) {
    const int base = get_block_props(stack.type).max_durability;
    if (base <= 0) return 0;
    return base + base * stack.enchant_durability / 2;
}

// Размер стака: инструменты и полное ведро не стакаются, пустое — до 16.
inline constexpr auto k_life_charm_item=static_cast<Block_Types>(960);
inline int max_stack_for(Block_Types type) {
    if(type==Water_Splash::item)return 1;
    if(Might_Brews::vessel(type)||Weakness_Brews::vessel(type)||Instant_Brews::index(Instant_Brews::lingering,type)>=0)return 1;
    if(is_player_book(type)||Horse_Barding::is(type)||type==Block_Types::Trail_Saddle||type==Block_Types::Root_Guide)return 1;
    if(Bowl_Meals::is_meal(type)||(type>=Block_Types::Healing_Draught&&type<=Block_Types::Healing_Splash_II)||
       (type>=Block_Types::Harming_Draught&&type<=Block_Types::Harming_Splash_II))return 1;
    if(type==Block_Types::Sun_Halo||type==Block_Types::Moon_Amulet||type==Block_Types::Moon_Mantle||type==Block_Types::Thorn_Crown||type==k_life_charm_item||type==k_blank_survey_map||type==k_filled_survey_map)return 1;
    if(type==Block_Types::Updraft_Draught||type==Block_Types::Rift_Mist_Flask||(type>=Block_Types::Lingering_First&&type<=Block_Types::Lingering_Last))return 1;
    if(type==Block_Types::Iron_Bucket)return 16;
    if(type==Block_Types::Milk_Bucket||type==Block_Types::Water_Bucket||type==Block_Types::Lava_Bucket)return 1;
    return type == Block_Types::Rift_Coffer || type == Block_Types::Enchanted_Book || type == Block_Types::Mob_Name_Tag || get_block_props(type).max_durability > 0 ? 1 : 64;
}

namespace World_Transaction { struct Inventory_Codec; }

struct Recipe;
struct Recipe_Craft_Policy {
    const void* context=nullptr;
    bool (*allowed)(const void*,const Recipe*) noexcept=nullptr;
    bool permits(const Recipe* recipe) const noexcept {
        return !recipe||!allowed||allowed(context,recipe);
    }
};
struct Recipe_Craft_Notice {
    void* context=nullptr;
    void (*committed)(void*,const Recipe*) noexcept=nullptr;
    Recipe_Craft_Policy policy{};
    void operator()(const Recipe* recipe) const noexcept {
        if(recipe&&committed)committed(context,recipe);
    }
};

class Inventory {
    friend struct World_Transaction::Inventory_Codec;
public:
    Inventory();

    void set_mode(Game_Mode mode) { m_mode = mode; }
    Game_Mode get_mode() const { return m_mode; }
    // Курсор держит копию из бесконечной палитры (Creative): при закрытии не возвращается.
    bool carried_is_infinite() const { return m_carried_infinite; }

    // Переключение АКТИВНОГО СЛОТА ХОТБАРА (0..k_hotbar_size-1) — клавиши [ ] и 1-9.
    void select_next();
    void select_previous();
    void select_index(size_t index);
    int get_selected_index() const { return m_selected_index; }

    // Блок в текущем активном слоте хотбара — то, чем игрок сейчас ставит блоки.
    Block_Types get_selected_block() const;
    const std::string& get_selected_block_name() const;

    // Хотбар (нижняя полоса, всегда на экране): k_hotbar_size реальных стаков (может быть пустым).
    static constexpr size_t k_hotbar_size = 9;
    size_t get_hotbar_slot_count() const { return k_hotbar_size; }
    Item_Stack get_hotbar_slot(size_t index) const;

    // --- Панель инвентаря (`E`): сетка 9 x 4 --------------------------------
    // Единая сетка на 36 слотов, где НИЖНЯЯ строка (индексы 27..35) — это тот же
    // самый хотбар, что виден на экране во время игры. Раньше сетка и хотбар были
    // двумя независимыми списками, и перетащить предмет в хотбар можно было только
    // через "активный слот", что и ощущалось как сломанный инвентарь.
    static constexpr size_t k_panel_columns = 9;
    static constexpr size_t k_panel_rows = 4;
    static constexpr size_t k_panel_storage_slots = k_panel_columns * (k_panel_rows - 1); // 27
    static constexpr size_t k_panel_slot_count = k_panel_columns * k_panel_rows;          // 36
    // Индекс, с которого в панели начинается хотбар.
    static constexpr size_t k_panel_hotbar_start = k_panel_storage_slots;

    size_t get_panel_slot_count() const { return k_panel_slot_count; }
    size_t get_panel_columns() const { return k_panel_columns; }
    size_t get_panel_rows() const { return k_panel_rows; }
    Item_Stack get_panel_slot(size_t index) const;

    // Палитра Creative: 27 блоков текущей страницы (бесконечный источник, count = 0 в HUD).
    static constexpr size_t k_palette_slots = 45;
    Item_Stack get_palette_slot(size_t index) const;
    // Клик по палитре: ЛКМ — полный стак на курсор, ПКМ — один предмет. Creative only.
    void click_palette_slot(size_t index, bool right = false);
    bool discard_carried_creative();
    Item_Stack take_panel_stack(size_t index, bool whole);

    // Клик по слоту панели. Модель одна для обоих режимов и обеих строк — как
    // курсор в Minecraft: пустая рука берёт стак из слота, занятая кладёт его
    // обратно (или меняет местами с тем, что там лежало).
    // Creative: верхние строки — бесконечный источник блоков, взять оттуда можно
    // сколько угодно раз, а положить обратно значит просто выбросить.
    void click_panel_slot(size_t index);
    int collect_matching_owned(); // finite cursor, genuine personal slots only
    // Canonical drag indices: storage/hotbar first, then the four craft inputs.
    static constexpr size_t k_craft_size = 4;
    static constexpr size_t k_drag_slots=k_panel_slot_count+k_craft_size;
    struct Drag_Plan { std::array<int,k_drag_slots> counts{}; int total=0; };
    bool can_drag_into(size_t index) const noexcept;
    Drag_Plan plan_owned_drag(std::span<const size_t> order,bool right) const noexcept;
    int distribute_owned(std::span<const size_t> order,bool right);
    enum class Hotbar_Target : uint8_t { Panel, Craft, Armor, Offhand, Amulet };
    // Atomic exchange of two owned slots; the cursor is not involved.
    bool swap_hotbar(Hotbar_Target target,size_t index,size_t hotbar);
    bool swap_hotbar_external(Item_Stack& owned_slot,size_t hotbar);

    // Стак "в руке" (на курсоре). Рисуется у курсора, пока панель открыта.
    Item_Stack get_carried_stack() const { return m_carried; }
    bool has_carried_stack() const { return !m_carried.is_empty(); }
    // Установка собственного курсора инвентаря. Курсор контейнера обрабатывается отдельно.
    void set_carried_stack(Item_Stack stack) { m_carried = std::move(stack); m_carried_infinite = false; }
    // Сохранение содержимого в простой текст (хотбар, хранилище, выбранный слот) и обратно.
    std::string serialize() const;
    void deserialize(const std::string& text);
    // Возврат стака в инвентарь при закрытии панели, чтобы он не потерялся.
    void drop_carried_into_inventory();
    // Остаток курсора контейнера хранится у игрока, даже когда инвентарь полон.
    bool return_container_cursor(Item_Stack& source);
    bool has_pending_container_return() const { return !m_pending_container_return.is_empty(); }
    void retry_container_return();
    void reveal_container_return();

    // --- Страницы Creative ---------------------------------------------------
    // Блоков в реестре больше, чем 27 верхних слотов, поэтому Creative-сетка
    // листается страницами.
    size_t get_page_count() const;
    size_t get_current_page() const { return m_creative_page; }
    void next_page();
    void previous_page();
    static constexpr size_t k_creative_category_count = 6;
    static constexpr size_t k_personal_category = k_creative_category_count;
    size_t get_creative_category() const { return m_creative_category; }
    void set_creative_category(size_t category);
    static const char* creative_category_name(size_t category);

    // ПКМ по слоту: Survival — взять половину стака / положить один предмет; Creative — как ЛКМ.
    void right_click_panel_slot(size_t index);

    // --- Крафт 2x2 в окне инвентаря (только Survival) -------------------------
    // Ячейки 0..3 идут по строкам: [0 1 / 2 3]. Результат считается на лету через
    // Recipe_Registry (2x2 кладётся в левый верхний угол сетки 3x3).
    Item_Stack get_craft_slot(size_t index) const;
    const Recipe* matching_craft_recipe() const;
    bool prepare_craft_grid(const std::array<Block_Types,k_craft_size>& types);
    Item_Stack peek_craft_output(Recipe_Craft_Policy policy={}) const;
    void click_craft_slot(size_t index, bool right = false);
    void click_craft_output(Recipe_Craft_Notice notice={});
    bool craft_output_hotbar(size_t hotbar,Recipe_Craft_Notice notice={});
    // Быстрый перенос Shift+ЛКМ (Survival): хранилище <-> хотбар, ячейка сетки -> в сумку,
    // результат крафта -> крафтит сколько влезет.
    void quick_move_panel(size_t index);
    void quick_move_craft_slot(size_t index);
    void quick_craft_output(Recipe_Craft_Notice notice={});
    // --- Броня (только Survival) ----------------------------------------------------------
    // Четыре слота: index 0 — шлем, 1 — нагрудник, 2 — поножи, 3 — ботинки (= Armor_Slot - 1).
    // Надеть можно только предмет нужного слота (см. blocks.json, "armor_slot").
    static constexpr size_t k_armor_count = k_armor_slot_count;
    const Item_Stack& offhand() const noexcept {return m_offhand;}
    void click_offhand(bool right);
    void swap_offhand();
    bool damage_offhand(int amount);
    template<class Edit>
    bool use_offhand_after_commit(Block_Types expected,Edit&& edit) {
        if(expected==Block_Types::Air||m_offhand.type!=expected||m_offhand.is_empty())return false;
        if(!std::forward<Edit>(edit)())return false;
        if(m_mode==Game_Mode::Survival&&--m_offhand.count==0)m_offhand={};
        return true;
    }
    Item_Stack get_armor_slot(size_t index) const;
    int equipped_frost_step() const noexcept { return m_armor[3].enchant_frost_step; }
    int equipped_tide_tread() const;
    bool selected_ember_trail() const;
    int equipped_depth_grip() const noexcept { return m_armor[0].enchant_depth_grip; }
    int equipped_deep_breath() const noexcept { return m_armor[0].enchant_deep_breath; }
    static constexpr size_t k_amulet_count = 2;
    static constexpr bool is_amulet(Block_Types type) noexcept {
        return type == Block_Types::Sun_Halo || type == Block_Types::Moon_Amulet;
    }
    Item_Stack get_amulet_slot(size_t index) const;
    bool has_amulet(Block_Types type) const noexcept;
    void click_amulet_slot(size_t index);
    bool equip_armor_from(Item_Stack& source);
    bool equip_selected_headwear(Block_Types expected) {
        auto& selected=m_hotbar[static_cast<std::size_t>(m_selected_index)];
        return selected.type==expected&&get_block_props(expected).armor_slot==Armor_Slot::Head&&equip_armor_from(selected);
    }
    void click_armor_slot(size_t index, bool right = false);
    bool binding_armor_locked(size_t index) const;
    struct Binding_Death_Drops {
        void* context=nullptr;
        // On success supply a reserved, synchronous, non-throwing commit.
        bool (*prepare)(void*,std::span<const Item_Stack>,std::function<void()>&)=nullptr;
    };
    struct Binding_Death_Return {unsigned bag=0,dropped=0;bool retained=false;};
    Binding_Death_Return release_bound_armor_after_death(Binding_Death_Drops) noexcept;
    struct Death_Drops {
        void* context=nullptr;
        // Reserve world ownership of every stack and XP before any slot changes.
        bool (*prepare)(void*,std::span<const Item_Stack>,int,std::function<void()>&)=nullptr;
    };
    struct Death_Drop_Result {unsigned stacks=0;int xp=0;bool retained=false;};
    Death_Drop_Result drop_all_after_death(Item_Stack* session_cursor,Death_Drops drops) noexcept;
    // Physical player ownership only; call after confirmed Survival death.
    unsigned retire_fading_items_after_death() noexcept;
    // Очки защиты надетой брони (сумма по надетым деталям).
    int armor_points() const;
    // Износ брони от удара: каждая надетая деталь теряет amount прочности, сломанная пропадает.
    void damage_armor(int amount = 1);
    bool damage_armor_piece(size_t slot,int amount);
    void wear_airfoil(int amount);

    // Прямой доступ к реальному слоту панели (nullptr вне диапазона) — для контейнеров.
    Item_Stack* get_panel_slot_mutable(size_t index);
    bool craft_output_to(Item_Stack& destination,Recipe_Craft_Notice notice);
    // Вернуть содержимое сетки в инвентарь (при закрытии окна).
    void return_craft_to_inventory();
    // Merchant inputs temporarily reuse the first two persisted personal
    // work slots. They remain owned by the player, including during saving.
    bool prepare_trade_inputs(Block_Types primary,Block_Types secondary);
    bool trade_inputs_ready(Block_Types primary,int count,Block_Types secondary,int extra_count)const noexcept;
    void quick_move_trade_input(size_t index,Block_Types primary,Block_Types secondary);


    // Позиция текущего выбранного блока хотбара внутри панели — для подсветки.
    int get_selected_grid_index() const;

    // Survival: добавить/списать собранный ресурс — вызывается из Block_Interaction при
    // добыче/установке блока.
    bool add_resource(Block_Types type, int amount = 1);
    // Как add_resource, но возвращает, СКОЛЬКО штук реально влезло (0..amount). Нужен подбору
    // выпавших предметов: если инвентарь почти полон, на земле остаётся остаток стака.
    int try_add(Block_Types type, int amount);
    // То же для готового стака: сохраняет прочность инструмента.
    int try_add_stack(const Item_Stack& stack);
    bool try_add_stack_exact(const Item_Stack& stack);
    bool try_add_hotbar_exact(size_t hotbar,const Item_Stack& stack);
    // Курсор контейнера остаётся единственным владельцем стака.
    void click_external_cursor(size_t index, Item_Stack& cursor, bool right);
    static void click_stacks(Item_Stack& slot, Item_Stack& cursor, bool right);
    // Предмет в активном слоте хотбара (Survival; в Creative — пустой).
    Item_Stack get_selected_stack() const;
    int fishing_rod_water_call(bool offhand) const noexcept {
        const auto& stack=offhand?m_offhand:m_hotbar[static_cast<std::size_t>(m_selected_index)];
        return stack.type==Block_Types::Fishing_Rod&&valid_water_call(stack)?stack.enchant_water_call:0;
    }
    int selected_bow_force() const noexcept {
        const auto& stack=m_hotbar[static_cast<std::size_t>(m_selected_index)];
        return stack.type==Block_Types::Bow&&valid_bow_force(stack)?stack.enchant_bow_force:0;
    }
    // Тратит прочность инструмента в активном слоте (Survival). true — инструмент сломался.
    bool damage_selected_tool(int amount = 1);
    // Зачаровать предмет в выбранном слоте хотбара «Прочность» уровня level (1..3).
    // false — там нет предмета с прочностью.
    bool enchant_selected_durability(int level);
    // XP (persistent across saves; level cost uses Minecraft-like cumulative curve).
    static int xp_required_for_level(int level);
    int xp_level() const;
    float xp_progress() const;
    int total_xp() const { return m_experience; }
    void add_xp(int amount);
    // Only the world-pickup path calls this. Direct XP grants never repair.
    void collect_experience_orb(int amount);
    bool spend_levels(int amount) noexcept;
    int total_enchant_protection() const;
    int armor_ward_points(Armor_Wards::Source source) const;
    int strongest_heat_ward() const;
    int strongest_shock_ward() const;
    std::optional<Bristle_Ward::Choice> strongest_bristle_ward() const;
    void wear_bristle_ward(std::size_t slot);
    // Списывает count штук из активного слота хотбара (Survival).
    bool consume_selected(int count = 1) noexcept;
    // Held items only. Main hand has priority; no backpack/cursor lookup.
    bool consume_held(Block_Types expected) noexcept {
        if(m_mode!=Game_Mode::Survival||expected==Block_Types::Air)return false;
        if(has_selected_resource(expected))return consume_selected();
        if(m_offhand.type!=expected||m_offhand.is_empty())return false;
        if(--m_offhand.count==0)m_offhand={};
        return true;
    }
    bool has_selected_resource(Block_Types expected, int count = 1) const noexcept;
    // Only for synchronous owner-thread edits with a strong commit contract:
    // false/exception before the primary commit; true after it, even if secondary
    // effects are deferred. The edit must not modify this inventory or reenter UI.
    template<class Edit>
    bool use_selected_after_commit(Block_Types expected, Edit&& edit) {
        if (m_mode == Game_Mode::Creative) return std::forward<Edit>(edit)();
        if (!has_selected_resource(expected)) return false;
        auto& slot = m_hotbar[static_cast<size_t>(m_selected_index)];
        if (!std::forward<Edit>(edit)()) return false;
        // The selected stack is owned by this simulation thread throughout edit.
        if (--slot.count == 0) slot = Item_Stack{};
        return true;
    }
    // A panel can select a real resource without moving it into a second owner.
    template<class Edit>
    bool use_panel_after_commit(size_t index,Block_Types expected,Edit&& edit) {
        if(m_mode==Game_Mode::Creative)return std::forward<Edit>(edit)();
        auto* slot=get_panel_slot_mutable(index);
        if(!slot||slot->type!=expected||slot->is_empty()||expected==Block_Types::Air)return false;
        if(!std::forward<Edit>(edit)())return false;
        if(--slot->count==0)*slot={};
        return true;
    }
    template<class Edit>
    bool place_selected_coffer(Edit&& edit) {
        auto& slot=m_hotbar[static_cast<size_t>(m_selected_index)];
        if(slot.type!=Block_Types::Rift_Coffer||slot.count!=1)return false;
        if(!std::forward<Edit>(edit)(slot))return false;
        // A filled creative item is still finite; never copy its contents.
        if(m_mode!=Game_Mode::Creative||slot.coffer)slot={};
        return true;
    }
    // Боеприпас из инвентаря, но оружие обязано оставаться в выбранном слоте.
    // Публикация снаряда должна обладать строгой гарантией отказа до commit.
    template<class Edit>
    bool use_ammo_after_commit(Block_Types weapon, Block_Types ammo, Edit&& edit) {
        if (!has_selected_resource(weapon) || ammo == Block_Types::Air || ammo == weapon) return false;
        if (m_mode == Game_Mode::Creative) return std::forward<Edit>(edit)();
        if (!has_resource(ammo)) return false;
        if (!std::forward<Edit>(edit)()) return false;
        remove_resource(ammo, 1);
        return true;
    }
    // An item in hand authorizes one unit of plain fuel from owned storage.
    // Equipment/offhand/cursor and modified stacks are never a fuel source.
    template<class Edit>
    bool use_plain_fuel_after_commit(Block_Types held,Block_Types fuel,Edit&& edit) {
        if(m_mode!=Game_Mode::Survival||fuel==Block_Types::Air||fuel==held||
           !has_selected_resource(held))return false;
        auto* slot=plain_owned_fuel(fuel);
        if(!slot||!std::forward<Edit>(edit)())return false;
        if(--slot->count==0)*slot=Item_Stack{};
        return true;
    }
    template<class Accept,class Edit>
    bool use_first_ammo_after_commit(Block_Types weapon,Block_Types fallback,Accept&& accept,Edit&& publish){
        return ammunition_transaction<false>(weapon,fallback,accept,publish);
    }
    // Publish shot and recovery disposition together before touching its owner.
    template<class Accept,class Edit>
    bool use_bow_ammo_after_commit(Accept&& accept,Edit&& publish){
        return ammunition_transaction<true>(Block_Types::Bow,Block_Types::Arrow,accept,publish);
    }
    bool has_resource(Block_Types type, int amount = 1) const;
    // Committed personal inventory only. The transient crafting grid, cursor
    // and open container previews are not inventory acquisition events.
    template<class Visit> void for_each_owned_stack(Visit&& visit) const {
        for(const auto& stack:m_hotbar)if(!stack.is_empty())visit(stack);
        for(const auto& stack:m_storage)if(!stack.is_empty())visit(stack);
        if(!m_offhand.is_empty())visit(m_offhand);
        for(const auto& stack:m_armor)if(!stack.is_empty())visit(stack);
    }
    bool remove_resource(Block_Types type, int amount = 1);
    // Синхронный обмен обычных ресурсов: план всех 36 слотов, затем фиксация
    // без копирования имён, палитры, курсоров или выделения памяти.
    enum class Exchange_Result { Success, Invalid, Insufficient, Full, Rejected };
    // Optional synchronous diagnostic hook, called before the no-throw commit.
    // Empty snapshots report capture failure; diagnostics never veto gameplay.
    using Exchange_Observer = void(*)(void*,std::string_view,std::string_view) noexcept;
    // A world edit may veto a ready inventory plan. It runs synchronously on
    // the owner before the no-throw inventory commit and must not change inventory.
    using Exchange_Commit = bool(*)(void*) noexcept;
    Exchange_Result exchange_resources(Block_Types cost, int cost_count,
                                       Block_Types result, int result_count,
                                       Exchange_Observer observer=nullptr, void* context=nullptr,bool selected_only=false,
                                       Exchange_Commit world_edit=nullptr, void* world_context=nullptr);
    Exchange_Result exchange_resources(Block_Types cost, int cost_count,
                                       const Item_Stack& result,
                                       Exchange_Observer observer=nullptr, void* context=nullptr,bool selected_only=false,
                                       Exchange_Commit world_edit=nullptr, void* world_context=nullptr,
                                       Block_Types extra_cost=Block_Types::Air,int extra_count=0);

    Exchange_Result exchange_trade_inputs(Block_Types cost,int cost_count,const Item_Stack& output,
        Block_Types extra_cost,int extra_count,bool shift_output,
        Exchange_Observer observer=nullptr,void* context=nullptr,
        Exchange_Commit prepare=nullptr,void* prepare_context=nullptr);


private:
    Item_Stack* plain_owned_fuel(Block_Types fuel) noexcept;
    template<bool Player_Bow,class Accept,class Edit>
    bool ammunition_transaction(Block_Types weapon,Block_Types fallback,Accept& accept,Edit& publish){
        if(!has_selected_resource(weapon))return false;
        Item_Stack* ammo=nullptr;
        auto choose=[&](Item_Stack& slot){if(!ammo&&!slot.is_empty()&&accept(slot.type))ammo=&slot;};
        choose(m_offhand);
        for(auto& slot:m_hotbar)choose(slot);
        for(auto& slot:m_storage)choose(slot);
        if(!ammo&&m_mode!=Game_Mode::Creative)return false;
        try{
            Item_Stack shot=ammo?*ammo:Item_Stack{fallback,1};shot.count=1;
            if constexpr(Player_Bow){
                const bool retained=ammo&&m_mode==Game_Mode::Survival&&plain_bow_arrow(shot)&&selected_second_flight();
                if(!publish(shot,retained))return false;
                if(retained)return true;
            }else if(!publish(shot))return false;
            if(ammo&&m_mode==Game_Mode::Survival&&--ammo->count==0)*ammo={};
            return true;
        }catch(const std::bad_alloc&){return false;}
    }
    static bool plain_bow_arrow(const Item_Stack& shot) noexcept;
    bool selected_second_flight() const;
    Game_Mode m_mode = Game_Mode::Creative;
    int m_experience = 0;
    int m_selected_index = 0; // Индекс активного слота хотбара
    Item_Stack m_carried;     // Стак на курсоре, пока открыта панель инвентаря
    Item_Stack m_pending_container_return; // один сохраняемый остаток закрытого контейнера
    bool m_carried_infinite = false; // курсор взят из палитры Creative (бесконечный запас)
    size_t m_creative_page = 0;
    size_t m_creative_category = 0;
    std::array<std::vector<Block_Types>, k_creative_category_count> m_creative_sections;

    // Палитра Creative (только для отображения и бесконечного источника)
    std::vector<Block_Types> m_all_blocks;      // Все зарегистрированные блоки, кроме Air

    // Реальный инвентарь — общий для Creative и Survival
    static constexpr size_t k_storage_size = k_panel_storage_slots; // 3x9 верхних строк
    static constexpr int k_max_stack = 64;                // как в Minecraft
    std::vector<Item_Stack> m_hotbar;   // k_hotbar_size
    std::vector<Item_Stack> m_storage;  // k_storage_size
    Item_Stack m_craft_grid[k_craft_size];       // сетка крафта 2x2 в окне инвентаря
    Item_Stack m_offhand{};
    std::array<Item_Stack, k_amulet_count> m_amulets{}; // Два отдельных слота, не часть нагрудника.
    std::array<Item_Stack, k_armor_count> m_armor{}; // надетая броня (Survival)

    // Блок, который должен показываться в слоте панели index для Creative
    // (с учётом текущей страницы). Air — слот за пределами списка блоков.
    Block_Types creative_block_at(size_t panel_index) const;

    // Клик курсором из бесконечной палитры по реальному слоту: копия, ничего не теряя.
    void place_infinite(Item_Stack& slot, bool right);
    static void left_click_stack(Item_Stack& slot, Item_Stack& carried);
    static void right_click_stack(Item_Stack& slot, Item_Stack& carried);

    void return_stack_to_inventory(Item_Stack& stack);
    int insert_stack(const Item_Stack& stack, bool exact);
    static void consume_from(std::vector<Item_Stack>& slots, Block_Types type, int& remaining);
};

#endif //OPTICRAFT_INVENTORY_H
