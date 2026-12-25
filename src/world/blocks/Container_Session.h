//
// Container_Session — открытая на экране "начинка" одного блока-контейнера (сундук/
// печь/верстак): курсор-стак + логика клика, которая двигает предметы между
// Block_Entity::slots и Inventory (хотбар игрока), по той же модели "курсор
// подхватывает/кладёт/сливает стак", что и Inventory::click_panel_slot — которую
// сессия использует напрямую через Inventory::click_external_cursor, без
// временной второй копии курсора.
//
// Расклад слотов для click_slot(index):
//   [0, container_slot_count)                — слоты самого контейнера
//   [container_slot_count, +hotbar_size)      — хотбар игрока
//   для верстака отдельно: container_slot_count == 9 (сетка), а результат крафта —
//   ВИРТУАЛЬНЫЙ слот сразу после сетки (см. get_output_slot_index), в Block_Entity
//   не хранится и считается на лету через Recipe_Registry.
//
#ifndef OPTICRAFT_CONTAINER_SESSION_H
#define OPTICRAFT_CONTAINER_SESSION_H

#include <algorithm>
#include <array>
#include <utility>
#include <new>
#include <cstdint>
#include <cassert>
#include "world/blocks/Block_Entity.h"
#include "world/crafting/Recipe.h"
#include "world/crafting/Item_Craft_Transform.h"
#include "world/crafting/Smelting.h"
#include "world/crafting/Infusion.h"
#include "world/enchanting/Enchanting.h"
#include "world/enchanting/Fading_Trace.h"
#include "world/enchanting/Anvil.h"
#include "world/blocks/Cake_Rules.h"
#include "world/crafting/Document_Copy.h"
#include "world/survey/Survey_Enlarge.h"
#include "entities/player/Inventory.h"
#include "entities/player/Item_Stack_Transfer.h"

class Container_Session {
public:
    void open(Block_Entity& entity) {
        m_entity = &entity;
        m_anvil_name.reset();
        invalidate_anvil_display();
        m_survey_display.clear();
    }

    // Не очищать источник, пока остаток не принят инвентарём или его резервом.
    bool close(Inventory& inventory) {
        if (!inventory.return_container_cursor(m_carried)) return false;
        detach_owner();
        return true;
    }

    // Владелец уже исчез: не обращаемся к нему, но курсор остаётся у игрока
    // до переноса в инвентарь или его сохраняемый резерв.
    void detach_owner() noexcept {
        m_entity=nullptr;
        m_anvil_name.reset();
        invalidate_anvil_display();
        m_survey_display.clear();
    }
    bool has_detached_cursor() const noexcept { return !m_entity&&!m_carried.is_empty(); }

    bool is_open() const { return m_entity != nullptr; }
    const Block_Entity* get_entity() const { return m_entity; }
    Block_Entity* get_entity_mutable() { return m_entity; }
    Block_Entity_Type get_type() const { return m_entity ? m_entity->type : Block_Entity_Type::None; }
    size_t get_container_slot_count() const { return m_entity ? m_entity->slots.size() : 0; }

    // Верстак: виртуальный слот результата крафта (k_output_slot) — не входит
    // в get_container_slot_count(), рисуется/кликается отдельно вызывающим кодом (Game).
    bool has_output_slot() const { return m_entity && m_entity->type == Block_Entity_Type::Crafting_Table; }
    // Особый индекс-маркер, а не "следующий после сетки": иначе он совпал бы с первым
    // слотом хотбара в раскладке click_slot (там хотбар идёт сразу за слотами контейнера).
    static constexpr size_t k_output_slot = static_cast<size_t>(-1);
    size_t get_output_slot_index() const { return k_output_slot; }

    bool assembler_disabled(size_t index) const {return m_entity&&m_entity->assembler_disabled(index);}
    Item_Stack get_container_slot(size_t index) const {
        if (!m_entity || index >= m_entity->slots.size()) return {};
        return m_entity->slots[index];
    }

