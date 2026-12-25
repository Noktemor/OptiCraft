#include "world/decoration/Headwear_Rules.h"
#include "world/crafting/Item_Craft_Transform.h"
#include "world/storage/Silk_Text.h"
#include "entities/items/Item_Name.h"
#include "world/storage/Coffer_Payload.h"
//
// Created by noktemor on 26.08.2026.
//

#include "entities/player/Inventory.h"
#include "world/enchanting/Spark_Repair.h"
#include "world/storage/Inventory_Codec.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "world/crafting/Recipe.h"
#include "world/crafting/Document_Copy.h"
#include "world/enchanting/Enchanting.h"
#include "world/enchanting/Fading_Trace.h"
#include <algorithm>
#include <array>
#include <sstream>
#include <cctype>
#include <iomanip>

int Inventory::equipped_tide_tread() const {
    const Item_Stack& boots=m_armor[3];
    const auto kind=Enchanting::Kind::Tide_Tread;
    const int rank=Enchanting::level(boots,kind);
    return rank&&Enchanting::valid_registered_ranks(boots)&&boots.damage>=0&&
        boots.damage<effective_max_durability(boots)?rank:0;
}

bool Inventory::selected_ember_trail() const {
    const auto& bow=m_hotbar[static_cast<std::size_t>(m_selected_index)];
    return bow.type==Block_Types::Bow&&Enchanting::level(bow,Enchanting::Kind::Ember_Trail)==1&&
           Enchanting::valid_registered_ranks(bow)&&bow.damage>=0&&bow.damage<effective_max_durability(bow);
}

bool Inventory::plain_bow_arrow(const Item_Stack& shot) noexcept {
    return Item_Stack_Transfer::same(shot,Item_Stack{Block_Types::Arrow,1});
}

bool Inventory::selected_second_flight() const {
    const auto& bow=m_hotbar[static_cast<std::size_t>(m_selected_index)];
    const auto mode=Enchanting::Kind::Second_Flight;
    return bow.type==Block_Types::Bow&&Enchanting::level(bow,mode)==1&&
        !Enchanting::conflicts(mode,bow)&&Enchanting::valid_registered_ranks(bow)&&
        bow.damage>=0&&bow.damage<effective_max_durability(bow);
}

namespace {
    bool includes_any(const std::string& s, std::initializer_list<const char*> tokens) {
        for (const char* token : tokens) if (s.find(token) != std::string::npos) return true;
        return false;
    }

    size_t creative_category(const Block_Properties& props) {
        if(props.shape==Block_Shape::TrophyHead)return 1; // decorative blocks
        std::string n = props.name;
        std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c){return static_cast<char>(std::tolower(c));});
        if (includes_any(n, {"spawn egg","rune cage"})) return 5; // Mobs
        if (includes_any(n, {"copper", "lever", "repeater", "signal", "button",
                             "pressure plate", "piston", "wire", "hopper", "rail", "dynamite"})) return 4;
        if (includes_any(n, {"flower", "rose", "tulip", "orchid", "daisy", "bluet",
                             "lilac", "grass", "dirt", "log", "leaves", "sapling",
                             "cactus", "vine", "seed", "crop", "mushroom", "fern",
                             "lily", "berry", "moss", "mud", "root"})) return 2;
        if (includes_any(n, {"enchanting table", "wool", "bed", "glass", "fence", "gate", "stairs", "slab",
                             "wall", "lantern", "carpet", "sign", "door", "chain",
                             "candle", "bell", "grindstone", "lectern", "pot", "torch",
                             "pane", "ladder", "cauldron", "snow layer"})) return 1;
        if (props.is_item) return 3;
        return 0;
    }
}

Inventory::Inventory() {
    // Верхняя граница — вся ёмкость реестра (k_max_block_types), а не фиксированный
    // Block_Types::Count: блок, добавленный только в blocks.json (без нового имени в enum),
    // тоже появится в полном инвентаре без пересборки движка. Проверка на пустое имя отсекает
    // незанятые слоты, так что лишних итераций по факту не видно нигде, кроме старта игры.
    for (size_t raw_id = 1; raw_id < Block_Registry::get_instance().id_capacity(); ++raw_id) {
        const Block_ID id = static_cast<Block_ID>(raw_id);
        if (Block_Registry::get_instance().is_reserved(id)) continue;
        if (get_block_props(id).name.empty()) continue; // пропуск незанятых/зарезервированных id
        if (!get_block_props(id).show_in_creative) continue;
        m_all_blocks.push_back(static_cast<Block_Types>(id));
        m_creative_sections[creative_category(get_block_props(id))].push_back(static_cast<Block_Types>(id));
    }

    // Инвентарь начинается пустым в обоих режимах: хотбар и хранилище наполняются
    // добычей либо предметами, взятыми из палитры Creative.
    m_hotbar.assign(k_hotbar_size, Item_Stack{});
    m_storage.assign(k_storage_size, Item_Stack{});
}

void Inventory::select_next() {
    m_selected_index = (m_selected_index + 1) % static_cast<int>(k_hotbar_size);
}

void Inventory::select_previous() {
    m_selected_index = (m_selected_index - 1 + static_cast<int>(k_hotbar_size)) % static_cast<int>(k_hotbar_size);
}

void Inventory::select_index(size_t index) {
    if (index >= k_hotbar_size) return;
    m_selected_index = static_cast<int>(index);
}

Item_Stack Inventory::get_hotbar_slot(size_t index) const {
    if (index >= m_hotbar.size()) return {};
    return m_hotbar[index];
}

const char* Inventory::creative_category_name(size_t index) {
    static constexpr const char* labels[] = {"Building", "Decoration", "Nature", "Equipment", "Copper logic", "Mobs"};
    return index < k_creative_category_count ? labels[index] : "Unknown";
}

void Inventory::set_creative_category(size_t category) {
    if (category > k_personal_category || m_creative_category == category) return;
    m_creative_category = category;
    m_creative_page = 0;
}

// --- Панель 9 x 4 ----------------------------------------------------------
Block_Types Inventory::creative_block_at(size_t panel_index) const {
    if (panel_index >= k_palette_slots) return Block_Types::Air;
    if (m_creative_category >= k_creative_category_count) return Block_Types::Air;
    const size_t absolute = m_creative_page * k_palette_slots + panel_index;
    const auto& section = m_creative_sections[m_creative_category];
    if (absolute >= section.size()) return Block_Types::Air;
    return section[absolute];
}

size_t Inventory::get_page_count() const {
    if (m_mode != Game_Mode::Creative || m_creative_category >= k_creative_category_count) return 1;
    const size_t size = m_creative_sections[m_creative_category].size();
    if (size == 0) return 1;
    return (size + k_palette_slots - 1) / k_palette_slots;
}

void Inventory::next_page() {
    const size_t pages = get_page_count();
    if (pages <= 1) return;
    m_creative_page = (m_creative_page + 1) % pages;
}

void Inventory::previous_page() {
    const size_t pages = get_page_count();
    if (pages <= 1) return;
    m_creative_page = (m_creative_page + pages - 1) % pages;
}

Item_Stack Inventory::get_panel_slot(size_t index) const {
    if (index >= k_panel_slot_count) return {};

    // Нижняя строка панели — это тот же хотбар, что виден на экране.
    if (index >= k_panel_hotbar_start) {
        return get_hotbar_slot(index - k_panel_hotbar_start);
    }
    if (index >= m_storage.size()) return {};
    return m_storage[index];
}

Item_Stack Inventory::get_palette_slot(size_t index) const {
    if (m_mode != Game_Mode::Creative || index >= k_palette_slots) return {};
    const Block_Types block = creative_block_at(index);
    // count = 0 — HUD не рисует число: палитра бесконечна.
    return block == Block_Types::Air ? Item_Stack{} : Item_Stack{ block, 0 };
}

void Inventory::place_infinite(Item_Stack& slot, bool right) {
    if (right) right_click_stack(slot, m_carried);
    else left_click_stack(slot, m_carried);
    m_carried_infinite = false;
}

void Inventory::click_palette_slot(size_t index, bool right) {
    if (m_mode != Game_Mode::Creative || index >= k_palette_slots) return;
    if (m_creative_category == k_personal_category) return;
    // Catalog is a source AND a sink. Never reinsert a returned stack.
    if (discard_carried_creative()) return;
    const Block_Types block = creative_block_at(index);
    if (block == Block_Types::Air) {
        m_carried = Item_Stack{};
        m_carried_infinite = false;
        return;
    }
    m_carried = Item_Stack{ block, right ? 1 : max_stack_for(block) };
    m_carried_infinite = true;
}

bool Inventory::discard_carried_creative() {
    if (m_mode != Game_Mode::Creative || m_carried.is_empty()) return false;
    m_carried = {}; m_carried_infinite = false; return true;
}

Item_Stack Inventory::take_panel_stack(size_t index, bool whole) {
    auto* slot = get_panel_slot_mutable(index);
    if (!slot || slot->is_empty()) return {};
    Item_Stack result = *slot;
    if (!whole) result.count = 1;
    slot->count -= result.count;
    if (slot->count <= 0) *slot = {};
    return result;
}

void Inventory::click_panel_slot(size_t index) {
    if (index >= k_panel_slot_count) return;

    const bool is_hotbar_slot = index >= k_panel_hotbar_start;
    Item_Stack& slot = is_hotbar_slot ? m_hotbar[index - k_panel_hotbar_start]
                                      : m_storage[index];
    if (m_carried_infinite) {
        place_infinite(slot, false);
        return;
    }
    // Обычный обмен "слот <-> курсор" — одинаков для хранилища и хотбара в обоих режимах.
    left_click_stack(slot, m_carried);
}

