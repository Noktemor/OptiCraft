//
// Created by noktemor on 26.08.2026.
//

#ifndef OPTICRAFT_INVENTORY_H
#define OPTICRAFT_INVENTORY_H

#include <array>
#include <vector>
#include <string>
#include <string_view>
#include <cstdint>
#include <utility>
#include <memory>
#include "world/blocks/Block_Types.h"
#include "utils/text/Utf8.h"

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
    bool is_empty() const { return count <= 0 || type == Block_Types::Air; }
};

inline bool valid_survey_ref(const Item_Stack& s) noexcept{
    if(s.type==k_filled_survey_map)return s.count==1&&s.survey_id>0&&s.survey_id<=k_max_survey_ref;
    return s.survey_id==0;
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
    if(type==Block_Types::Sun_Halo||type==Block_Types::Moon_Amulet||type==Block_Types::Moon_Mantle||type==Block_Types::Thorn_Crown||type==k_life_charm_item||type==k_blank_survey_map||type==k_filled_survey_map)return 1;
    if(type==Block_Types::Rift_Mist_Flask||(type>=Block_Types::Lingering_First&&type<=Block_Types::Lingering_Last))return 1;
    if(type==Block_Types::Iron_Bucket)return 16;
    if(type==Block_Types::Milk_Bucket||type==Block_Types::Water_Bucket||type==Block_Types::Lava_Bucket)return 1;
    return type == Block_Types::Rift_Coffer || type == Block_Types::Enchanted_Book || type == Block_Types::Mob_Name_Tag || get_block_props(type).max_durability > 0 ? 1 : 64;
}

namespace World_Transaction { struct Inventory_Codec; }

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
    static constexpr size_t k_craft_size = 4;
    Item_Stack get_craft_slot(size_t index) const;
    bool prepare_craft_grid(const std::array<Block_Types,k_craft_size>& types);
    Item_Stack peek_craft_output() const;
    void click_craft_slot(size_t index, bool right = false);
    void click_craft_output();
    // Быстрый перенос Shift+ЛКМ (Survival): хранилище <-> хотбар, ячейка сетки -> в сумку,
    // результат крафта -> крафтит сколько влезет.
    void quick_move_panel(size_t index);
    void quick_move_craft_slot(size_t index);
    void quick_craft_output();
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
    // Очки защиты надетой брони (сумма по надетым деталям).
    int armor_points() const;
    // Износ брони от удара: каждая надетая деталь теряет amount прочности, сломанная пропадает.
    void damage_armor(int amount = 1);
    void wear_airfoil(int amount);

    // Прямой доступ к реальному слоту панели (nullptr вне диапазона) — для контейнеров.
    Item_Stack* get_panel_slot_mutable(size_t index);
    // Вернуть содержимое сетки в инвентарь (при закрытии окна).
    void return_craft_to_inventory();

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
    // Курсор контейнера остаётся единственным владельцем стака.
    void click_external_cursor(size_t index, Item_Stack& cursor, bool right);
    static void click_stacks(Item_Stack& slot, Item_Stack& cursor, bool right);
    // Предмет в активном слоте хотбара (Survival; в Creative — пустой).
    Item_Stack get_selected_stack() const;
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
    bool spend_levels(int amount) noexcept;
    int total_enchant_protection() const;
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
    template<class Accept,class Edit>
    bool use_first_ammo_after_commit(Block_Types weapon,Block_Types fallback,Accept&& accept,Edit&& publish){
        if(!has_selected_resource(weapon))return false;
        Item_Stack* ammo=nullptr;
        auto choose=[&](Item_Stack& slot){if(!ammo&&!slot.is_empty()&&accept(slot.type))ammo=&slot;};
        choose(m_offhand);
        for(auto& slot:m_hotbar)choose(slot);
        for(auto& slot:m_storage)choose(slot);
        if(!ammo&&m_mode!=Game_Mode::Creative)return false;
        try{
            Item_Stack shot=ammo?*ammo:Item_Stack{fallback,1};shot.count=1;
            if(!publish(shot))return false;
            if(ammo&&m_mode==Game_Mode::Survival&&--ammo->count==0)*ammo={};
            return true;
        }catch(const std::bad_alloc&){return false;}
    }
    bool has_resource(Block_Types type, int amount = 1) const;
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


private:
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