    // Только для верстака: что получится, если скрафтить прямо сейчас (для превью
    // в HUD, до фактического клика) — пусто, если рецепт не подобрался.
    Item_Stack peek_crafting_output(Recipe_Craft_Policy policy={}) const {
        if (!has_output_slot()) return {};
        if(auto dye=Item_Craft_Transform::plan(m_entity->slots))return std::move(*dye);
        if(const auto copy=Document_Copy::plan(m_entity->slots))return Document_Copy::output(m_entity->slots,*copy);
        const Recipe* recipe = find_matching_recipe();
        if (!recipe||!policy.permits(recipe)) return {};
        return Item_Stack{ recipe->output_type, recipe->output_count };
    }

    bool has_survey_enlarge_pattern() const noexcept {
        return has_output_slot()&&Survey_Enlarge::ingredients(m_entity->slots);
    }
    Item_Stack survey_enlarge_preview(const Survey_Map::Store& maps,unsigned dim) const {
        return has_output_slot()?Survey_Enlarge::preview(m_entity->slots,maps,dim):Item_Stack{};
    }
    uint64_t remember_survey_enlarge(const Survey_Map::Store& maps,unsigned dim) {
        return has_output_slot()?m_survey_display.remember(m_entity->slots,maps,dim):0;
    }
    uint32_t take_survey_enlarge(Survey_Map::Store& maps,unsigned dim,Inventory& bag,bool shift,uint64_t token) {
        return has_output_slot()?m_survey_display.take(m_entity->slots,maps,dim,m_carried,bag,shift,token):0;
    }

    Anvil::Offer anvil_offer() const {
        if (!m_entity || m_entity->type!=Block_Entity_Type::Anvil || m_entity->slots.size()!=2) return {};
        return Anvil::offer(m_entity->slots[0],m_entity->slots[1],m_anvil_name);
    }
    void set_anvil_name(const std::string& name){
        auto prepared=sanitize_item_name(name);
        if (m_anvil_name && *m_anvil_name==prepared) return;
        m_anvil_name=std::move(prepared);
        invalidate_anvil_display();
    }
    const std::optional<std::string>& anvil_name()const{return m_anvil_name;}
    // Снимок всех данных входа и имени; в очередь UI передаётся только номер.
    uint64_t remember_anvil_display() {
        if (!valid_anvil()) {invalidate_anvil_display();return 0;}
        if (anvil_display_matches()) return m_anvil_display_token;
        try {
            Anvil_Display prepared{m_entity->slots[0],m_entity->slots[1],m_anvil_name};
            m_anvil_display=std::move(prepared);
            if (++m_anvil_display_token==0) ++m_anvil_display_token;
            return m_anvil_display_token;
        } catch (const std::bad_alloc&) {
            invalidate_anvil_display();
            return 0;
        }
    }
    bool take_displayed_anvil_output(Inventory& inventory,bool quick,uint64_t token,int hotbar=-1) {
        if (!token || token!=m_anvil_display_token || !anvil_display_matches()) return false;
        return take_anvil_output(inventory,quick,hotbar);
    }
    bool take_anvil_output(Inventory& inventory,bool quick,int hotbar=-1) {
        if (!valid_anvil() || (!quick&&!m_carried.is_empty())) return false;
        const bool creative=inventory.get_mode()==Game_Mode::Creative;
        try {
            auto o=anvil_offer();
            const auto& input=m_entity->slots[0];
            const bool whole_stack_rename=o.rename_only&&o.donor_count==0&&m_entity->slots[1].is_empty()&&
                Anvil::ordinary_stack_rename_target(input)&&Anvil::ordinary_stack_rename_target(o.result)&&
                o.result.type==input.type&&o.result.count==input.count;
            if(!o.payable(inventory.xp_level(),creative) || (Anvil::ordinary_stack_rename_target(input)?!whole_stack_rename:o.result.count!=1) || o.donor_count<0 ||
                (o.donor_count>0 && (m_entity->slots[1].is_empty() || m_entity->slots[1].count<o.donor_count))) return false;
            // После успешной выдачи остаются только гарантированные операции владельца симуляции.
            if(hotbar>=0){if(has_carried()||!inventory.try_add_hotbar_exact(size_t(hotbar),o.result))return false;}
            else if(quick){if(!inventory.try_add_stack_exact(o.result))return false;}
            else m_carried=std::move(o.result);
            if(!creative){const bool paid=inventory.spend_levels(o.cost);assert(paid);(void)paid;}
            m_entity->slots[0]={};
            if (o.donor_count>0) {
                auto& donor=m_entity->slots[1];
                donor.count-=o.donor_count;if(donor.count==0)donor={};
            }
            m_anvil_name.reset();
            invalidate_anvil_display();
            return true;
        } catch (const std::bad_alloc&) { return false; }
    }
    Item_Stack get_carried() const { return m_carried; }
    bool has_carried() const { return !m_carried.is_empty(); }
    // An accepted click transferred this actual stack to the player,
    // including when the former container has since been detached.
    bool retire_fading_cursor_after_death() noexcept { return Fading_Trace::erase_owned(m_carried); }
    Item_Stack* death_cursor()noexcept{return &m_carried;}