int Inventory::collect_matching_owned(){
    if(m_mode!=Game_Mode::Survival||m_carried_infinite||m_carried.is_empty())return 0;
    std::array<Item_Stack*,k_panel_slot_count+k_craft_size> sources{};
    for(size_t n=0;n<k_panel_slot_count;++n)sources[n]=get_panel_slot_mutable(n);
    for(size_t n=0;n<k_craft_size;++n)sources[k_panel_slot_count+n]=&m_craft_grid[n];
    return Item_Stack_Transfer::collect_matching(sources,m_carried);
}

bool Inventory::can_drag_into(size_t index) const noexcept {
    if(m_mode!=Game_Mode::Survival||m_carried_infinite||m_carried.is_empty()||index>=k_drag_slots)return false;
    const auto& slot=index>=k_panel_slot_count?m_craft_grid[index-k_panel_slot_count]:
        index>=k_panel_hotbar_start?m_hotbar[index-k_panel_hotbar_start]:m_storage[index];
    return slot.is_empty()||(slot.count<max_stack_for(m_carried.type)&&Item_Stack_Transfer::same(slot,m_carried));
}
Inventory::Drag_Plan Inventory::plan_owned_drag(std::span<const size_t> order,bool right) const noexcept {
    Drag_Plan out;
    const auto p=Item_Stack_Transfer::plan_distribution(order,m_carried,right,[&](size_t index)->const Item_Stack*{
        if(!can_drag_into(index))return nullptr;
        return index>=k_panel_slot_count?&m_craft_grid[index-k_panel_slot_count]:
            index>=k_panel_hotbar_start?&m_hotbar[index-k_panel_hotbar_start]:&m_storage[index];
    });
    for(size_t n=0;n<p.count;++n)out.counts[p.indices[n]]=p.amounts[n];
    out.total=p.total;return out;
}
int Inventory::distribute_owned(std::span<const size_t> order,bool right){
    const auto target=[&](size_t index)->Item_Stack*{
        if(!can_drag_into(index))return nullptr;
        return index>=k_panel_slot_count?&m_craft_grid[index-k_panel_slot_count]:get_panel_slot_mutable(index);
    };
    const auto p=Item_Stack_Transfer::plan_distribution(order,m_carried,right,target);
    return Item_Stack_Transfer::commit_distribution(p,m_carried,target);
}

void Inventory::left_click_stack(Item_Stack& slot, Item_Stack& carried) {
    // Клик по слоту с тем же блоком — досыпаем в стак, а не меняем местами.
    if (!carried.is_empty() && !slot.is_empty() && Item_Stack_Transfer::same(slot, carried) && slot.count < max_stack_for(slot.type)) {
        const int space = max_stack_for(slot.type) - slot.count;
        const int moved = std::min(space, carried.count);
        slot.count += moved;
        carried.count -= moved;
        if (carried.count <= 0) carried = Item_Stack{};
        return;
    }
    std::swap(slot, carried);
}

void Inventory::right_click_stack(Item_Stack& slot, Item_Stack& carried) {
    if (carried.is_empty()) {
        // Пустая рука: берём половину (с округлением вверх).
        if (slot.is_empty()) return;
        const int take = (slot.count + 1) / 2;
        Item_Stack prepared = slot;
        prepared.count = take;
        carried = std::move(prepared);
        slot.count -= take;
        if (slot.count <= 0) slot = Item_Stack{};
        return;
    }
    // В руке стак: кладём ровно один предмет в пустой слот или в стак того же типа.
    if (slot.is_empty()) {
        Item_Stack prepared = carried;
        prepared.count = 1;
        slot = std::move(prepared);
    } else if (Item_Stack_Transfer::same(slot, carried) &&
               slot.count < max_stack_for(slot.type)) {
        slot.count += 1;
    } else {
        std::swap(slot, carried);
        return;
    }
    carried.count -= 1;
    if (carried.count <= 0) carried = Item_Stack{};
}

void Inventory::right_click_panel_slot(size_t index) {
    if (index >= k_panel_slot_count) return;
    const bool is_hotbar_slot = index >= k_panel_hotbar_start;
    Item_Stack& slot = is_hotbar_slot ? m_hotbar[index - k_panel_hotbar_start]
                                      : m_storage[index];
    if (m_carried_infinite) {
        place_infinite(slot, true);
        return;
    }
    right_click_stack(slot, m_carried);
}

bool Inventory::prepare_craft_grid(const std::array<Block_Types,k_craft_size>& types) {
    if(m_mode!=Game_Mode::Survival||!m_carried.is_empty()||!m_pending_container_return.is_empty())return false;
    for(const auto& cell:m_craft_grid)if(!cell.is_empty())return false;
    std::array<Item_Stack*,k_craft_size> sources{};
    for(std::size_t n=0;n<types.size();++n){
        if(types[n]==Block_Types::Air)continue;
        for(std::size_t k=0;k<k_panel_slot_count;++k){
            auto* slot=get_panel_slot_mutable(k);
            if(!slot||slot->type!=types[n]||slot->is_empty()||!slot->custom_name.empty()||slot->damage||
               Enchanting::has_rank_data(*slot)||slot->anvil_work||slot->leather_color||slot->book)continue;
            if(slot->count>std::count(sources.begin(),sources.begin()+n,slot)){sources[n]=slot;break;}
        }
        if(!sources[n])return false;
    }
    if(std::none_of(sources.begin(),sources.end(),[](const auto* s){return s!=nullptr;}))return false;
    // All source debits are validated first; only empty cells receive plain items.
    for(std::size_t i=0;i<types.size();++i)if(auto* slot=sources[i]){
        m_craft_grid[i]=Item_Stack{types[i],1};
        if(--slot->count==0)*slot={};
    }
    return true;
}

Item_Stack Inventory::get_craft_slot(size_t index) const {
    return index < k_craft_size ? m_craft_grid[index] : Item_Stack{};
}

const Recipe* Inventory::matching_craft_recipe() const {
    if(Item_Craft_Transform::plan(m_craft_grid)||Document_Copy::plan(m_craft_grid))return nullptr;
    std::array<Item_Stack, 9> grid{};
    grid[0] = m_craft_grid[0];
    grid[1] = m_craft_grid[1];
    grid[3] = m_craft_grid[2];
    grid[4] = m_craft_grid[3];
    return Recipe_Registry::get_instance().match(grid);
}

Item_Stack Inventory::peek_craft_output(Recipe_Craft_Policy policy) const {
    if(auto dye=Item_Craft_Transform::plan(m_craft_grid))return std::move(*dye);
    if(const auto copy=Document_Copy::plan(m_craft_grid))return Document_Copy::output(m_craft_grid,*copy);
    const auto* recipe=matching_craft_recipe();
    return recipe&&policy.permits(recipe)?Item_Stack{recipe->output_type,recipe->output_count}:Item_Stack{};
}

void Inventory::click_craft_slot(size_t index, bool right) {
    if (index >= k_craft_size) return;
    m_carried_infinite = false;
    if (right) right_click_stack(m_craft_grid[index], m_carried);
    else left_click_stack(m_craft_grid[index], m_carried);
}

bool Inventory::craft_output_to(Item_Stack& destination,Recipe_Craft_Notice notice) {
    const auto dye=Item_Craft_Transform::plan(m_craft_grid);
    const auto copy=dye?std::nullopt:Document_Copy::plan(m_craft_grid);
    const auto* recipe=(copy||dye)?nullptr:matching_craft_recipe();
    if(!notice.policy.permits(recipe))return false;
    Item_Stack result=dye?*dye:copy?Document_Copy::output(m_craft_grid,*copy):
        recipe?Item_Stack{recipe->output_type,recipe->output_count}:Item_Stack{};
    if(result.is_empty()||result.count>max_stack_for(result.type))return false;
    if(!destination.is_empty()&&!(Item_Stack_Transfer::same(destination,result)&&
        destination.count+result.count<=max_stack_for(result.type)))return false;
    if(copy)Document_Copy::pay(m_craft_grid,*copy);
    else for(Item_Stack& cell:m_craft_grid){
        if(cell.is_empty())continue;
        if(--cell.count<=0)cell={};
    }
    if(destination.is_empty())destination=std::move(result);
    else destination.count+=result.count;
    notice(recipe);
    return true;
}
void Inventory::click_craft_output(Recipe_Craft_Notice notice) {
    if(craft_output_to(m_carried,notice))m_carried_infinite=false;
}
bool Inventory::craft_output_hotbar(size_t hotbar,Recipe_Craft_Notice notice){
    if(hotbar>=k_hotbar_size||has_carried_stack())return false;
    return craft_output_to(m_hotbar[hotbar],notice);
}