    // index — как описано в комментарии класса. paired — вторая половина двойного
    // сундука (см. Chunk_Manager::get_paired_block_entity), может быть nullptr.
    void click_slot(size_t index, Inventory& inventory, Block_Entity* paired = nullptr, bool right = false,
                    Recipe_Craft_Notice notice={}) {
        if (!m_entity) return;
        if (paired == m_entity) paired = nullptr;

        const size_t own_count = m_entity->slots.size();
        const size_t paired_count = paired ? paired->slots.size() : 0;

        if (m_entity->type==Block_Entity_Type::Anvil && index==k_output_slot) {take_anvil_output(inventory,false);return;}
        if (has_output_slot() && index == get_output_slot_index()) {
            click_crafting_output(notice);
            return;
        }

        if (index < own_count) {
            if(m_entity->type==Block_Entity_Type::Copper_Assembler&&index<9){
                if(right&&m_carried.is_empty()&&m_entity->slots[index].is_empty()){
                    m_entity->assembler_mask^=uint16_t(1u<<index);
                    return;
                }
                if(m_entity->assembler_disabled(index))return;
            }
            if(m_entity->type==Block_Entity_Type::Rift_Coffer&&m_carried.type==Block_Types::Rift_Coffer)return;
            if (m_entity->type==Block_Entity_Type::Anvil && !valid_anvil()) return;
            if(m_entity->type==Block_Entity_Type::Anvil&&!m_carried.is_empty()&&!(index==0?Anvil::target(m_carried):Anvil::donor(m_carried)))return;
            if (m_entity->type == Block_Entity_Type::Enchanting_Table && !m_carried.is_empty()) {
                if (index==0 && !Enchanting::supports(Enchanting::Kind::Unbreaking,m_carried)) {
                    if(m_carried.type!=Block_Types::Book||!right||!m_entity->slots[0].is_empty())return;
                }
                if (index==0 && m_carried.type==Block_Types::Book && m_entity->slots[0].type==Block_Types::Book) return;
                if (index==1 && m_carried.type!=Block_Types::Lapis_Lazuli) return;
            }
            if (m_entity->type == Block_Entity_Type::Infusion_Station && !m_carried.is_empty()) {
                if(!Infusion::accepts(index,m_carried.type))return;
                if(std::find(Infusion::vessels.begin(),Infusion::vessels.end(),index)!=Infusion::vessels.end()){
                    auto& bottle=m_entity->slots[index];
                    if(bottle.is_empty()){
                        auto one=m_carried;one.count=1;bottle=std::move(one);
                        if(--m_carried.count<=0)m_carried={};
                    }else if(!right&&m_carried.count==1)std::swap(bottle,m_carried);
                    return;
                }
            }
            if (m_entity->type == Block_Entity_Type::Furnace) {
                // Выход печи — только забрать: класть туда руками нельзя (как в Minecraft).
                if (index == Block_Entity_Slots::furnace_output && !m_carried.is_empty()) {
                    return;
                }
                if(index==Block_Entity_Slots::furnace_fuel&&!m_carried.is_empty()){
                    // Пустое ведро служит ёмкостью для мокрой губки, а не топливом.
                    if(m_carried.type==Block_Types::Iron_Bucket){
                        auto& fuel=m_entity->slots[index];
                        if(fuel.is_empty()){
                            auto one=m_carried;one.count=1;fuel=std::move(one);
                            if(--m_carried.count<=0)m_carried={};
                        }
                        return;
                    }
                    if(Smelting_Registry::get_instance().get_fuel_time(m_carried.type)<=0.0f)return;
                }
            }
            click_container_slot(m_entity->slots[index], right);
            if(m_entity->type==Block_Entity_Type::Anvil){if(index==0)m_anvil_name.reset();invalidate_anvil_display();}
            return;
        }
        index -= own_count;

        if (paired && index < paired_count) {
            click_container_slot(paired->slots[index], right);
            return;
        }
        if (paired) index -= paired_count;

        // Дальше — слоты игрока: полная панель 0..35 (27 хранилище + 9 хотбар),
        // тот же индекс, что у Inventory::click_panel_slot. Инвентарь один для обоих режимов.
        if (index >= Inventory::k_panel_slot_count) return;

        inventory.click_external_cursor(index, m_carried, right);
    }

    bool take_crafting_hotbar(Inventory& inventory,size_t hotbar,Recipe_Craft_Notice notice={}){
        if(!has_output_slot()||has_carried()||inventory.has_carried_stack()||hotbar>=Inventory::k_hotbar_size)return false;
        return commit_crafting_output(notice,[&](Item_Stack&& result){return inventory.try_add_hotbar_exact(hotbar,result);});
    }

    // Only ordinary owned slots can participate in a collect gesture. In
    // particular, do not bypass payment/XP for computed or furnace outputs,
    // or editing constraints of specialized interfaces.
    static bool collect_owner(Block_Entity_Type type) noexcept {
        using E=Block_Entity_Type;
        switch(type){
            case E::Chest:case E::Signal_Chest:case E::Hopper:
            case E::Copper_Dispenser:case E::Copper_Dropper:case E::Copper_Assembler:
            case E::Crafting_Table:case E::Anchor_Vault:case E::Rift_Coffer:
            case E::Pack_Donkey:case E::Pack_Llama:return true;
            default:return false;
        }
    }
    Item_Stack* collect_source(size_t index,Inventory& inventory,Block_Entity* paired=nullptr) noexcept {
        if(!m_entity||!collect_owner(m_entity->type)||inventory.get_mode()!=Game_Mode::Survival||index==k_output_slot)return nullptr;
        if(paired==m_entity||!paired||!shared_chest_entity(m_entity->type)||paired->type!=m_entity->type)paired=nullptr;
        const auto own=m_entity->slots.size(),other=paired?paired->slots.size():0;
        if(index<own)return m_entity->assembler_disabled(index)?nullptr:&m_entity->slots[index];
        if(index<own+other)return &paired->slots[index-own];
        return inventory.get_panel_slot_mutable(index-own-other);
    }
    int collect_matching_owned(Inventory& inventory,Block_Entity* paired=nullptr){
        if(!m_entity||!collect_owner(m_entity->type)||inventory.get_mode()!=Game_Mode::Survival||m_carried.is_empty()||inventory.has_carried_stack())return 0;
        if(paired==m_entity||!paired||!shared_chest_entity(m_entity->type)||paired->type!=m_entity->type)paired=nullptr;
        try{
            std::vector<Item_Stack*> sources;
            const size_t count=m_entity->slots.size()+(paired?paired->slots.size():0)+Inventory::k_panel_slot_count;
            sources.reserve(count);
            for(size_t i=0;i<count;++i)if(auto* s=collect_source(i,inventory,paired))sources.push_back(s);
            return Item_Stack_Transfer::collect_matching(sources,m_carried);
        }catch(const std::bad_alloc&){return 0;} // No debit until all sources are staged.
    }

    Item_Stack* drag_target(size_t index,Inventory& inventory,Block_Entity* paired=nullptr) noexcept{
        if(!m_entity||inventory.has_carried_stack()||m_carried.is_empty())return nullptr;
        // Coffer contents can never contain another coffer; the player's own
        // slots in the same panel still accept the genuine cursor.
        if(m_entity->type==Block_Entity_Type::Rift_Coffer&&index<m_entity->slots.size()&&m_carried.type==Block_Types::Rift_Coffer)return nullptr;
        auto* s=collect_source(index,inventory,paired);
        return Item_Stack_Transfer::can_distribute(m_carried,s)?s:nullptr;
    }
    Item_Stack_Transfer::Distribution plan_drag(std::span<const size_t> order,Inventory& inventory,Block_Entity* paired,bool right){
        return Item_Stack_Transfer::plan_distribution(order,m_carried,right,[&](size_t i){return drag_target(i,inventory,paired);});
    }
    int distribute_owned(std::span<const size_t> order,Inventory& inventory,Block_Entity* paired,bool right){
        const auto p=plan_drag(order,inventory,paired,right);
        return Item_Stack_Transfer::commit_distribution(p,m_carried,[&](size_t i){return drag_target(i,inventory,paired);});
    }