namespace {
bool plain_trade_item(const Item_Stack& item,Block_Types type,int count=1)noexcept{
    return type!=Block_Types::Air&&count>0&&!item.is_empty()&&item.count>=count&&
        Item_Stack_Transfer::same(item,Item_Stack{type,1});
}
int merchant_payment_order(const Item_Stack (&grid)[Inventory::k_craft_size],
        Block_Types primary,int count,Block_Types secondary,int extra)noexcept{
    const auto matches=[&](int a,int b){
        return plain_trade_item(grid[a],primary,count)&&
            (extra>0?plain_trade_item(grid[b],secondary,extra):grid[b].is_empty());
    };
    return matches(0,1)?0:matches(1,0)?1:-1;
}
}
bool Inventory::prepare_trade_inputs(Block_Types primary,Block_Types secondary){
    if(primary==Block_Types::Air)return false;
    try{
        Inventory staged=*this;
        staged.return_stack_to_inventory(staged.m_craft_grid[0]);
        staged.return_stack_to_inventory(staged.m_craft_grid[1]);
        if(!staged.m_craft_grid[0].is_empty()||!staged.m_craft_grid[1].is_empty())return false;
        const auto fill=[&](Item_Stack& dst,Block_Types type){
            if(type==Block_Types::Air)return;
            const int limit=max_stack_for(type);
            // Prefer ordinary storage before the player's active hotbar.
            const auto visit=[&](auto& slots){
                for(auto& src:slots){
                    if(!plain_trade_item(src,type)||dst.count>=limit)continue;
                    const int n=std::min(src.count,limit-dst.count);
                    if(dst.is_empty())dst={type,n};else dst.count+=n;
                    src.count-=n;if(src.count==0)src={};
                }
            };
            visit(staged.m_storage);visit(staged.m_hotbar);
        };
        fill(staged.m_craft_grid[0],primary);fill(staged.m_craft_grid[1],secondary);
        *this=std::move(staged);return true;
    }catch(...){return false;}
}
bool Inventory::trade_inputs_ready(Block_Types primary,int count,Block_Types secondary,int extra)const noexcept{
    return merchant_payment_order(m_craft_grid,primary,count,secondary,extra)>=0;
}
void Inventory::quick_move_trade_input(size_t index,Block_Types primary,Block_Types secondary){
    auto* src=get_panel_slot_mutable(index);if(!src)return;
    int dst=plain_trade_item(*src,primary)?0:plain_trade_item(*src,secondary)?1:-1;
    if(dst<0){quick_move_panel(index);return;}
    std::array<Item_Stack*,1> slots{&m_craft_grid[dst]};
    const int n=Item_Stack_Transfer::insert(slots,*src,false);
    src->count-=n;if(src->count<=0)*src={};
}
Inventory::Exchange_Result Inventory::exchange_trade_inputs(Block_Types cost,int cost_count,const Item_Stack& output,
    Block_Types extra_cost,int extra_count,bool shift_output,Exchange_Observer observer,void* context,Exchange_Commit prepare,void* prepare_context){
    using R=Exchange_Result;
    static_assert(std::is_nothrow_move_assignable_v<Inventory>);
    if(output.is_empty()||cost_count<=0||extra_count<0||!valid_survey_ref(output)||!valid_book_payload(output)||
       !valid_anvil_work(output)||!valid_leather_color(output)||!Enchanting::valid_registered_ranks(output))return R::Invalid;
    const int first=merchant_payment_order(m_craft_grid,cost,cost_count,extra_cost,extra_count);
    if(first<0)return R::Insufficient;
    try{
        Inventory staged=*this;
        auto debit=[](Item_Stack& s,int n){s.count-=n;if(!s.count)s={};};
        debit(staged.m_craft_grid[first],cost_count);
        if(extra_count)debit(staged.m_craft_grid[1-first],extra_count);
        if(shift_output){
            if(!staged.try_add_stack_exact(output))return R::Full;
        }else{
            if(!staged.m_carried.is_empty()&&(!Item_Stack_Transfer::same(staged.m_carried,output)||
               staged.m_carried.count+output.count>max_stack_for(output.type)))return R::Full;
            if(output.count>max_stack_for(output.type))return R::Full;
            if(staged.m_carried.is_empty())staged.m_carried=output;
            else staged.m_carried.count+=output.count;
            staged.m_carried_infinite=false;
        }
        if(prepare&&!prepare(prepare_context))return R::Rejected;
        if(observer)try{
            auto before=World_Transaction::Inventory_Codec::capture(*this);
            auto after=World_Transaction::Inventory_Codec::capture(staged);
            observer(context,before?std::string_view(*before):std::string_view{},after?std::string_view(*after):std::string_view{});
        }catch(...){observer(context,{},{});}
        *this=std::move(staged);return R::Success;
    }catch(...){return R::Rejected;}
}

void Inventory::click_offhand(bool right) {
    if(m_carried_infinite)return; // only finite owned stacks may enter equipment
    if(right)right_click_stack(m_offhand,m_carried);
    else left_click_stack(m_offhand,m_carried);
}

void Inventory::swap_offhand() {
    std::swap(m_offhand,m_hotbar.at(static_cast<size_t>(m_selected_index)));
}

Item_Stack Inventory::get_amulet_slot(size_t index) const {
    return index < k_amulet_count ? m_amulets[index] : Item_Stack{};
}

bool Inventory::has_amulet(Block_Types type) const noexcept {
    return std::any_of(m_amulets.begin(), m_amulets.end(), [type](const Item_Stack& amulet) {
        return !amulet.is_empty() && amulet.type == type;
    });
}

void Inventory::click_amulet_slot(size_t index) {
    if (index >= k_amulet_count) return;
    auto& equipped = m_amulets[index];
    if (!m_carried.is_empty() && (!is_amulet(m_carried.type) || m_carried.count != 1)) return;
    // Две разные награды могут работать одновременно, две копии одной не надеваются.
    if (!m_carried.is_empty() && has_amulet(m_carried.type)) return;
    std::swap(equipped, m_carried);
    m_carried_infinite = false;
}

Item_Stack Inventory::get_armor_slot(size_t index) const {
    return index < k_armor_count ? m_armor[index] : Item_Stack{};
}

namespace {
    // Подходит ли предмет в слот брони с таким индексом.
    bool fits_armor_slot(const Item_Stack& stack, size_t index) {
        if (stack.is_empty()) return true;
        return Headwear_Rules::wearable_slot(stack.type) == static_cast<Armor_Slot>(index + 1);
    }
}

bool Inventory::equip_armor_from(Item_Stack& source) {
    if(source.is_empty()||!valid_leather_color(source))return false;
    const auto slot=static_cast<size_t>(Headwear_Rules::wearable_slot(source.type));
    if(slot==0||slot>k_armor_count||!m_armor[slot-1].is_empty())return false;
    auto worn=source; // Копия сохраняет имя, износ и зачарования.
    worn.count=1;
    m_armor[slot-1]=std::move(worn);
    if(--source.count<=0)source={};
    return true;
}

bool Inventory::swap_hotbar(Hotbar_Target target,size_t index,size_t hotbar) {
    if(hotbar>=k_hotbar_size||has_carried_stack())return false;
    auto& incoming=m_hotbar[hotbar];
    Item_Stack* slot=nullptr;
    switch(target){
        case Hotbar_Target::Panel:slot=get_panel_slot_mutable(index);break;
        case Hotbar_Target::Craft:if(index<k_craft_size)slot=&m_craft_grid[index];break;
        case Hotbar_Target::Offhand:slot=&m_offhand;break;
        case Hotbar_Target::Armor:
            if(index<k_armor_count&&!binding_armor_locked(index)&&fits_armor_slot(incoming,index)&&
               (incoming.is_empty()||incoming.count==1))slot=&m_armor[index];
            break;
        case Hotbar_Target::Amulet:
            if(index<k_amulet_count&&(incoming.is_empty()||
               (is_amulet(incoming.type)&&incoming.count==1&&!has_amulet(incoming.type))))slot=&m_amulets[index];
            break;
    }
    return slot&&swap_hotbar_external(*slot,hotbar);
}
bool Inventory::swap_hotbar_external(Item_Stack& owned_slot,size_t hotbar){
    if(hotbar>=k_hotbar_size||has_carried_stack())return false;
    auto& incoming=m_hotbar[hotbar];
    if(&owned_slot==&incoming||(owned_slot.is_empty()&&incoming.is_empty()))return false;
    std::swap(owned_slot,incoming);
    return true;
}

void Inventory::click_armor_slot(size_t index, bool right) {
    if (index >= k_armor_count || binding_armor_locked(index)) return;
    if (!fits_armor_slot(m_carried, index)) return;
    if(index==0&&Headwear_Rules::cosmetic(m_carried.type)&&!m_carried.is_empty()){
        auto& worn=m_armor[index];
        if(!worn.is_empty()&&worn.type==m_carried.type)return;
        if(m_carried.count>1){
            if(!worn.is_empty())return;
            auto single=m_carried;
            single.count=1;
            worn=std::move(single);
            --m_carried.count;
            m_carried_infinite=false;
            return;
        }
    }
    m_carried_infinite = false;
    if (right) right_click_stack(m_armor[index], m_carried);
    else left_click_stack(m_armor[index], m_carried);
}

int Inventory::total_enchant_protection() const {
    int n = 0;
    for (const Item_Stack& piece : m_armor) if (!piece.is_empty()) n += piece.enchant_protection;
    return n;
}

namespace {
int worn_ward_rank(const Item_Stack& piece,size_t slot,Enchanting::Kind kind) {
    const int rank=Enchanting::level(piece,kind);
    if(!rank||!Enchanting::valid_registered_ranks(piece))return 0;
    const auto& p=get_block_props(piece.type);
    return size_t(p.armor_slot)==slot+1&&p.armor_points>0&&piece.damage>=0&&
           piece.damage<effective_max_durability(piece)?rank:0;
}
}

bool Inventory::binding_armor_locked(size_t index) const {
    return m_mode==Game_Mode::Survival&&index<m_armor.size()&&
        worn_ward_rank(m_armor[index],index,Enchanting::Kind::Stone_Oath)==1;
}

unsigned Inventory::retire_fading_items_after_death() noexcept {
    if (m_mode != Game_Mode::Survival) return 0;
    unsigned count = 0;
    for (auto& item : m_hotbar) count += Fading_Trace::erase_owned(item);
    for (auto& item : m_storage) count += Fading_Trace::erase_owned(item);
    for (auto& item : m_armor) count += Fading_Trace::erase_owned(item);
    for (auto& item : m_amulets) count += Fading_Trace::erase_owned(item);
    for (auto& item : m_craft_grid) count += Fading_Trace::erase_owned(item);
    count += Fading_Trace::erase_owned(m_offhand);
    count += Fading_Trace::erase_owned(m_pending_container_return);
    if (!m_carried_infinite) count += Fading_Trace::erase_owned(m_carried);
    return count;
}