    // Number keys exchange two real owners; computed recipe/anvil outputs
    // are not storage slots and remain on their existing transaction path.
    bool swap_hotbar(size_t index,Inventory& inventory,size_t hotbar,Block_Entity* paired=nullptr){
        if(!m_entity||has_carried()||hotbar>=Inventory::k_hotbar_size||inventory.has_carried_stack()||
           index==k_output_slot)return false;
        if(paired==m_entity)paired=nullptr;
        const size_t own=m_entity->slots.size(),other=paired?paired->slots.size():0;
        if(index>=own+other)return inventory.swap_hotbar(Inventory::Hotbar_Target::Panel,index-own-other,hotbar);
        Block_Entity* owner=index<own?m_entity:paired;
        const size_t local=index<own?index:index-own;
        if(!owner||local>=owner->slots.size())return false;
        const auto incoming=inventory.get_hotbar_slot(hotbar);
        using E=Block_Entity_Type;using B=Block_Types;
        switch(owner->type){
            case E::Chest:case E::Signal_Chest:case E::Hopper:
            case E::Copper_Dispenser:case E::Copper_Dropper:case E::Crafting_Table:
            case E::Anchor_Vault:case E::Pack_Donkey:case E::Pack_Llama:break;
            case E::Rift_Coffer:
                if(incoming.type==B::Rift_Coffer)return false;
                break;
            case E::Copper_Assembler:
                if(owner->assembler_disabled(local))return false;
                break;
            case E::Anvil:
                if(!valid_anvil()||(!incoming.is_empty()&&!(local==0?Anvil::target(incoming):Anvil::donor(incoming))))return false;
                break;
            case E::Enchanting_Table:
                if(!incoming.is_empty()&&((local==0&&!Enchanting::supports(Enchanting::Kind::Unbreaking,incoming))||
                   (local==1&&incoming.type!=B::Lapis_Lazuli)))return false;
                break;
            case E::Infusion_Station:
                if(!incoming.is_empty()&&(!Infusion::accepts(local,incoming.type)||
                   (std::find(Infusion::vessels.begin(),Infusion::vessels.end(),local)!=Infusion::vessels.end()&&incoming.count!=1)))return false;
                break;
            case E::Furnace:
                if(local==Block_Entity_Slots::furnace_output&&!incoming.is_empty())return false;
                if(local==Block_Entity_Slots::furnace_fuel&&!incoming.is_empty()&&
                    (incoming.type==B::Iron_Bucket?incoming.count!=1:Smelting_Registry::get_instance().get_fuel_time(incoming.type)<=0.f))return false;
                break;
            default:return false; // other specialized displays are not generic slots
        }
        if(!inventory.swap_hotbar_external(owner->slots[local],hotbar))return false;
        if(owner->type==E::Anvil){if(local==0)m_anvil_name.reset();invalidate_anvil_display();}
        return true;
    }

    // Shift+ЛКМ: из контейнера — в сумку игрока, из сумки — в контейнер (оба режима).
    // index — как в click_slot.
    void quick_move(size_t index, Inventory& inventory, Block_Entity* paired = nullptr,
                    Recipe_Craft_Notice notice={}) {
        if (!m_entity) return;
        if (paired == m_entity) paired = nullptr;

        if (m_entity->type==Block_Entity_Type::Anvil && index==k_output_slot) {take_anvil_output(inventory,true);return;}
        if (has_output_slot() && index == get_output_slot_index()) {
            for (int guard = 0; guard < 64; ++guard) {
                if(auto dye=Item_Craft_Transform::plan(m_entity->slots)){
                    if(!inventory.try_add_stack_exact(*dye))return;
                    Item_Craft_Transform::pay(m_entity->slots);return;
                }
                if(const auto copy=Document_Copy::plan(m_entity->slots)){
                    const auto result=Document_Copy::output(m_entity->slots,*copy);
                    if(result.is_empty()||!inventory.try_add_stack_exact(result))return;
                    Document_Copy::pay(m_entity->slots,*copy);
                    continue;
                }
                const Recipe* recipe = find_matching_recipe();
                if (!recipe||!notice.policy.permits(recipe)) return;
                if (!inventory.try_add_stack_exact({recipe->output_type, recipe->output_count})) return;
                Cake_Rules::pay_grid(recipe->output_type,m_entity->slots);
                notice(recipe);
            }
            return;
        }

        const size_t own_count = m_entity->slots.size();
        const size_t paired_count = paired ? paired->slots.size() : 0;

        if (index < own_count + paired_count) {
            Item_Stack& slot = index < own_count ? m_entity->slots[index] : paired->slots[index - own_count];
            if (slot.is_empty()) return;
            const int added = inventory.try_add_stack(slot);
            slot.count -= added;
            if (slot.count <= 0) slot = Item_Stack{};
            if(m_entity->type==Block_Entity_Type::Anvil&&added>0){if(index==0)m_anvil_name.reset();invalidate_anvil_display();}
            return;
        }

        Item_Stack* source = inventory.get_panel_slot_mutable(index - own_count - paired_count);
        if (!source || source->is_empty()) return;
        if(m_entity->type==Block_Entity_Type::Rift_Coffer&&source->type==Block_Types::Rift_Coffer)return;

        // Куда можно класть: печь — топливо или вход; остальные — любые слоты.
        std::vector<Item_Stack*> targets;
        if(m_entity->type==Block_Entity_Type::Anvil) {
            if (!valid_anvil()) return;
            auto& a=m_entity->slots[0];auto& b=m_entity->slots[1];
            if(a.is_empty()&&Anvil::target(*source)){a=std::move(*source);*source={};m_anvil_name.reset();invalidate_anvil_display();return;}
            if(!Anvil::donor(*source))return;
            if(b.is_empty()){b=std::move(*source);*source={};invalidate_anvil_display();}
            else if(Anvil::material(source->type)&&Item_Stack_Transfer::same(b,*source)){const int n=std::min(source->count,std::max(0,max_stack_for(b.type)-b.count));b.count+=n;source->count-=n;if(source->count<=0)*source={};if(n>0)invalidate_anvil_display();}
            return;
        }
        if (m_entity->type == Block_Entity_Type::Enchanting_Table) {
            if(source->type==Block_Types::Book){if(m_entity->slots[0].is_empty()){auto prepared=*source;prepared.count=1;m_entity->slots[0]=std::move(prepared);if(--source->count<=0)*source={};}return;}
            if (source->type==Block_Types::Lapis_Lazuli) targets.push_back(&m_entity->slots[1]);
            else if (Enchanting::supports(Enchanting::Kind::Unbreaking,*source)) targets.push_back(&m_entity->slots[0]);
            else return;
        } else if (m_entity->type == Block_Entity_Type::Infusion_Station) {
            if(Infusion::batch_layout(*m_entity)&&Infusion::fuel(source->type))
                targets.push_back(&m_entity->slots[Block_Entity_Slots::infusion_fuel]);
            else if(Infusion::batch_layout(*m_entity)&&Infusion::vessel(source->type)&&source->type!=Block_Types::Alchemy_Base){
                std::array<Item_Stack,3> staged{};
                unsigned count=0;
                for(std::size_t i=0;i<Infusion::vessels.size()&&int(count)<source->count;++i){
                    if(!m_entity->slots[Infusion::vessels[i]].is_empty())continue;
                    staged[i]=*source;staged[i].count=1;++count;
                }
                for(std::size_t i=0;i<staged.size();++i)if(!staged[i].is_empty())
                    m_entity->slots[Infusion::vessels[i]]=std::move(staged[i]);
                source->count-=count;if(source->count<=0)*source={};
                return;
            }else if(Infusion::base(source->type))targets.push_back(&m_entity->slots[Block_Entity_Slots::infusion_legacy]);
            else if(Infusion::reagent(source->type))targets.push_back(&m_entity->slots[Block_Entity_Slots::infusion_reagent]);
            else return;
        } else if (m_entity->type == Block_Entity_Type::Furnace) {
            const bool fuel = Smelting_Registry::get_instance().get_fuel_time(source->type) > 0.0f;
            targets.push_back(&m_entity->slots[fuel ? Block_Entity_Slots::furnace_fuel : Block_Entity_Slots::furnace_input]);
        } else {
            for(size_t i=0;i<m_entity->slots.size();++i)
                if(!m_entity->assembler_disabled(i))targets.push_back(&m_entity->slots[i]);
            if (paired) for (Item_Stack& s : paired->slots) targets.push_back(&s);
        }
        const int added = Item_Stack_Transfer::insert(targets, *source);
        source->count -= added;
        if (source->count <= 0) *source = Item_Stack{};
    }

private:
    Block_Entity* m_entity = nullptr;
    Item_Stack m_carried;
    Survey_Enlarge::Displayed_Offer m_survey_display;
    std::optional<std::string> m_anvil_name;
    struct Anvil_Display { Item_Stack input, donor; std::optional<std::string> name; };
    std::optional<Anvil_Display> m_anvil_display;
    uint64_t m_anvil_display_token=0;
    bool valid_anvil() const noexcept {return m_entity && m_entity->type==Block_Entity_Type::Anvil && m_entity->slots.size()==2;}
    void invalidate_anvil_display() noexcept {m_anvil_display.reset();}
    bool anvil_display_matches() const noexcept {
        if (!valid_anvil() || !m_anvil_display) return false;
        const auto& a=m_entity->slots[0];const auto& b=m_entity->slots[1];
        return a.count==m_anvil_display->input.count && b.count==m_anvil_display->donor.count &&
            Item_Stack_Transfer::same(a,m_anvil_display->input) && Item_Stack_Transfer::same(b,m_anvil_display->donor) &&
            m_anvil_name==m_anvil_display->name;
    }