Inventory::Death_Drop_Result Inventory::drop_all_after_death(Item_Stack* session_cursor,Death_Drops drops) noexcept {
    if(m_mode!=Game_Mode::Survival)return {};
    static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
    // Bag, equipped items, personal crafting and both cursor owners are bounded.
    std::array<Item_Stack*,k_hotbar_size+k_storage_size+k_armor_count+k_amulet_count+k_craft_size+4> from{};
    unsigned count=0;
    const auto add=[&](Item_Stack& item){
        if(!item.is_empty())from[count++]=&item;
    };
    for(auto& item:m_hotbar)add(item);
    for(auto& item:m_storage)add(item);
    for(auto& item:m_armor)add(item);
    for(auto& item:m_amulets)add(item);
    for(auto& item:m_craft_grid)add(item);
    add(m_offhand);add(m_pending_container_return);
    if(!m_carried_infinite)add(m_carried);
    if(session_cursor)add(*session_cursor);
    const int xp=std::min(100,std::min(xp_level(),15)*7);
    std::function<void()> commit;
    try{
        if(count||xp){
            if(!drops.prepare)return {0,0,true};
            std::vector<Item_Stack> stacks;stacks.reserve(count);
            for(unsigned i=0;i<count;++i)stacks.push_back(*from[i]);
            if(!drops.prepare(drops.context,stacks,xp,commit)||!commit)return {0,0,true};
        }
    }catch(...){return {0,0,true};}
    // Publication was reserved; no other owner runs between these no-throw moves.
    for(unsigned i=0;i<count;++i)*from[i]={};
    m_carried={};m_carried_infinite=false;m_experience=0;
    if(commit)commit();
    return {count,xp,false};
}

Inventory::Binding_Death_Return Inventory::release_bound_armor_after_death(Binding_Death_Drops drops) noexcept {
    if(m_mode!=Game_Mode::Survival)return {};
    static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
    std::array<Item_Stack*,k_armor_count> worn{},free{};
    unsigned count=0,bag=0;
    std::function<void()> commit;
    try{
        for(std::size_t i=0;i<m_armor.size();++i)
            if(binding_armor_locked(i))worn[count++]=&m_armor[i];
        if(!count)return {};
        // An enchanted armor piece cannot stack. Prefer existing storage over
        // the hotbar, and do not replace or touch any already-owned item.
        for(auto* slots:{&m_storage,&m_hotbar})for(auto& item:*slots)
            if(bag<count&&item.is_empty())free[bag++]=&item;
        if(bag<count){
            if(!drops.prepare)return {0,0,true};
            std::array<Item_Stack,k_armor_count> overflow;
            for(unsigned i=bag;i<count;++i)overflow[i-bag]=*worn[i];
            if(!drops.prepare(drops.context,std::span<const Item_Stack>(overflow.data(),count-bag),commit)||!commit)
                return {0,0,true};
        }
    }catch(...){return {0,0,true};}
    // All fallible preparation is over; no other owner runs between these
    // fixed-slot moves and publication of the already-reserved world drops.
    for(unsigned i=0;i<bag;++i)*free[i]=std::move(*worn[i]);
    for(unsigned i=0;i<count;++i)*worn[i]={};
    if(commit)commit();
    return {bag,count-bag,false};
}

int Inventory::armor_ward_points(Armor_Wards::Source source) const {
    using K=Enchanting::Kind;
    if(m_mode!=Game_Mode::Survival)return 0;
    K kind=K::Invalid;
    switch(source){
        case Armor_Wards::Source::Fire:kind=K::Heat_Ward;break;
        case Armor_Wards::Source::Projectile:kind=K::Shaft_Ward;break;
        case Armor_Wards::Source::Blast:kind=K::Shock_Ward;break;
    }
    int epf=0;
    for(size_t i=0;i<m_armor.size();++i)
        epf+=Armor_Wards::epf_per_rank*worn_ward_rank(m_armor[i],i,kind);
    return Armor_Wards::cap_epf(epf);
}

int Inventory::strongest_heat_ward() const {
    if(m_mode!=Game_Mode::Survival)return 0;
    int highest=0;
    for(size_t i=0;i<m_armor.size();++i)
        highest=std::max(highest,worn_ward_rank(m_armor[i],i,Enchanting::Kind::Heat_Ward));
    return highest;
}

int Inventory::strongest_shock_ward() const {
    if(m_mode!=Game_Mode::Survival)return 0;
    int highest=0;
    for(size_t i=0;i<m_armor.size();++i)
        highest=std::max(highest,worn_ward_rank(m_armor[i],i,Enchanting::Kind::Shock_Ward));
    return highest;
}

std::optional<Bristle_Ward::Choice> Inventory::strongest_bristle_ward() const {
    if(m_mode!=Game_Mode::Survival)return {};
    std::array<int,k_armor_count> ranks{};
    for(size_t i=0;i<m_armor.size();++i)
        ranks[i]=worn_ward_rank(m_armor[i],i,Enchanting::Kind::Bristle_Ward);
    return Bristle_Ward::strongest(ranks);
}

void Inventory::wear_bristle_ward(std::size_t slot) {
    if(m_mode!=Game_Mode::Survival||slot>=m_armor.size())return;
    auto& piece=m_armor[slot];
    if(!worn_ward_rank(piece,slot,Enchanting::Kind::Bristle_Ward))return;
    const auto limit=effective_max_durability(piece);
    if(limit-piece.damage<=Bristle_Ward::extra_wear)piece={};
    else piece.damage+=Bristle_Ward::extra_wear;
}

int Inventory::armor_points() const {
    if (m_mode != Game_Mode::Survival) return 0;
    int points = 0;
    for (const Item_Stack& piece : m_armor) {
        if (!piece.is_empty()) points += get_block_props(piece.type).armor_points;
    }
    return points;
}

void Inventory::wear_airfoil(int amount) {
    auto& wing=m_armor[1];
    if(amount<=0||wing.type!=Block_Types::Rift_Airfoil||wing.is_empty())return;
    const int limit=effective_max_durability(wing);
    wing.damage=std::min(wing.damage+amount,std::max(0,limit-1));
}

bool Inventory::damage_armor_piece(size_t slot,int amount) {
    if(m_mode!=Game_Mode::Survival||amount<=0||slot>=m_armor.size())return false;
    auto& piece=m_armor[slot];
    if(piece.is_empty()||piece.type==Block_Types::Rift_Airfoil||effective_max_durability(piece)<=0)return false;
    piece.damage+=amount;
    if(piece.damage>=effective_max_durability(piece)){piece={};return true;}
    return false;
}
void Inventory::damage_armor(int amount) {
    for(size_t i=0;i<m_armor.size();++i)(void)damage_armor_piece(i,amount);
}

void Inventory::return_stack_to_inventory(Item_Stack& stack) {
    if (stack.is_empty()) return;
    // insert_stack обладает строгой гарантией исключений; исходный остаток
    // уменьшаем только после успешной фиксации назначения.
    try {
        stack.count -= try_add_stack(stack);
        if (stack.is_empty()) stack = {};
    } catch (const std::bad_alloc&) {
        // Повтор при освобождении места/памяти; исходный стак остаётся владельцем.
    }
}

void Inventory::return_craft_to_inventory() {
    for (Item_Stack& cell : m_craft_grid) return_stack_to_inventory(cell);
}

void Inventory::retry_container_return() {
    return_stack_to_inventory(m_pending_container_return);
}

bool Inventory::return_container_cursor(Item_Stack& source) {
    retry_container_return();
    return_stack_to_inventory(source);
    if (source.is_empty()) return true;
    if (has_pending_container_return()) return false;
    m_pending_container_return = std::move(source);
    source = {};
    return true;
}

void Inventory::reveal_container_return() {
    retry_container_return();
    if (has_pending_container_return() && m_carried.is_empty()) {
        m_carried = std::move(m_pending_container_return);
        m_pending_container_return = {};
        m_carried_infinite = false;
    }
}

void Inventory::drop_carried_into_inventory() {
    retry_container_return();
    return_craft_to_inventory();
    if (m_carried_infinite) {
        m_carried = {};
        m_carried_infinite = false;
    } else return_stack_to_inventory(m_carried);
}

int Inventory::get_selected_grid_index() const {
    // Активный слот хотбара всегда подсвечивается в нижней строке панели.
    return static_cast<int>(k_panel_hotbar_start) + m_selected_index;
}

Block_Types Inventory::get_selected_block() const {
    const auto& slot = m_hotbar[static_cast<size_t>(m_selected_index)];
    return slot.is_empty() ? Block_Types::Air : slot.type;
}

const std::string& Inventory::get_selected_block_name() const {
    static const std::string empty_name = "-";
    const Block_Types block = get_selected_block();
    if (block == Block_Types::Air) return empty_name;
    const auto& slot=m_hotbar[static_cast<size_t>(m_selected_index)];
    return slot.custom_name.empty()?get_block_props(block).name:slot.custom_name;
}

void Inventory::consume_from(std::vector<Item_Stack>& slots, Block_Types type, int& remaining) {
    for (Item_Stack& slot : slots) {
        if (remaining <= 0) return;
        if (slot.type == type && slot.count > 0) {
            const int take = std::min(slot.count, remaining);
            slot.count -= take;
            remaining -= take;
            if (slot.count <= 0) {
                slot = Item_Stack{};
            }
        }
    }
}

int Inventory::try_add(Block_Types type, int amount) {
    return try_add_stack(Item_Stack{type, amount});
}

Item_Stack Inventory::get_selected_stack() const {
    if (m_mode != Game_Mode::Survival) return {};
    return get_hotbar_slot(static_cast<size_t>(m_selected_index));
}