    void click_container_slot(Item_Stack& slot, bool right = false) {
        Inventory::click_stacks(slot, m_carried, right);
    }

    const Recipe* find_matching_recipe() const {
        if (!m_entity || m_entity->slots.size() != 9) return nullptr;
        std::array<Item_Stack, 9> grid{};
        for (size_t i = 0; i < 9; ++i) grid[i] = m_entity->slots[i];
        const auto* recipe=Recipe_Registry::get_instance().match(grid);
        return recipe&&Cake_Rules::valid_grid(recipe->output_type,grid)?recipe:nullptr;
    }

    template<class Accept>
    bool commit_crafting_output(Recipe_Craft_Notice notice,Accept&& accept){
        const auto dye=Item_Craft_Transform::plan(m_entity->slots);
        const auto copy=dye?std::nullopt:Document_Copy::plan(m_entity->slots);
        const Recipe* recipe=(copy||dye)?nullptr:find_matching_recipe();
        if((!copy&&!recipe&&!dye)||!notice.policy.permits(recipe))return false;
        Item_Stack result=dye?*dye:copy?Document_Copy::output(m_entity->slots,*copy):Item_Stack{recipe->output_type,recipe->output_count};
        if(result.is_empty()||result.count>max_stack_for(result.type)||!accept(std::move(result)))return false;
        // Exact destination admission happens first; these payment paths
        // are the same no-allocation owner edits as Shift crafting.
        if(dye)Item_Craft_Transform::pay(m_entity->slots);
        else if(copy)Document_Copy::pay(m_entity->slots,*copy);
        else Cake_Rules::pay_grid(recipe->output_type,m_entity->slots);
        notice(recipe);
        return true;
    }
    void click_crafting_output(Recipe_Craft_Notice notice) {
        commit_crafting_output(notice,[&](Item_Stack&& result){
            if(!m_carried.is_empty()&&!(Item_Stack_Transfer::same(m_carried,result)&&
               m_carried.count+result.count<=max_stack_for(result.type)))return false;
            if(m_carried.is_empty())m_carried=std::move(result);
            else m_carried.count+=result.count;
            return true;
        });
    }
};

#endif //OPTICRAFT_CONTAINER_SESSION_H