namespace {
bool wear_tool(Item_Stack& slot,int amount) {
    if (slot.is_empty()) return false;
    const int max_durability = effective_max_durability(slot);
    if (max_durability <= 0) return false;
    // Unbreaking: each durability point is consumed with probability 1/(level+1).
    for (int i = 0; i < amount; ++i) {
        static thread_local uint32_t luck = 0xBAA77EEDu;
        luck ^= luck << 13; luck ^= luck >> 17; luck ^= luck << 5;
        if (slot.enchant_durability <= 0 || luck % static_cast<uint32_t>(slot.enchant_durability+1) == 0) ++slot.damage;
    }
    if (slot.damage >= max_durability) {
        slot = Item_Stack{};
        return true;
    }
    return false;
}

} // namespace

bool Inventory::damage_selected_tool(int amount) {
    return m_mode==Game_Mode::Survival&&wear_tool(m_hotbar[static_cast<size_t>(m_selected_index)],amount);
}

bool Inventory::damage_offhand(int amount) {
    return m_mode==Game_Mode::Survival&&wear_tool(m_offhand,amount);
}

bool Inventory::enchant_selected_durability(int level) {
    Item_Stack& slot = m_hotbar[static_cast<size_t>(m_selected_index)];
    if (slot.is_empty() || get_block_props(slot.type).max_durability <= 0) return false;
    slot.enchant_durability = std::clamp(level, 0, 3);
    return true;
}

bool Inventory::has_selected_resource(Block_Types expected, int count) const noexcept {
    if (count <= 0 || expected == Block_Types::Air) return false;
    const auto& slot = m_hotbar[static_cast<size_t>(m_selected_index)];
    return slot.type == expected && slot.count >= count;
}

bool Inventory::consume_selected(int count) noexcept {
    if (m_mode != Game_Mode::Survival || count <= 0) return false;
    Item_Stack& slot = m_hotbar[static_cast<size_t>(m_selected_index)];
    if (slot.is_empty() || slot.count < count) return false;
    slot.count -= count;
    if (slot.count <= 0) slot = Item_Stack{};
    return true;
}

int Inventory::insert_stack(const Item_Stack& stack, bool exact) {
    std::array<Item_Stack*, k_panel_slot_count> targets{};
    size_t i = 0;
    for (auto& slot : m_hotbar) targets[i++] = &slot;
    for (auto& slot : m_storage) targets[i++] = &slot;
    return Item_Stack_Transfer::insert(targets, stack, exact);
}

int Inventory::try_add_stack(const Item_Stack& stack) { return insert_stack(stack, false); }

bool Inventory::try_add_stack_exact(const Item_Stack& stack) {
    return !stack.is_empty() && insert_stack(stack, true) == stack.count;
}
bool Inventory::try_add_hotbar_exact(size_t hotbar,const Item_Stack& stack){
    if(hotbar>=k_hotbar_size||stack.is_empty()||has_carried_stack())return false;
    std::array<Item_Stack*,1> target{&m_hotbar[hotbar]};
    try{return Item_Stack_Transfer::insert(target,stack,true)==stack.count;}
    catch(const std::bad_alloc&){return false;}
}

void Inventory::click_stacks(Item_Stack& slot, Item_Stack& cursor, bool right) {
    if (&slot == &cursor) return;
    if (right) right_click_stack(slot, cursor);
    else left_click_stack(slot, cursor);
}

void Inventory::click_external_cursor(size_t index, Item_Stack& cursor, bool right) {
    if (auto* slot = get_panel_slot_mutable(index)) click_stacks(*slot, cursor, right);
}

bool Inventory::add_resource(Block_Types type, int amount) {
    // Если инвентарь переполнен, то, что не поместилось, теряется — упрощение, которое
    // осталось для путей, где предмет некуда выбросить (возврат стака с курсора при закрытии
    // экрана). Подбор с земли использует try_add и оставляет остаток лежать в мире.
    return try_add(type, amount) > 0;
}

Item_Stack* Inventory::plain_owned_fuel(Block_Types fuel) noexcept {
    const Item_Stack plain{fuel,1};
    for(auto* slots:{&m_hotbar,&m_storage})for(auto& slot:*slots)
        if(!slot.is_empty()&&slot.type==fuel&&Item_Stack_Transfer::same(slot,plain))return &slot;
    return nullptr;
}

bool Inventory::has_resource(Block_Types type, int amount) const {
    if (amount <= 0) return true;
    int total = 0;
    for (const Item_Stack& s : m_hotbar) if (s.type == type) total += s.count;
    for (const Item_Stack& s : m_storage) if (s.type == type) total += s.count;
    return total >= amount;
}

bool Inventory::remove_resource(Block_Types type, int amount) {
    if (amount <= 0) return true;
    if (!has_resource(type, amount)) return false;

    int remaining = amount;
    consume_from(m_hotbar, type, remaining);
    consume_from(m_storage, type, remaining);
    return true;
}

Inventory::Exchange_Result Inventory::exchange_resources(Block_Types cost, int cost_count,
                                                          Block_Types result, int result_count,
                                                          Exchange_Observer observer, void* context,bool selected_only,
                                                          Exchange_Commit world_edit,void* world_context) {
    return exchange_resources(cost,cost_count,Item_Stack{result,result_count},
                              observer,context,selected_only,world_edit,world_context);
}

Inventory::Exchange_Result Inventory::exchange_resources(Block_Types cost,int cost_count,
                                                          const Item_Stack& output,
                                                          Exchange_Observer observer,void* context,bool selected_only,
                                                          Exchange_Commit world_edit,void* world_context,
                                                          Block_Types extra_cost,int extra_count) {
    using R = Exchange_Result;
    static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
    const auto result=output.type;
    const auto result_count=output.count;
    const auto valid = [](Block_Types type) {
        const auto id = static_cast<Block_ID>(type);
        return type != Block_Types::Air && id < Block_Registry::get_instance().id_capacity() &&
               !Block_Registry::get_instance().is_reserved(id) && !get_block_props(type).name.empty();
    };
    if (cost_count <= 0 || result_count <= 0 || !valid(cost) || !valid(result) ||
        !valid_survey_ref(output) || !output.custom_name.empty() ||
        extra_count<0||(extra_count>0&&(!valid(extra_cost)||extra_cost==cost||selected_only)) ||
        !valid_book_payload(output)||!valid_anvil_work(output)||!valid_leather_color(output)||
        !Enchanting::valid_registered_ranks(output)) return R::Invalid;
    const int limit = max_stack_for(result);
    struct Edit { Item_Stack* slot; int count; bool replace; };
    std::array<Edit, k_panel_slot_count> plan{};
    size_t index = 0;
    for (auto* slots : {&m_hotbar, &m_storage}) for (auto& slot : *slots)
        plan[index++] = {&slot, slot.is_empty() ? 0 : slot.count, slot.is_empty()};

    int remaining = cost_count;
    const auto* selected=&m_hotbar[static_cast<size_t>(m_selected_index)];
    for (auto& e : plan) {
        if(selected_only&&e.slot!=selected)continue;
        if (e.count > 0 && e.slot->type == cost) {
            const int take = std::min(remaining, e.count);
            e.count -= take;
            remaining -= take;
            if (e.count == 0) e.replace = true;
        }
        if (!remaining) break;
    }
    if (remaining) return R::Insufficient;
    // The second ingredient shares the same uncommitted slot plan. Only
    // ordinary, unnamed/unmodified items qualify for the extra payment.
    if(extra_count>0){
        remaining=extra_count;
        const Item_Stack plain{extra_cost,1};
        for(auto& e:plan){
            if(e.count>0&&Item_Stack_Transfer::same(*e.slot,plain)){
                const auto take=std::min(remaining,e.count);e.count-=take;remaining-=take;
                if(!e.count)e.replace=true;
            }
            if(!remaining)break;
        }
        if(remaining)return R::Insufficient;
    }

    // Тот же приоритет, что при обычной вставке: совместимые стаки, затем пустые.
    remaining = result_count;
    for (auto& e : plan) {
        if (!e.replace && e.count > 0 && e.count < limit && Item_Stack_Transfer::same(*e.slot, output)) {
            const int add = std::min(remaining, limit - e.count);
            e.count += add;
            remaining -= add;
        }
        if (!remaining) break;
    }
    if (remaining) for (auto& e : plan) {
        if (e.count == 0) {
            e.count = std::min(remaining, limit);
            remaining -= e.count;
        }
        if (!remaining) break;
    }
    if (remaining) return R::Full;
    if(world_edit&&!world_edit(world_context))return R::Rejected;

    if(observer) {
        std::optional<std::string> before,after;
        try {
            using Codec=World_Transaction::Inventory_Codec;
            before=Codec::capture(*this);
            if(before) if(auto next=Codec::decode(*before)) {
                // Plan order: hotbar, storage. Wire order: storage, hotbar.
                for(size_t i=0;i<plan.size();++i) {
                    const auto& e=plan[i];
                    auto& item=next->items[i<k_hotbar_size?k_panel_storage_slots+i:i-k_hotbar_size];
                    if(e.replace&&e.count>0)item=Item_Stack_Transfer::unnamed(output,e.count);
                    else if(e.count==0)item=Item_Stack{};
                    else item.count=e.count;
                }
                after=Codec::encode(*next);
            }
        }catch(...){}
        observer(context,before?std::string_view(*before):std::string_view{},
                         after?std::string_view(*after):std::string_view{});
    }

    // После проверки вместимости только noexcept-присваивания. Не трогаем
    // метаданные оставшихся стаков, курсоры, броню, опыт, крафт и настройки.
    for (auto& e : plan) {
        if (e.replace && e.count > 0) *e.slot = Item_Stack_Transfer::unnamed(output, e.count);
        else if (e.count == 0) {
            if (!e.slot->is_empty()) *e.slot = Item_Stack{};
        } else e.slot->count = e.count;
    }
    return R::Success;
}

int Inventory::xp_required_for_level(int lv) {
    lv = std::clamp(lv, 0, 10000);
    if (lv <= 16) return lv*lv + 6*lv;
    if (lv <= 31) return (5*lv*lv-81*lv+720)/2;
    return static_cast<int>(std::min<int64_t>((9LL*lv*lv-325LL*lv+4440)/2, 2000000000LL));
}

int Inventory::xp_level() const {
    int lo=0, hi=10000;
    while (lo<hi) {
        const int mid=(lo+hi+1)/2;
        if (xp_required_for_level(mid)<=m_experience) lo=mid; else hi=mid-1;
    }
    return lo;
}

float Inventory::xp_progress() const {
    const int lv=xp_level();
    const int start=xp_required_for_level(lv);
    const int end=xp_required_for_level(lv+1);
    return end>start ? static_cast<float>(m_experience-start)/static_cast<float>(end-start) : 0.0f;
}

void Inventory::add_xp(int amount) {
    if (amount<=0) return;
    m_experience=static_cast<int>(std::min<int64_t>(2000000000LL,static_cast<int64_t>(m_experience)+amount));
}

void Inventory::collect_experience_orb(int amount) {
    if(amount<=0)return;
    if(m_mode==Game_Mode::Survival) {
        const auto eligible=[](const Item_Stack& slot) {
            return slot.enchant_mending==1 && slot.damage>0 && valid_mending(slot);
        };
        Item_Stack* repair=nullptr;
        auto& selected=m_hotbar[static_cast<size_t>(m_selected_index)];
        if(eligible(selected))repair=&selected;
        else if(eligible(m_offhand))repair=&m_offhand;
        else for(auto& worn:m_armor)if(eligible(worn)){repair=&worn;break;}
        if(repair)amount=Spark_Repair::repair_one(repair->damage,amount);
    }
    add_xp(amount);
}

bool Inventory::spend_levels(int levels) noexcept {
    if (levels < 0) return false;
    if (levels == 0) return true;
    const int current=xp_level();
    if (current<levels) return false;
    const int start=xp_required_for_level(current);
    const int span=xp_required_for_level(current+1)-start;
    const int target=current-levels;
    const int target_start=xp_required_for_level(target);
    const int target_span=xp_required_for_level(target+1)-target_start;
    // Сохраняем долю шкалы (с округлением вниз), а не старое число очков:
    // иначе остаток более длинного уровня может вернуть уже списанный уровень.
    // На верхнем пределе (10000) следующего уровня нет, прогресс равен нулю.
    const int progress=span>0 ? std::clamp(m_experience-start,0,span-1) : 0;
    m_experience=target_start+(span>0 ? static_cast<int>(static_cast<int64_t>(progress)*target_span/span) : 0);
    return true;
}

std::string Inventory::serialize() const {
    std::ostringstream out;
    out << "sel " << m_selected_index << "\n";
    out << "xp " << m_experience << "\n";
    auto write_extra = [&](char group, size_t i, const Item_Stack& stack) {
        if(!valid_anvil_work(stack)||!valid_leather_color(stack))throw std::runtime_error("Invalid inventory item metadata");
        if(stack.leather_color){out<<"leather_color "<<group<<' '<<i<<' ';Silk_Text::write_leather_color(out,stack.leather_color);out<<'\n';}
        if(stack.anvil_work)out<<"anvil_work "<<group<<' '<<i<<" 1 "<<unsigned(stack.anvil_work)<<'\n';
        if(stack.survey_id)out<<"survey "<<group<<' '<<i<<' '<<stack.survey_id<<'\n';
        if(!stack.custom_name.empty())out<<"name "<<group<<" "<<i<<" "<<std::quoted(sanitize_item_name(stack.custom_name))<<"\n";
        const auto ranks=Enchanting::rank_rows(stack);
        if(!ranks)throw std::runtime_error("Invalid inventory enchantment ranks");
        if(ranks->count){
            out<<"ench2 "<<group<<' '<<i<<' ';
            Silk_Text::write_rank_rows(out,*ranks);
            out<<'\n';
        }
    };
    for (size_t i = 0; i < m_hotbar.size(); ++i) {
        if (m_hotbar[i].is_empty()) continue;
        if((m_hotbar[i].book||m_hotbar[i].coffer)&&(Enchanting::has_rank_data(m_hotbar[i])||m_hotbar[i].anvil_work||m_hotbar[i].leather_color))
            throw std::runtime_error("Invalid ranks on inventory payload");
        if(m_hotbar[i].book){out<<"player_book h "<<i<<' '<<static_cast<unsigned>(m_hotbar[i].type)<<' ';Silk_Text::write_book_hex(out,m_hotbar[i]);out<<'\n';continue;}
        if(m_hotbar[i].coffer){out<<"coffer h "<<i<<' ';Coffer_Payload::write_hex(out,m_hotbar[i]);out<<'\n';continue;}
        out << "h " << i << " " << static_cast<int>(m_hotbar[i].type) << " " << m_hotbar[i].count << "\n";
        if (m_hotbar[i].damage > 0) out << "hd " << i << " " << m_hotbar[i].damage << "\n";
        write_extra('h',i,m_hotbar[i]);
    }
    for (size_t i = 0; i < m_storage.size(); ++i) {
        if (m_storage[i].is_empty()) continue;
        if((m_storage[i].book||m_storage[i].coffer)&&(Enchanting::has_rank_data(m_storage[i])||m_storage[i].anvil_work||m_storage[i].leather_color))
            throw std::runtime_error("Invalid ranks on inventory payload");
        if(m_storage[i].book){out<<"player_book s "<<i<<' '<<static_cast<unsigned>(m_storage[i].type)<<' ';Silk_Text::write_book_hex(out,m_storage[i]);out<<'\n';continue;}
        if(m_storage[i].coffer){out<<"coffer s "<<i<<' ';Coffer_Payload::write_hex(out,m_storage[i]);out<<'\n';continue;}
        out << "s " << i << " " << static_cast<int>(m_storage[i].type) << " " << m_storage[i].count << "\n";
        if (m_storage[i].damage > 0) out << "sd " << i << " " << m_storage[i].damage << "\n";
        write_extra('s',i,m_storage[i]);
    }
    for (size_t i = 0; i < m_armor.size(); ++i) {
        if (m_armor[i].is_empty()) continue;
        out << "a " << i << " " << static_cast<int>(m_armor[i].type) << "\n";
        if (m_armor[i].damage > 0) out << "ad " << i << " " << m_armor[i].damage << "\n";
        write_extra('a',i,m_armor[i]);
    }
    // Сетка и реальные курсоры принадлежат игроку, а не графическому окну.
    for (size_t i = 0; i < m_amulets.size(); ++i) {
        if (m_amulets[i].is_empty()) continue;
        out << "amulet " << i << ' ' << static_cast<int>(m_amulets[i].type) << '\n';
        write_extra('m',i,m_amulets[i]);
    }
    auto write_return = [&](size_t index, const Item_Stack& v) {
        if (v.is_empty()) return;
        out << "ui_return " << index << ' ' << static_cast<int>(v.type) << ' ' << v.count
            << ' ' << v.damage << " 0 0 0 0 0 0 0 " << std::quoted(sanitize_item_name(v.custom_name));
        if(v.coffer){out<<' ';Coffer_Payload::write_hex(out,v);}
        if(v.survey_id)out<<' '<<v.survey_id;
        Silk_Text::write_suffix(out,v);
        out<<'\n';
    };
    for (size_t i=0; i<k_craft_size; ++i) write_return(i,m_craft_grid[i]);
    if (!m_carried_infinite) write_return(k_craft_size,m_carried);
    write_return(k_craft_size+1,m_pending_container_return);
    write_return(k_craft_size+2,m_offhand);
    if(!out)throw std::runtime_error("Invalid inventory item state");
    return out.str();
}

void Inventory::deserialize(const std::string& text) {
    m_offhand={};
    m_amulets={};
    struct Pending_Ranks {
        Enchanting::Rank_List list{};
        uint8_t work=0;
        uint32_t color=0;
        bool color_seen=false,color_invalid=false;
        bool seen=false,legacy=false,invalid=false,work_seen=false,work_invalid=false;
        bool count_clamped=false;
    };
    std::array<Pending_Ranks,k_hotbar_size+k_storage_size+k_armor_count+k_amulet_count> pending{};
    auto slot_key=[&](char group,size_t index)->std::optional<size_t>{
        if(group=='h'&&index<m_hotbar.size())return index;
        if(group=='s'&&index<m_storage.size())return k_hotbar_size+index;
        if(group=='a'&&index<m_armor.size())return k_hotbar_size+k_storage_size+index;
        if(group=='m'&&index<m_amulets.size())return k_hotbar_size+k_storage_size+k_armor_count+index;
        return {};
    };
    std::istringstream lines(text);
    std::string line;
    while(std::getline(lines,line)){
        std::istringstream in(line);
        std::string tag;if(!(in>>tag))continue;
        if(tag=="leather_color"){
            char group;size_t index;
            if(!(in>>group>>index))continue;
            const auto key=slot_key(group,index);if(!key)continue;
            auto& row=pending[*key];
            if(row.color_seen){row.color_invalid=true;continue;}
            row.color_seen=true;
            if(!Silk_Text::read_leather_color(in,row.color)){row.color_invalid=true;continue;}
            in>>std::ws;if(!in.eof())row.color_invalid=true;
            continue;
        }
        if(tag=="anvil_work"){
            char group;size_t index;
            if(!(in>>group>>index))continue;
            const auto key=slot_key(group,index);if(!key)continue;
            auto& row=pending[*key];
            if(row.work_seen){row.work_invalid=true;continue;}
            row.work_seen=true;
            if(!Silk_Text::read_anvil_work(in,row.work)){row.work_invalid=true;continue;}
            in>>std::ws;if(!in.eof())row.work_invalid=true;
            continue;
        }
        if(tag=="ench2"){
            char group;size_t index;
            if(!(in>>group>>index))continue;
            const auto key=slot_key(group,index);if(!key)continue;
            auto& row=pending[*key];
            if(row.seen){row.invalid=true;continue;}
            row.seen=true;
            if(!Silk_Text::read_rank_rows(in,row.list)){row.invalid=true;continue;}
            in>>std::ws;if(!in.eof())row.invalid=true;
            continue;
        }
        if(tag=="he"||tag=="se"||tag=="ae"||tag=="ench"||tag=="silk"||tag=="mend"||
           tag=="bowforce"||tag=="watercall"||tag=="sweep"||tag=="depth"||tag=="frost"||tag=="breath"){
            std::istringstream check(line);
            std::string kind;check>>kind;
            char group='?';size_t index=0;
            if(kind=="he"||kind=="se"||kind=="ae")group=kind[0];
            else check>>group;
            if(check>>index)if(const auto key=slot_key(group,index);key)pending[*key].legacy=true;
        }
        if(tag=="player_book"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);
            char where;size_t index;unsigned id;std::string hex;
            if(!(row>>where>>index>>id>>std::setw(2*Player_Book::max_bytes+1)>>hex)||id>=k_max_block_types)continue;
            row>>std::ws;if(!row.eof())continue;
            Item_Stack v{static_cast<Block_Types>(id),1};
            if(!Silk_Text::read_book_hex(hex,v))continue;
            if(where=='h'&&index<m_hotbar.size())m_hotbar[index]=std::move(v);
            if(where=='s'&&index<m_storage.size())m_storage[index]=std::move(v);
        } else if(tag=="coffer"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);char where;size_t index;
            Item_Stack v{Block_Types::Rift_Coffer,1};
            if(!(row>>where>>index)||!Coffer_Payload::read_token(row,v))continue;
            row>>std::ws;if(!row.eof())continue;
            if(where=='h'&&index<m_hotbar.size())m_hotbar[index]=std::move(v);
            if(where=='s'&&index<m_storage.size())m_storage[index]=std::move(v);
        } else if (tag == "ui_return") {
            std::string rest; std::getline(in,rest); std::istringstream row(rest);
            size_t index=0; int id=0; Item_Stack v;
            if (row >> index >> id >> v.count >> v.damage >> v.enchant_durability
                    >> v.enchant_efficiency >> v.enchant_fortune >> v.enchant_sharpness
                    >> v.enchant_protection >> v.enchant_looting >> v.enchant_feather_falling
                    >> std::quoted(v.custom_name)) {
                if (id>0 && id<static_cast<int>(k_max_block_types) && v.count>0 &&
                    index<=k_craft_size+2) {
                    v.type=static_cast<Block_Types>(id);
                    row>>std::ws;
                    if(v.type==k_filled_survey_map){
                        if(!(row>>v.survey_id)||!valid_survey_ref(v))continue;
                    }else if(!row.eof()&&!Silk_Text::starts_suffix(row.peek())&&!Coffer_Payload::read_token(row,v))continue;
                    if(!Silk_Text::read_suffix(row,v))continue;
                    row>>std::ws;if(!row.eof())continue;
                    if (v.count>max_stack_for(v.type)) continue;
                    v.custom_name=sanitize_item_name(v.custom_name);
                    v.damage=std::max(0,v.damage);
                    v.enchant_durability=std::clamp(v.enchant_durability,0,3);
                    v.enchant_efficiency=std::clamp(v.enchant_efficiency,0,5);
                    v.enchant_fortune=std::clamp(v.enchant_fortune,0,3);
                    v.enchant_sharpness=std::clamp(v.enchant_sharpness,0,5);
                    v.enchant_protection=std::clamp(v.enchant_protection,0,5);
                    v.enchant_looting=std::clamp(v.enchant_looting,0,3);
                    v.enchant_feather_falling=std::clamp(v.enchant_feather_falling,0,4);
                    if (index<k_craft_size) m_craft_grid[index]=std::move(v);
                    else if (index==k_craft_size) { m_carried=std::move(v);m_carried_infinite=false; }
                    else if(index==k_craft_size+1) m_pending_container_return=std::move(v);
                    else if(Block_Registry::get_instance().is_known(static_cast<Block_ID>(v.type))&&
                            !Block_Registry::get_instance().is_reserved(static_cast<Block_ID>(v.type))){
                        const int max=effective_max_durability(v);
                        if(max>0 ? v.damage<max : v.damage==0)m_offhand=std::move(v);
                    }
                }
            }
        } else if (tag == "xp") {
            int v=0; in >> v; m_experience=std::clamp(v,0,2000000000);
        } else if(tag=="survey"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);
            char group;size_t i;uint32_t id;
            if(row>>group>>i>>id){
                Item_Stack* dest=nullptr;
                if(group=='h'&&i<m_hotbar.size())dest=&m_hotbar[i];
                if(group=='s'&&i<m_storage.size())dest=&m_storage[i];
                if(dest&&dest->type==k_filled_survey_map&&dest->count==1&&id&&id<=k_max_survey_ref)
                    dest->survey_id=id;
            }
        } else if(tag=="name"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);char group;size_t i;std::string name;
            if(row>>group>>i>>std::quoted(name)){
                Item_Stack* dest=nullptr;
                if(group=='h'&&i<m_hotbar.size())dest=&m_hotbar[i];
                if(group=='s'&&i<m_storage.size())dest=&m_storage[i];
                if(group=='a'&&i<m_armor.size())dest=&m_armor[i];
                if(group=='m'&&i<m_amulets.size())dest=&m_amulets[i];
                if(dest&&!dest->is_empty()&&(max_stack_for(dest->type)==1||
                    (!pending[*slot_key(group,i)].count_clamped&&Item_Name::ordinary_stack(*dest))))
                    dest->custom_name=sanitize_item_name(name);
            }
        } else if(tag=="mend"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);
            char group;size_t index;int level;
            if(!(row>>group>>index>>level)||level!=1)continue;
            row>>std::ws;if(!row.eof())continue;
            Item_Stack* dest=nullptr;
            if(group=='h'&&index<m_hotbar.size())dest=&m_hotbar[index];
            if(group=='s'&&index<m_storage.size())dest=&m_storage[index];
            if(group=='a'&&index<m_armor.size())dest=&m_armor[index];
            if(dest&&!dest->is_empty()){
                const int previous=dest->enchant_mending;
                dest->enchant_mending=1;
                if(!valid_mending(*dest))dest->enchant_mending=previous;
            }
        } else if(tag=="bowforce"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);
            char group;size_t index;int level;
            if(!(row>>group>>index>>level)||level<1||level>5)continue;
            row>>std::ws;if(!row.eof())continue;
            Item_Stack* dest=nullptr;
            if(group=='h'&&index<m_hotbar.size())dest=&m_hotbar[index];
            if(group=='s'&&index<m_storage.size())dest=&m_storage[index];
            if(dest){
                const int previous=dest->enchant_bow_force;
                dest->enchant_bow_force=level;
                if(!valid_bow_force(*dest))dest->enchant_bow_force=previous;
            }
        } else if(tag=="watercall"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);
            char group;size_t index;int level;
            if(!(row>>group>>index>>level)||level<1||level>3)continue;
            row>>std::ws;if(!row.eof())continue;
            Item_Stack* dest=nullptr;
            if(group=='h'&&index<m_hotbar.size())dest=&m_hotbar[index];
            if(group=='s'&&index<m_storage.size())dest=&m_storage[index];
            if(dest){
                const int previous=dest->enchant_water_call;
                dest->enchant_water_call=level;
                if(!valid_water_call(*dest))dest->enchant_water_call=previous;
            }
        } else if(tag=="sweep"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);
            char group;size_t index;int level;
            if(!(row>>group>>index>>level)||level<1||level>3)continue;
            row>>std::ws;if(!row.eof())continue;
            Item_Stack* dest=nullptr;
            if(group=='h'&&index<m_hotbar.size())dest=&m_hotbar[index];
            if(group=='s'&&index<m_storage.size())dest=&m_storage[index];
            if(dest){
                const int previous=dest->enchant_sweep;
                dest->enchant_sweep=level;
                if(!valid_sweep(*dest))dest->enchant_sweep=previous;
            }
        } else if(tag=="depth"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);
            char group;size_t index;int level;
            if(!(row>>group>>index>>level)||level!=1)continue;
            row>>std::ws;if(!row.eof())continue;
            Item_Stack* dest=nullptr;
            if(group=='h'&&index<m_hotbar.size())dest=&m_hotbar[index];
            if(group=='s'&&index<m_storage.size())dest=&m_storage[index];
            if(group=='a'&&index<m_armor.size())dest=&m_armor[index];
            if(dest){
                const int previous=dest->enchant_depth_grip;
                dest->enchant_depth_grip=1;
                if(!valid_depth_grip(*dest))dest->enchant_depth_grip=previous;
            }
        } else if(tag=="frost"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);
            char group;size_t index;int level;
            if(!(row>>group>>index>>level)||level<1||level>2)continue;
            row>>std::ws;if(!row.eof())continue;
            Item_Stack* dest=nullptr;
            if(group=='h'&&index<m_hotbar.size())dest=&m_hotbar[index];
            if(group=='s'&&index<m_storage.size())dest=&m_storage[index];
            if(group=='a'&&index<m_armor.size())dest=&m_armor[index];
            if(dest&&!dest->is_empty()){
                int previous=dest->enchant_frost_step;
                dest->enchant_frost_step=level;
                if(!valid_frost_step(*dest))dest->enchant_frost_step=previous;
            }
        } else if(tag=="breath"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);
            char group;size_t index;int level;
            if(!(row>>group>>index>>level)||level<1||level>3)continue;
            row>>std::ws;if(!row.eof())continue;
            Item_Stack* dest=nullptr;
            if(group=='h'&&index<m_hotbar.size())dest=&m_hotbar[index];
            if(group=='s'&&index<m_storage.size())dest=&m_storage[index];
            if(group=='a'&&index<m_armor.size())dest=&m_armor[index];
            if(dest&&!dest->is_empty()){
                const int previous=dest->enchant_deep_breath;
                dest->enchant_deep_breath=level;
                if(!valid_deep_breath(*dest))dest->enchant_deep_breath=previous;
            }
        } else if(tag=="silk"){
            std::string rest;std::getline(in,rest);std::istringstream row(rest);
            char group;size_t index;
            if(!(row>>group>>index))continue;
            row>>std::ws;if(!row.eof())continue;
            Item_Stack* dest=nullptr;
            if(group=='h'&&index<m_hotbar.size())dest=&m_hotbar[index];
            if(group=='s'&&index<m_storage.size())dest=&m_storage[index];
            if(dest&&!dest->is_empty()){
                dest->enchant_silk_touch=1;
                if(!valid_silk_touch(*dest))dest->enchant_silk_touch=0;
            }
        } else if (tag == "ench") {
            char group='h'; size_t i=0;int e=0,f=0,sh=0,p=0,l=0,ff=0;
            if(!(in>>group>>i>>e>>f>>sh>>p>>l>>ff))continue;
            Item_Stack* dest = nullptr;
            if (group=='h' && i<m_hotbar.size()) dest=&m_hotbar[i];
            if (group=='s' && i<m_storage.size()) dest=&m_storage[i];
            if (group=='a' && i<m_armor.size()) dest=&m_armor[i];
            if (group=='m' && i<m_amulets.size()) dest=&m_amulets[i];
            if (dest && !dest->is_empty()) {
                dest->enchant_efficiency=std::clamp(e,0,5);dest->enchant_fortune=std::clamp(f,0,3);
                if(dest->enchant_fortune)dest->enchant_silk_touch=0;
                dest->enchant_sharpness=std::clamp(sh,0,5);dest->enchant_protection=std::clamp(p,0,5);
                dest->enchant_looting=std::clamp(l,0,3);dest->enchant_feather_falling=std::clamp(ff,0,4);
            }
        } else if (tag == "sel") {
            int v = 0; in >> v;
            if (v >= 0 && v < static_cast<int>(k_hotbar_size)) m_selected_index = v;
        } else if (tag == "h" || tag == "s") {
            size_t i = 0; int id = 0, count = 0; in >> i >> id >> count;
            std::vector<Item_Stack>& list = tag == "h" ? m_hotbar : m_storage;
            if (i < list.size() && id > 0 && id < static_cast<int>(k_max_block_types) && count > 0) {
                const auto type=static_cast<Block_Types>(id);
                const int limit=max_stack_for(type);
                // Preserve the legacy clamp; do not grant a label to an oversized source row.
                pending[*slot_key(tag[0],i)].count_clamped=count>limit;
                list[i]=Item_Stack{type,std::min(count,limit)};
            }
        } else if (tag == "amulet") {
            size_t index{};
            int id{};
            if (in >> index >> id && index < m_amulets.size() &&
                id > 0 && id < static_cast<int>(k_max_block_types)) {
                const auto type = static_cast<Block_Types>(id);
                if (is_amulet(type) && !has_amulet(type)) m_amulets[index] = {type,1};
            }
        } else if (tag == "a") {
            size_t i = 0; int id = 0; in >> i >> id;
            if (i < m_armor.size() && id > 0 && id < static_cast<int>(k_max_block_types) &&
                fits_armor_slot(Item_Stack{static_cast<Block_Types>(id), 1}, i)) {
                m_armor[i] = Item_Stack{static_cast<Block_Types>(id), 1};
            }
        } else if (tag == "ad") {
            size_t i = 0; int dmg = 0; in >> i >> dmg;
            if (i < m_armor.size() && !m_armor[i].is_empty()) m_armor[i].damage = std::max(0, dmg);
        } else if (tag == "he" || tag == "se") {
            size_t i = 0; int level = 0; in >> i >> level;
            std::vector<Item_Stack>& list = tag == "he" ? m_hotbar : m_storage;
            if (i < list.size() && !list[i].is_empty() && level > 0) {
                list[i].enchant_durability = std::clamp(level, 0, 3);
            }
        } else if (tag == "ae") {
            size_t i = 0; int level = 0; in >> i >> level;
            if (i < m_armor.size() && !m_armor[i].is_empty() && level > 0) {
                m_armor[i].enchant_durability = std::clamp(level, 0, 3);
            }
        } else if (tag == "hd" || tag == "sd") {
            size_t i = 0; int dmg = 0; in >> i >> dmg;
            std::vector<Item_Stack>& list = tag == "hd" ? m_hotbar : m_storage;
            if (i < list.size() && !list[i].is_empty()) list[i].damage = std::max(0, dmg);
        } else {
            std::string rest; std::getline(in, rest);
        }
    }
    auto restore_ranks=[&](char group,auto& slots){
        for(size_t i=0;i<slots.size();++i){
            const auto& row=pending[*slot_key(group,i)];
            if(row.seen&&!row.invalid&&!row.legacy&&!slots[i].is_empty())
                (void)Enchanting::restore_rank_rows(slots[i],{row.list.rows.data(),row.list.count});
            if(row.color_seen&&!row.color_invalid&&!slots[i].is_empty()){
                const auto previous=slots[i].leather_color;slots[i].leather_color=row.color;
                if(!valid_leather_color(slots[i]))slots[i].leather_color=previous;
            }
            if(row.work_seen&&!row.work_invalid&&!slots[i].is_empty()){
                const auto previous=slots[i].anvil_work;
                slots[i].anvil_work=row.work;
                if(!valid_anvil_work(slots[i]))slots[i].anvil_work=previous;
            }
        }
    };
    restore_ranks('h',m_hotbar);
    restore_ranks('s',m_storage);
    restore_ranks('a',m_armor);
    restore_ranks('m',m_amulets);
    const auto sanitize_special_enchantments=[](Item_Stack& slot){
        if(!valid_mending(slot))slot.enchant_mending=0;
        if(!valid_depth_grip(slot))slot.enchant_depth_grip=0;
        if(!valid_bow_force(slot))slot.enchant_bow_force=0;
        if(!valid_water_call(slot))slot.enchant_water_call=0;
        if(!valid_sweep(slot))slot.enchant_sweep=0;
        // A legacy damage or enchantment row may follow the name.
        if(!slot.custom_name.empty()&&max_stack_for(slot.type)>1&&!Item_Name::ordinary_stack(slot))slot.custom_name.clear();
    };
    for(auto& slot:m_hotbar)sanitize_special_enchantments(slot);
    for(auto& slot:m_storage)sanitize_special_enchantments(slot);
    for(auto& slot:m_armor)sanitize_special_enchantments(slot);
    for(auto& slot:m_hotbar)if(!valid_survey_ref(slot)||!valid_book_payload(slot))slot={};
    for(auto& slot:m_storage)if(!valid_survey_ref(slot)||!valid_book_payload(slot))slot={};

}

Item_Stack* Inventory::get_panel_slot_mutable(size_t index) {
    if (index >= k_panel_slot_count) return nullptr;
    return index >= k_panel_hotbar_start ? &m_hotbar[index - k_panel_hotbar_start]
                                         : &m_storage[index];
}

void Inventory::quick_move_panel(size_t index) {
    Item_Stack* slot = get_panel_slot_mutable(index);
    if (!slot || slot->is_empty()) return;
    // Из хранилища — в хотбар, из хотбара — в хранилище.
    std::vector<Item_Stack>& target = index >= k_panel_hotbar_start ? m_storage : m_hotbar;
    const int added = Item_Stack_Transfer::insert(target, *slot);
    slot->count -= added;
    if (slot->count <= 0) *slot = Item_Stack{};
}

void Inventory::quick_move_craft_slot(size_t index) {
    if (index >= k_craft_size) return;
    Item_Stack& cell = m_craft_grid[index];
    if (cell.is_empty()) return;
    const int added = try_add_stack(cell);
    cell.count -= added;
    if (cell.count <= 0) cell = Item_Stack{};
}

void Inventory::quick_craft_output(Recipe_Craft_Notice notice) {
    for (int guard = 0; guard < 64; ++guard) {
        const auto dye=Item_Craft_Transform::plan(m_craft_grid);
        const auto copy=dye?std::nullopt:Document_Copy::plan(m_craft_grid);
        const auto* recipe=(copy||dye)?nullptr:matching_craft_recipe();
        if(!notice.policy.permits(recipe))return;
        const Item_Stack result=dye?*dye:copy?Document_Copy::output(m_craft_grid,*copy):
            recipe?Item_Stack{recipe->output_type,recipe->output_count}:Item_Stack{};
        if (result.is_empty()) return;
        if (!try_add_stack_exact(result)) return;
        if(dye){Item_Craft_Transform::pay(m_craft_grid);return;}
        if(copy) {
            Document_Copy::pay(m_craft_grid,*copy);
            continue;
        }
        for (Item_Stack& cell : m_craft_grid) {
            if (cell.is_empty()) continue;
            if (--cell.count <= 0) cell = Item_Stack{};
        }
        notice(recipe);
    }
}
