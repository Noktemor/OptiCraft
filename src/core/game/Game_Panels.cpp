#include "mobs/village/Village_Offer_Value.h"
#include "mobs/village/Village_Trade_Reward.h"
#include "world/decoration/Headwear_Rules.h"
#include "utils/text/Localization.h"
#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"

#include "core/app/Application.h"
#include "core/game/Hud_Item_Slot.h"
#include "hud/layouts/Panel_Layouts.h"
#include "utils/configs/Config_Camera.h"
#include "utils/configs/Config_Capture.h"
#include "utils/configs/Config_Effects.h"
#include "utils/configs/Config_Items.h"
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_Window.h"
#include "utils/configs/Config_World.h"
#include "utils/logging/Logger.h"
#include "utils/text/Localization.h"
#include "world/crafting/Smelting.h"
#include "world/crafting/Furnace_Experience.h"
#include "world/survey/Ocean_Chart.h"
#include "world/enchanting/Enchanting.h"
#include "world/enchanting/Loaded_Shelf_Circle.h"
#include "world/enchanting/Anvil_Wear.h"
#include "world/structures/Beacon_Logic.h"
#include "entities/hostile/Zombie_Weapon.h"
#include "world/logic/Copper_Assembler.h"
#include "world/logic/Copper_Meter.h"
#include "world/logic/Hopper.h"
#include "world/storage/Diagnostic_Inventory_Edit.h"
#include <algorithm>
#include <charconv>
#include <random>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <iomanip>
#include <iterator>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>

namespace {
std::mt19937& chart_trade_rng(){
    static thread_local std::mt19937 rng{0x9f46e12bu};
    return rng;
}
Ocean_Chart::Reward_Hook chart_reward(Village_Trade_Reward::Reward& reward){
    using R=Village_Trade_Reward::Reward;
    return reward.drops?Ocean_Chart::Reward_Hook{R::prepare_callback,R::commit_callback,&reward}:Ocean_Chart::Reward_Hook{};
}
void trace_enchant_view(int tier, uint32_t seed,Shelf_Circle::Snapshot shelves,
                        const std::array<Enchanting::Offer,3>& offers){
    if(!std::getenv("OPTICRAFT_CMDFILE"))return;
    try{
        struct Key {
            int tier=0; uint32_t seed=0;
            Shelf_Circle::Snapshot shelf{};
            std::array<Enchanting::Offer,3> options{};
            bool operator==(const Key&) const=default;
        };
        static thread_local Key last{};
        const Key next{tier,seed,shelves,offers};
        if(last==next)return;
        last=next;
        auto line="[Scribe Shelf] view tier="+std::to_string(tier)+" active="+std::to_string(shelves.active())+
                  " mask="+std::to_string(shelves.mask)+" seed="+std::to_string(seed)+" options=";
        for(const auto& o:offers)line+=std::to_string(int(o.kind))+':'+std::to_string(o.level)+':'+
            std::to_string(o.required_level)+':'+std::to_string(o.xp_cost)+':'+std::to_string(o.lapis_cost)+':'+
            std::to_string(o.available)+',';
        LOG_INFO(line);
    }catch(...){}
}
unsigned anvil_wear_roll() {
    // Diagnostics can force the outcome only in the existing command-file
    // smoke runner. Ordinary saves, seeds and renderer choice do not bias it.
    if(std::getenv("OPTICRAFT_CMDFILE")){
        if(const char* override_value=std::getenv("OPTICRAFT_ANVIL_WEAR_SMOKE")){
            const std::string_view input{override_value};
            unsigned roll=0;
            const auto end=input.data()+input.size();
            const auto result=std::from_chars(input.data(),end,roll);
            if(result.ec==std::errc{}&&result.ptr==end&&roll<100)return roll;
        }
    }
    static thread_local std::mt19937 rng([]{
        auto seed=static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        try{seed^=std::random_device{}();}catch(...){}
        return seed;
    }());
    return std::uniform_int_distribution<unsigned>(0,99)(rng);
}

std::string enchantment_label(const Enchanting::Offer& offer) {
    using namespace Enchanting;
    const auto* d=definition(offer.kind);
    if(!d)return std::string(name(offer.kind))+" "+std::to_string(offer.level);
    // The old decimal-only treasure labels used English even when a
    // localized inventory tooltip existed; normal new records use their key.
    const bool localized=!d->key.empty()&&(!d->legacy||d->table_number!=Number_Style::Decimal);
    const auto label=localized?tr(std::string(d->key)):std::string(d->name);
    const auto rank=rank_caption(d->table_number,offer.level);
    return rank.empty()?label:label+" "+rank;
}
}

bool Game::minimap_panel_open() const {return m_minimap.panel!=Minimap::Panel::None;}

void Game::publish_panel_state() noexcept {
    m_frontend_panels.publish({inventory_panel_open(),is_container_open(),minimap_panel_open(),m_crypt_menu});
}
void Game::handle_minimap_panel(){
    using K=Minimap_Panel_Input::Key;
    Simulation_Ui_Action_Inbox::Action action;
    action.kind=Simulation_Ui_Action_Inbox::Kind::Minimap_Panel;
    auto key=[&](int glfw,K command){if(m_input_ptr->is_key_pressed(glfw))action.minimap.keys|=command;};
    key(GLFW_KEY_ESCAPE,K::Close);key(GLFW_KEY_U,K::Close);key(GLFW_KEY_F8,K::Close);
    key(GLFW_KEY_UP,K::Up);key(GLFW_KEY_DOWN,K::Down);key(GLFW_KEY_LEFT,K::Left);key(GLFW_KEY_RIGHT,K::Right);key(GLFW_KEY_ENTER,K::Enter);
    key(GLFW_KEY_TAB,K::Group);key(GLFW_KEY_S,K::Sort);key(GLFW_KEY_B,K::Add);key(GLFW_KEY_SPACE,K::Visible);key(GLFW_KEY_G,K::Global);
    key(GLFW_KEY_C,K::Color);key(GLFW_KEY_DELETE,K::Remove);key(GLFW_KEY_F2,K::Rename);key(GLFW_KEY_F3,K::Move);key(GLFW_KEY_F4,K::EditGroup);key(GLFW_KEY_F5,K::Symbol);
    action.minimap.scroll=m_input_ptr->get_scroll_delta();
    action.minimap.click=m_input_ptr->is_mouse_button_pressed(GLFW_MOUSE_BUTTON_LEFT);
    if(action.minimap.empty())return;
    const auto ticket=m_ui_actions.ticket();
    const auto size=get_window_size();const auto cursor=get_cursor_position();
    action.width=size.x;action.height=size.y;action.cursor_x=cursor.x;action.cursor_y=cursor.y;
    if(!m_frame_input_targets.shown().minimap||ticket.generation!=m_frame_input_targets.shown().minimap_generation)return;
    if(!action.minimap.pressed(K::Close)&&(action.width!=m_frame_input_targets.shown().minimap_width||action.height!=m_frame_input_targets.shown().minimap_height))return;
    if(!action.minimap.capture(*m_frame_input_targets.shown().minimap,action.width,action.height,action.cursor_x,action.cursor_y))return;
    if(m_ui_actions.post(ticket,std::move(action))==Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)
        LOG_WARN("Minimap panel input queue full");
}

void Game::apply_minimap_panel(const Simulation_Ui_Action_Inbox::Action& action){
    using K=Minimap_Panel_Input::Key;
    auto& m=m_minimap;const auto& input=action.minimap;
    auto key=[&](K k){return input.pressed(k);};
    if(m.panel==Minimap::Panel::None||!input.valid)return;
    const bool settings=m.panel==Minimap::Panel::Settings;
    if(settings!=input.settings)return;
    auto finish=[&](bool save,std::optional<std::string> draft={}){
        Simulation_Ui_Action_Inbox::Frontend_Effect effect;
        effect.save_options=save;effect.chat_draft=std::move(draft);
        if(save){std::ostringstream out;m.write_options(out);effect.minimap_options=out.str();}
        m.panel=Minimap::Panel::None;m_ui_actions.reset_session();
        m_ui_actions.publish_effect(std::move(effect));
    };
    if(key(K::Close)){finish(true);return;}
    const auto p=m_player_ptr->get_position();
    const auto ordered=settings?std::vector<const Minimap::Marker*>{}:m.ordered_waypoints(p);
    if(!input.matches(settings,m.selection,ordered))return;
    if(settings){
        const int n=int(m.settings_lines().size());if(n<=0||n!=input.rows)return;
        if(input.clicked_same)m.adjust_setting(input.mouse_selection,1);
        m.selection=input.target;
        if(key(K::Left))m.adjust_setting(m.selection,-1);if(key(K::Right)||key(K::Enter))m.adjust_setting(m.selection,1);return;
    }
    // Changing list order and selecting a row require a fresh displayed list.
    if(key(K::Group)||key(K::Sort)){
        if(key(K::Group))m.cycle_group(1);if(key(K::Sort)){m.sort_order=(m.sort_order+1)%3;m.selection=0;}return;
    }
    if(key(K::Add)){m.add_waypoint(p);return;}
    const int n=int(ordered.size());if(!n){m.selection=0;return;}
    m.selection=input.target;
    const auto mark=*ordered[m.selection];
    if(key(K::Visible))m.edit_named(mark.name,[](auto& a){a.shown=!a.shown;});
    if(key(K::Global))m.edit_named(mark.name,[](auto& a){a.global=!a.global;});
    if(key(K::Color)){m.edit_named(mark.name,[](auto& a){constexpr uint32_t palette[]={0x55e5ed,0xe05aef,0xffda45,0xff5757,0x68da69,0xffffff};auto it=std::find(std::begin(palette),std::end(palette),a.color);a.color=it==std::end(palette)||++it==std::end(palette)?palette[0]:*it;});}
    if(key(K::Remove)){m.remove_named(mark.name);m.selection=std::max(0,m.selection-1);return;}
    if(key(K::Enter)&&m_game_mode==Game_Mode::Creative){std::ostringstream cmd;cmd<<"waypoint tp "<<std::quoted(mark.name);finish(false);run_command(cmd.str());return;}
    if(key(K::Rename)||key(K::Move)||key(K::EditGroup)||key(K::Symbol)){
        std::ostringstream cmd;
        if(key(K::Rename))cmd<<"/waypoint rename "<<std::quoted(mark.name)<<' ';
        else if(key(K::Move))cmd<<"/waypoint move "<<mark.pos.x<<' '<<mark.pos.y<<' '<<mark.pos.z<<' '<<std::quoted(mark.name);
        else if(key(K::EditGroup))cmd<<"/waypoint group "<<std::quoted(mark.group)<<' '<<std::quoted(mark.name);
        else cmd<<"/waypoint symbol "<<std::quoted(mark.symbol.empty()?"?":mark.symbol)<<' '<<std::quoted(mark.name);
        finish(false,cmd.str());
    }
}

// ============================================================================
//  Окно инвентаря и контейнеры (одна универсальная панель слотов)
// ============================================================================
namespace {
    constexpr int k_hotbar_start = static_cast<int>(Inventory::k_panel_hotbar_start);
}

Game::Panel_View Game::build_inventory_panel() const {
    Panel_View v;
    const bool creative = m_game_mode == Game_Mode::Creative;
    if (creative) {
        static constexpr const char* category_keys[] = {
            "panel.category.building", "panel.category.decoration", "panel.category.nature",
            "panel.category.equipment", "panel.category.copper", "panel.category.mobs", "panel.inventory"
        };
        const size_t section = m_inventory_ptr->get_creative_category();
        v.layout = Panel_Layouts::inventory_creative(m_inventory_ptr->get_page_count(),
                                                     m_inventory_ptr->get_current_page(), k_hotbar_start,
                                                     static_cast<int>(section), tr(category_keys[section]));
        static constexpr Block_Types icons[]={Block_Types::Cobblestone,Block_Types::Torch,Block_Types::Rose,Block_Types::Iron_Helmet,Block_Types::Copper_Wire,Block_Types::Pig_Spawn_Egg,Block_Types::Chest};
        for(size_t i=0;i<7;++i){v.layout.category_icons[i]=make_hud_slot({icons[i],1});v.layout.category_icons[i].name=tr(category_keys[i]);}
    } else {
        v.layout = Panel_Layouts::inventory_survival(k_hotbar_start);
    }

    if(v.layout.player_preview){
        for(size_t i=0;i<Inventory::k_armor_count;++i){
            const auto item=m_inventory_ptr->get_armor_slot(i);
            if(!item.is_empty()&&!Headwear_Rules::cosmetic(item.type)&&
               get_block_props(item.type).armor_slot==static_cast<Armor_Slot>(size_t(Armor_Slot::Head)+i)){
                v.layout.preview_armor[i]=item.type;
                v.layout.preview_armor_color[i]=item.leather_color;
            }
        }
        const auto head=m_inventory_ptr->get_armor_slot(0);
        if(!head.is_empty()&&Headwear_Rules::cosmetic(head.type)){
            bool rotated=false;
            v.layout.preview_headwear_uv=get_block_props(head.type).resolve_face_uv(Block_Face::neg_z,0,rotated);
        }
    }
    using namespace Panel_Layouts::Panel_Slot_Ids;
    for (const Hud_Panel_Slot& slot : v.layout.slots) {
        if (slot.id >= k_inventory_craft_base && slot.id < k_inventory_craft_base + k_inventory_craft_count) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_craft_slot(static_cast<size_t>(slot.id - k_inventory_craft_base))));
        } else if (slot.id == k_inventory_craft_output) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->peek_craft_output(craft_policy())));
        } else if (slot.id==k_inventory_offhand) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->offhand()));
        } else if (slot.id >= k_inventory_amulet_base && slot.id < k_inventory_amulet_base + k_inventory_amulet_count) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_amulet_slot(static_cast<size_t>(slot.id - k_inventory_amulet_base))));
        } else if (slot.id >= k_inventory_armor_base && slot.id < k_inventory_armor_base + k_inventory_armor_count) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_armor_slot(static_cast<size_t>(slot.id - k_inventory_armor_base))));
        } else if (slot.id >= k_creative_palette_base && slot.id < k_creative_palette_base + k_creative_palette_count) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_palette_slot(static_cast<size_t>(slot.id - k_creative_palette_base)), true));
        } else {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_panel_slot(static_cast<size_t>(slot.id))));
        }
    }
    return v;
}

void Game::draw_inventory_overlay(const Game_Frame_View& frame) {
    if(!frame.ui || !frame.ui->panel) return;
    const auto& v=*frame.ui->panel;
    if(v.kind!=Game_Panel_Frame::Kind::Inventory) return;
    const glm::vec2 cursor=get_cursor_position();
    const int w=m_window_ptr->get_width(),h=m_window_ptr->get_height();
    const int hovered=Hud::get_panel_slot_at(w,h,v.layout,cursor.x,cursor.y);
    m_hud_ptr->draw_panel_screen(w,h,m_renderer_ptr->get_texture_atlas(),v.layout,v.slots,hovered,
        v.carried?&*v.carried:nullptr,cursor.x,cursor.y,v.title);
    if(v.layout.player_preview && v.layout.preview_model) draw_inventory_model_preview(v.layout,frame);
    m_frame_input_targets.draft().panel.presented(v,w,h);
}

// Модель игрока в окне инвентаря: своя камера, поворот покачивается. Рисуется поверх плоской рамки.
void Game::draw_inventory_model_preview(const Hud_Panel_Layout& layout,const Game_Frame_View& frame) {
    if(!frame.player_model || !frame.player_model->preview.model) return;
    if (m_window_ptr->is_vulkan()) return; // GL model preview not yet ported
    Shader* mob_shader = m_renderer_ptr->get_mob_shader();
    if (!mob_shader) return;
    const int w = m_window_ptr->get_width(), h = m_window_ptr->get_height();
    const Hud_Rect panel = Hud::get_panel_rect(w, h, layout);
    const float s = Hud::get_panel_scale(w, h, layout);
    const int x = static_cast<int>(std::floor(panel.x + layout.preview_rect.x * s));
    const int y_top = static_cast<int>(std::floor(panel.y + layout.preview_rect.y * s));
    const int rw = static_cast<int>(std::ceil(layout.preview_rect.w * s));
    const int rh = static_cast<int>(std::ceil(layout.preview_rect.h * s));
    if (rw <= 0 || rh <= 0) return;

    const float yaw = 25.0f * std::sin(static_cast<float>(glfwGetTime()) * 0.8f);
    const glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.9f, 3.6f), glm::vec3(0.0f, 0.9f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 projection = glm::perspective(glm::radians(30.0f), static_cast<float>(rw) / static_cast<float>(rh), 0.1f, 20.0f);

    m_renderer_ptr->begin_sub_viewport(x, y_top, rw, rh, h);
    Player_Model::render_preview(*frame.player_model,*mob_shader,view,projection,frame.environment.ambient,yaw);
    m_renderer_ptr->end_sub_viewport(w, h);
}

void Game::post_ui_action(Simulation_Ui_Action_Inbox::Kind kind, bool right, int page) {
    Simulation_Ui_Action_Inbox::Action action;
    action.kind = kind;
    action.right = right;
    if(kind==Simulation_Ui_Action_Inbox::Kind::Inventory_Click||kind==Simulation_Ui_Action_Inbox::Kind::Container_Click)
        action.click_ms=uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    if(kind==Simulation_Ui_Action_Inbox::Kind::Inventory_Hotbar_Swap||kind==Simulation_Ui_Action_Inbox::Kind::Container_Hotbar_Swap)action.hotbar_slot=page;
    else action.page_direction = page;
    const auto cursor = get_cursor_position();
    action.cursor_x = cursor.x;
    action.cursor_y = cursor.y;
    action.width = m_window_ptr->get_width();
    action.height = m_window_ptr->get_height();
    action.left_held = m_input_ptr->is_mouse_button_held(GLFW_MOUSE_BUTTON_LEFT);
    action.shift = m_input_ptr->is_key_held(GLFW_KEY_LEFT_SHIFT) ||
                   m_input_ptr->is_key_held(GLFW_KEY_RIGHT_SHIFT);
    const auto ticket=m_ui_actions.ticket();
    if(!m_frame_input_targets.shown().panel.accepts(kind!=Simulation_Ui_Action_Inbox::Kind::Container_Click&&kind!=Simulation_Ui_Action_Inbox::Kind::Container_Scroll&&kind!=Simulation_Ui_Action_Inbox::Kind::Container_Hotbar_Swap&&kind!=Simulation_Ui_Action_Inbox::Kind::Container_Drag_Move&&kind!=Simulation_Ui_Action_Inbox::Kind::Container_Drag_End,
        ticket.generation,action.width,action.height)) return;
    if (kind==Simulation_Ui_Action_Inbox::Kind::Container_Click && m_frame_input_targets.shown().enchant_tier>0 &&
        ticket.generation==m_frame_input_targets.shown().enchant_generation &&
        action.width==m_frame_input_targets.shown().enchant_width && action.height==m_frame_input_targets.shown().enchant_height) {
        // Геометрия кнопок не зависит от содержимого; используем последний снимок.
        Hud_Panel_Layout layout; layout.enchant_choices=true; layout.size=m_frame_input_targets.shown().enchant_size;
        const int index=Hud::get_panel_enchant_button_at(action.width,action.height,layout,action.cursor_x,action.cursor_y);
        if (index>=0 && index<3) {
            const auto& o=m_frame_input_targets.shown().enchant_offers[static_cast<size_t>(index)];
            action.enchant_seed=m_frame_input_targets.shown().enchant_seed; action.enchant_index=index;
            action.enchant_shelf_mask=m_frame_input_targets.shown().enchant_shelf_mask;
            action.enchant_tier=m_frame_input_targets.shown().enchant_tier; action.enchant_kind=static_cast<int>(o.kind);
            action.enchant_level=o.level; action.enchant_required_level=o.required_level;
            action.enchant_xp_cost=o.xp_cost; action.enchant_lapis_cost=o.lapis_cost;
            action.enchant_available=o.available;
        }
    }
    if ((kind==Simulation_Ui_Action_Inbox::Kind::Container_Click||kind==Simulation_Ui_Action_Inbox::Kind::Container_Hotbar_Swap) &&
        ticket.generation==m_frame_input_targets.shown().anvil_generation && action.width==m_frame_input_targets.shown().anvil_width &&
        action.height==m_frame_input_targets.shown().anvil_height) action.anvil_display_token=m_frame_input_targets.shown().anvil_token;
    if(kind==Simulation_Ui_Action_Inbox::Kind::Container_Click||kind==Simulation_Ui_Action_Inbox::Kind::Container_Scroll||kind==Simulation_Ui_Action_Inbox::Kind::Container_Hotbar_Swap){
        if(kind==Simulation_Ui_Action_Inbox::Kind::Container_Scroll&&m_frame_input_targets.shown().panel.kind!=Game_Panel_Frame::Kind::Trade)return;
        action.survey_enlarge_token=m_frame_input_targets.shown().panel.survey_enlarge_token;
        action.trade_token=m_frame_input_targets.shown().panel.trade_token;
        action.beacon_token=m_frame_input_targets.shown().panel.beacon_token;
    }
    const auto result = m_ui_actions.post(ticket, action);
    if (result == Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)
        LOG_WARN("UI action queue full: input not applied");
}

std::optional<std::uint64_t> Game::workbench_recipe_owner() const {
    if(m_game_mode!=Game_Mode::Survival||m_spectator||!m_inventory_ptr||!m_player_ptr||
       !m_player_ptr->is_alive()||!m_chunk_manager_ptr||!m_world_container.active()||
       !m_container_session.is_open())return std::nullopt;
    const auto& chunks=std::as_const(*m_chunk_manager_ptr);
    const auto& p=m_world_container.anchor();
    const auto* station=m_container_session.get_entity();
    if(!m_world_container.valid_for(chunks,m_player_ptr->get_position(),station)||
       station->type!=Block_Entity_Type::Crafting_Table||station->slots.size()!=9||
       chunks.get_loaded_block_world(p.x,p.y,p.z)!=Block_Types::Crafting_Table)return std::nullopt;
    const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
    const auto* chunk=chunks.get_chunk(c.x,c.y,c.z);
    if(!chunk)return std::nullopt;
    const auto instance=chunk->get_instance_id();
    if(m_workbench_recipe_book&&
       (m_workbench_recipe_anchor!=p||m_workbench_recipe_chunk_instance!=instance))return std::nullopt;
    return instance;
}

bool Game::request_panel_action(Simulation_Ui_Action_Inbox::Kind kind) {
    using K=Simulation_Ui_Action_Inbox::Kind;
    if(hardcore_dead()&&(kind==K::Inventory_Open||kind==K::Expedition_Open||kind==K::Workbench_Recipes_Open))return false;
    if(kind!=K::Inventory_Open&&kind!=K::Inventory_Close&&kind!=K::Container_Close&&
       kind!=K::Expedition_Open&&kind!=K::Workbench_Recipes_Open)return false;
    const auto ticket=m_ui_actions.ticket();
    if(kind==K::Workbench_Recipes_Open &&
       (!m_frame_input_targets.shown().panel.workbench_recipes||
        m_frame_input_targets.shown().panel.generation!=ticket.generation))return false;
    if(kind==K::Container_Close && (!m_frame_input_targets.shown().panel.kind ||
        *m_frame_input_targets.shown().panel.kind==Game_Panel_Frame::Kind::Inventory || m_frame_input_targets.shown().panel.generation!=ticket.generation))return false;
    Simulation_Ui_Action_Inbox::Action action;action.kind=kind;
    const auto result=m_ui_actions.post(ticket,action);
    if(result==Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)LOG_WARN("Panel lifecycle queue full");
    // Opening inventory cancels already captured gameplay actions, as before
    // the move to the UI queue. No mutation of live inventory here.
    if((kind==K::Inventory_Open||kind==K::Expedition_Open||kind==K::Workbench_Recipes_Open)&&
       result==Simulation_Ui_Action_Inbox::Post_Result::Accepted)m_gameplay_inputs.reset();
    return result==Simulation_Ui_Action_Inbox::Post_Result::Accepted;
}

void Game::apply_panel_frontend_effect(){
    auto effect=m_ui_actions.take_effect();if(!effect)return;
    if(effect->save_options)save_options_with_minimap(effect->minimap_options);
    if(effect->chat_draft){open_chat(true);m_chat.set_draft(std::move(*effect->chat_draft));}
    // Cursor state follows the acknowledged panel state in Application.
}

void Game::process_ui_actions(int width,int height) {
    if(death_return_pending()){m_ui_actions.reset_session();return;}
    if(m_workbench_recipe_book&&!workbench_recipe_owner()){
        // This modal holds a specific chunk instance and table. Never leave
        // it (or the old session) attached to a replacement after validation.
        if(m_world_container.active())detach_world_container();
        else{close_crypt_menu();m_ui_actions.reset_session();}
    }
    for (std::size_t n = 0; n < Simulation_Ui_Action_Inbox::k_frame_budget; ++n) {
        const auto next = m_ui_actions.take_one();
        if (!next) break;
        const auto& action = *next;
        if (!m_ui_actions.current(action.generation)) break; // panel/world changed during dispatch
        if (Simulation_Ui_Action_Inbox::is_anvil_text(action.kind)) {
            apply_anvil_text(action);
            continue; // text commands have no pixel coordinates
        }
        using K=Simulation_Ui_Action_Inbox::Kind;
        if(action.kind>=K::Book_Character&&action.kind<=K::Book_Escape){apply_book_input(action);continue;}
        if(action.kind>=K::Sign_Character&&action.kind<=K::Sign_Cancel){
            apply_sign_input(action);continue;
        }
        if(action.kind==K::Inventory_Open){if(!m_inventory_panel_open&&!is_container_open()&&!minimap_panel_open()&&!m_crypt_menu)on_inventory_opened();continue;}
        if(action.kind==K::Expedition_Open){
            if(!m_crypt_menu&&!m_inventory_panel_open&&!is_container_open()&&!minimap_panel_open()){
                m_crypt_menu=true;m_crypt_atlas=false;m_crypt_confirm=false;
                m_crypt_menu_feedback.clear();m_crypt_menu_error=false;m_ui_actions.reset_session();
            }
            continue;
        }
        if(action.kind==K::Workbench_Recipes_Open){
            if(!m_crypt_menu&&!m_inventory_panel_open&&!minimap_panel_open())
                if(const auto instance=workbench_recipe_owner()){
                    m_crypt_menu=true;m_workbench_recipe_book=true;
                    m_workbench_recipe_anchor=m_world_container.anchor();
                    m_workbench_recipe_chunk_instance=*instance;
                    m_notebook_tab=Notebook_Tab::Recipes;m_crypt_atlas=false;m_crypt_confirm=false;
                    m_crypt_menu_feedback.clear();m_crypt_menu_error=false;
                    m_recipe_query.clear();refresh_recipe_matches();
                    m_ui_actions.reset_session();
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Recipe book] Workbench journal opened");
                }
            continue;
        }
        if(action.kind==K::Recipe_Character||action.kind==K::Recipe_Backspace){
            if(m_crypt_menu&&m_notebook_tab==Notebook_Tab::Recipes)edit_recipe_search(action);
            continue;
        }
        if(action.kind==K::Expedition_Action){
            if(m_crypt_menu&&(action.expedition==Crypt_Menu::Action::Close||(action.width==width&&action.height==height)))
                apply_crypt_menu(action);
            continue;
        }
        if(action.kind==K::Inventory_Close){if(m_inventory_panel_open)on_inventory_closed();continue;}
        if(action.kind==K::Container_Close){if(is_container_open())close_container();continue;}
        if(action.kind==K::Minimap_Panel){
            if(action.minimap.pressed(Minimap_Panel_Input::Close)||(action.width==width&&action.height==height))apply_minimap_panel(action);
            continue;
        }
        // A resize can invalidate pixel-to-slot mapping; never hit a different slot.
        if (action.width != width || action.height != height) {
            if(action.kind==K::Inventory_Drag_Move||action.kind==K::Inventory_Drag_End||action.kind==K::Container_Drag_Move||action.kind==K::Container_Drag_End)m_pending_inventory_drag.reset();
            continue;
        }
        switch (action.kind) {
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Hotbar_Swap:
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Click:
            if (m_inventory_panel_open && !is_container_open()) apply_inventory_click(action);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Drag_Move:
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Drag_End:
            if(m_inventory_panel_open&&!is_container_open())apply_inventory_drag(action);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Release:
            if (m_inventory_panel_open && !is_container_open()) apply_inventory_release(action);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Page:
            if (m_inventory_panel_open && !is_container_open()) apply_inventory_page(action.page_direction);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Container_Scroll:
            if(m_villages.trade_open())apply_container_scroll(action);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Container_Drag_Move:
        case Simulation_Ui_Action_Inbox::Kind::Container_Drag_End:
            if(!m_inventory_panel_open&&!m_workbench_recipe_book&&m_container_session.is_open()&&!m_villages.trade_open())apply_container_drag(action);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Container_Hotbar_Swap:
        case Simulation_Ui_Action_Inbox::Kind::Container_Click:
            if (!m_inventory_panel_open && !m_workbench_recipe_book && is_container_open() && !m_anvil_name_input.editing(action.generation)) apply_container_click(action);
            break;
        default: break; // text handled above
        }
    }
    publish_panel_state();
}

void Game::inventory_click(bool right) {
    m_frontend_drag_button=right?GLFW_MOUSE_BUTTON_RIGHT:GLFW_MOUSE_BUTTON_LEFT;
    m_frontend_drag_cursor=get_cursor_position();
    m_frontend_drag_generation=m_frame_input_targets.shown().panel.generation;
    post_ui_action(Simulation_Ui_Action_Inbox::Kind::Inventory_Click, right);
}

void Game::inventory_hotbar_swap(int index) {
    if(index>=0&&index<int(Inventory::k_hotbar_size))
        post_ui_action(Simulation_Ui_Action_Inbox::Kind::Inventory_Hotbar_Swap,false,index);
}
void Game::apply_inventory_click(const Simulation_Ui_Action_Inbox::Action& action) {
    const bool right = action.right;
    m_inventory_drag_origin=-1;
    m_pending_inventory_drag.reset();
    const auto previous=std::exchange(m_inventory_collect_click,Collect_Click{});
    const Panel_View v = build_inventory_panel();
    const glm::vec2 cursor{action.cursor_x, action.cursor_y};
    const int w = action.width, h = action.height;

    if(action.kind==Simulation_Ui_Action_Inbox::Kind::Inventory_Hotbar_Swap){
        if(action.hotbar_slot<0||action.hotbar_slot>=int(Inventory::k_hotbar_size))return;
        const int i=Hud::get_panel_slot_at(w,h,v.layout,cursor.x,cursor.y);
        if(i<0)return;
        const auto id=v.layout.slots[size_t(i)].id;
        using namespace Panel_Layouts::Panel_Slot_Ids;
        using T=Inventory::Hotbar_Target;
        if(id==k_inventory_craft_output){
            bool made=false;
            Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,[&](Inventory& i){
                made=i.craft_output_hotbar(size_t(action.hotbar_slot),craft_notice());});
            if(made){award_advancement(Advancements::Id::Craft);m_audio.play(Audio::Sound::Craft,{},.65f,2,true);
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Craft Hotbar] Personal");}
            return;
        }
        T target=T::Panel;size_t slot=0;
        if(id>=0&&id<int(Inventory::k_panel_slot_count))slot=size_t(id);
        else if(id>=k_inventory_craft_base&&id<k_inventory_craft_base+k_inventory_craft_count){target=T::Craft;slot=size_t(id-k_inventory_craft_base);}
        else if(id>=k_inventory_armor_base&&id<k_inventory_armor_base+k_inventory_armor_count){target=T::Armor;slot=size_t(id-k_inventory_armor_base);}
        else if(id>=k_inventory_amulet_base&&id<k_inventory_amulet_base+k_inventory_amulet_count){target=T::Amulet;slot=size_t(id-k_inventory_amulet_base);}
        else if(id==k_inventory_offhand)target=T::Offhand;
        else return; // output, palette and trash are not owned slots
        bool swapped=false;
        Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,[&](Inventory& inv){
            swapped=inv.swap_hotbar(target,slot,size_t(action.hotbar_slot));});
        if(swapped){
            sync_thorn_crown();m_player_actions.reset_shield();
            m_audio.play(Audio::Sound::Click,{},.35f,1,true);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Inventory Hotbar] slot="+std::to_string(id)+" key="+std::to_string(action.hotbar_slot+1));
        }
        return;
    }
    const int category = Hud::get_panel_category_button_at(w, h, v.layout, cursor.x, cursor.y);
    if (category >= 0) {
        m_audio.play(Audio::Sound::Switch,glm::vec3(0),.35f,1,true);
        m_inventory_ptr->set_creative_category(static_cast<size_t>(category));
        return;
    }
    const int page_button = Hud::get_panel_page_button_at(w, h, v.layout, cursor.x, cursor.y);
    if (page_button >= 0) {
        m_audio.play(Audio::Sound::Switch,glm::vec3(0),.35f,1,true);
        apply_inventory_page(page_button == 0 ? -1 : 1);
        return;
    }
    const int index = Hud::get_panel_slot_at(w, h, v.layout, cursor.x, cursor.y);
    if (index < 0) return;
    const int id = v.layout.slots[static_cast<size_t>(index)].id;

    const auto mutate=[&](auto&& edit){
        Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,edit);
        sync_thorn_crown();
    };
    using namespace Panel_Layouts::Panel_Slot_Ids;
    // Only a second actual press in the same displayed slot and UI epoch
    // following a finite pickup can collect. A resize, slow click, different
    // slot, Shift/right-click or virtual catalog cannot trigger the gesture.
    const bool owned_slot=id>=0&&id<int(Inventory::k_panel_slot_count);
    const bool collect=m_game_mode==Game_Mode::Survival&&owned_slot&&!right&&!action.shift&&
        action.click_ms&&previous.ms&&previous.slot==id&&previous.generation==action.generation&&
        previous.width==w&&previous.height==h&&action.click_ms>=previous.ms&&action.click_ms-previous.ms<=250&&
        m_inventory_ptr->has_carried_stack()&&m_inventory_ptr->get_panel_slot(id).is_empty();
    if(collect){
        int moved=0;
        mutate([&](Inventory& i){moved=i.collect_matching_owned();});
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Inventory Collect] moved="+std::to_string(moved));
        return;
    }
    if(action.click_ms&&!action.shift&&m_game_mode==Game_Mode::Survival&&
       m_inventory_ptr->has_carried_stack()){
        if(auto target=inventory_drag_index(id);target&&m_inventory_ptr->can_drag_into(*target)){
            auto& pending=m_pending_inventory_drag.emplace();
            pending.origin=action;pending.order[0]=*target;pending.count=1;
            return; // Single click is committed on release; multi-slot gesture is one transaction.
        }
    }
    if(id==k_inventory_craft_output){
        auto ingredients=[&](){int n=0;for(size_t i=0;i<Inventory::k_craft_size;++i)n+=m_inventory_ptr->get_craft_slot(i).count;return n;};
        int before=ingredients();bool shift=!right && action.shift;
        mutate([&](Inventory& i){if(shift)i.quick_craft_output(craft_notice());else i.click_craft_output(craft_notice());});
        if(ingredients()<before){
            award_advancement(Advancements::Id::Craft);
            m_audio.play(Audio::Sound::Craft,glm::vec3(0),.65f,2,true);
        }
        return;
    }
    m_audio.play(Audio::Sound::Click,glm::vec3(0),.35f,1,true);
    auto is_craft_grid_id = [](int slot_id) {
        return slot_id >= k_inventory_craft_base && slot_id < k_inventory_craft_base + k_inventory_craft_count;
    };
    const bool shift = !right && action.shift;
    if(id==k_creative_trash){bool discarded=false;mutate([&](Inventory& i){discarded=i.discard_carried_creative();});if(discarded)m_audio.play(Audio::Sound::Trash,{},.6f,2,true);return;}
    if (id >= k_creative_palette_base && id < k_creative_palette_base + k_creative_palette_count) {
        bool discarded=false;
        mutate([&](Inventory& i){discarded=i.discard_carried_creative();if(!discarded)i.click_palette_slot(static_cast<size_t>(id-k_creative_palette_base),right);});
        if(discarded){m_audio.play(Audio::Sound::Trash,{},.6f,2,true);return;}
        if(!right&&m_inventory_ptr->has_carried_stack())m_inventory_drag_origin=id;
        return;
    }
    if(id>=k_inventory_amulet_base && id<k_inventory_amulet_base+k_inventory_amulet_count) {
        const auto slot=static_cast<size_t>(id-k_inventory_amulet_base);
        const auto before=m_inventory_ptr->get_amulet_slot(slot).type;
        mutate([&](Inventory& inventory){inventory.click_amulet_slot(slot);});
        if (before!=m_inventory_ptr->get_amulet_slot(slot).type)
            m_audio.play(Audio::Sound::Equip,{},.55f,2,true);
        return;
    }
    if(id==k_inventory_offhand){
        mutate([&](Inventory& i){i.click_offhand(right);});
        m_player_actions.reset_shield();
        return;
    }
    if (shift) {
        if (id >= 0 && id < static_cast<int>(Inventory::k_panel_slot_count)) mutate([&](Inventory& i){i.quick_move_panel(static_cast<size_t>(id));});
        else if (is_craft_grid_id(id)) mutate([&](Inventory& i){i.quick_move_craft_slot(static_cast<size_t>(id-k_inventory_craft_base));});
        else if (id == k_inventory_craft_output) mutate([](Inventory& i){i.quick_craft_output();});
        return;
    }

    if (id >= 0 && id < static_cast<int>(Inventory::k_panel_slot_count)) {
        const bool pickup=!right&&!m_inventory_ptr->has_carried_stack();
        mutate([&](Inventory& i){if(right)i.right_click_panel_slot(static_cast<size_t>(id));else i.click_panel_slot(static_cast<size_t>(id));});
        if(pickup&&m_inventory_ptr->has_carried_stack()){
            if(m_game_mode==Game_Mode::Creative)m_inventory_drag_origin=id;
            else if(action.click_ms)m_inventory_collect_click={id,w,h,action.generation,action.click_ms};
        }
    } else if (is_craft_grid_id(id)) {
        mutate([&](Inventory& i){i.click_craft_slot(static_cast<size_t>(id-k_inventory_craft_base),right);});
    } else if (id == k_inventory_craft_output) {
        mutate([](Inventory& i){i.click_craft_output();});
    } else if (id >= k_inventory_armor_base && id < k_inventory_armor_base + k_inventory_armor_count) {
        const auto idx=static_cast<size_t>(id-k_inventory_armor_base);
        if(m_inventory_ptr->binding_armor_locked(idx)){
            push_chat_message(tr("enchant.stone_oath.locked"));
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Stone Oath] Worn slot blocked "+std::to_string(idx));
            return;
        }
        const auto before=m_inventory_ptr->get_armor_slot(idx);
        mutate([&](Inventory& i){i.click_armor_slot(idx,right);});
        const auto after=m_inventory_ptr->get_armor_slot(idx);
        if(before.type!=after.type||before.count!=after.count)m_audio.play(Audio::Sound::Equip,{},.55f,2,true);
    }
}

std::optional<size_t> Game::inventory_drag_index(int id) noexcept {
    using namespace Panel_Layouts::Panel_Slot_Ids;
    if(id>=0&&id<int(Inventory::k_panel_slot_count))return size_t(id);
    if(id>=k_inventory_craft_base&&id<k_inventory_craft_base+k_inventory_craft_count)
        return Inventory::k_panel_slot_count+size_t(id-k_inventory_craft_base);
    return {};
}
void Game::apply_inventory_drag(const Simulation_Ui_Action_Inbox::Action& action){
    if(!m_pending_inventory_drag)return;
    auto& pending=*m_pending_inventory_drag;
    if(pending.origin.kind!=Simulation_Ui_Action_Inbox::Kind::Inventory_Click||pending.origin.generation!=action.generation||pending.origin.width!=action.width||pending.origin.height!=action.height||
       pending.origin.right!=action.right||!m_inventory_ptr->has_carried_stack()){
        m_pending_inventory_drag.reset();return;
    }
    const auto v=build_inventory_panel();
    const int hover=Hud::get_panel_slot_at(action.width,action.height,v.layout,action.cursor_x,action.cursor_y);
    if(hover>=0)if(auto target=inventory_drag_index(v.layout.slots[size_t(hover)].id);
       target&&m_inventory_ptr->can_drag_into(*target)&&pending.count<pending.order.size()&&
       std::find(pending.order.begin(),pending.order.begin()+pending.count,*target)==pending.order.begin()+pending.count)
        pending.order[pending.count++]=*target;
    if(action.kind!=Simulation_Ui_Action_Inbox::Kind::Inventory_Drag_End)return;
    auto finished=std::move(pending);m_pending_inventory_drag.reset();
    if(finished.count<=1){
        // Preserve the ordinary single-click semantics and do not open a new gesture.
        finished.origin.click_ms=0;
        apply_inventory_click(finished.origin);return;
    }
    int moved=0;
    Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,[&](Inventory& i){
        moved=i.distribute_owned({finished.order.data(),finished.count},finished.origin.right);
    });
    if(moved)m_audio.play(Audio::Sound::Click,{},.35f,1,true);
    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Inventory Distribute] slots="+std::to_string(finished.count)+" moved="+std::to_string(moved)+(finished.origin.right?" right":" left"));
}
void Game::update_frontend_drag(bool container) {
    if(m_frontend_drag_button>=0){
        if(m_frontend_drag_generation!=m_frame_input_targets.shown().panel.generation)m_frontend_drag_button=-1;
        else {
            const auto cursor=get_cursor_position();
            const bool right=m_frontend_drag_button==GLFW_MOUSE_BUTTON_RIGHT;
            if(!m_input_ptr->is_mouse_button_held(m_frontend_drag_button)){
                post_ui_action(container?Simulation_Ui_Action_Inbox::Kind::Container_Drag_End:Simulation_Ui_Action_Inbox::Kind::Inventory_Drag_End,right);
                m_frontend_drag_button=-1;
            }else if(cursor!=m_frontend_drag_cursor){
                m_frontend_drag_cursor=cursor;
                post_ui_action(container?Simulation_Ui_Action_Inbox::Kind::Container_Drag_Move:Simulation_Ui_Action_Inbox::Kind::Inventory_Drag_Move,right);
            }
        }
    }
}
void Game::inventory_release() {
    update_frontend_drag(false);
    if (m_frame_input_targets.shown().panel.inventory_dragging && !m_input_ptr->is_mouse_button_held(GLFW_MOUSE_BUTTON_LEFT))
        post_ui_action(Simulation_Ui_Action_Inbox::Kind::Inventory_Release);
}

void Game::apply_inventory_release(const Simulation_Ui_Action_Inbox::Action& action) {
    if(m_inventory_drag_origin<0||action.left_held)return;
    const int origin=m_inventory_drag_origin;m_inventory_drag_origin=-1;
    if(!m_inventory_ptr->has_carried_stack())return;
    const auto v=build_inventory_panel();
    const int index=Hud::get_panel_slot_at(action.width,action.height,v.layout,action.cursor_x,action.cursor_y);
    if(index>=0&&v.layout.slots[size_t(index)].id!=origin) {
        auto click = action;
        click.kind = Simulation_Ui_Action_Inbox::Kind::Inventory_Click;
        click.right = false;
        click.shift = false;
        apply_inventory_click(click);
    }
    m_inventory_drag_origin=-1;
}

void Game::inventory_change_page(int direction) {
    post_ui_action(Simulation_Ui_Action_Inbox::Kind::Inventory_Page, false, direction);
}

void Game::apply_inventory_page(int direction) {
    m_pending_inventory_drag.reset();
    m_inventory_collect_click={};
    if (direction > 0) m_inventory_ptr->next_page();
    else m_inventory_ptr->previous_page();
}

void Game::on_inventory_opened(){
    if(hardcore_dead())return;
    m_pending_inventory_drag.reset();
    m_inventory_collect_click={};
    m_ui_actions.reset_session();
    m_inventory_ptr->reveal_container_return();
    m_audio.play(Audio::Sound::InventoryOpen,{},.55f,2,true);
    m_inventory_panel_open.store(true,std::memory_order_release);}
void Game::on_inventory_closed() {
    m_pending_inventory_drag.reset();
    m_inventory_collect_click={};
    m_ui_actions.reset_session();
    m_inventory_drag_origin=-1;
    m_audio.play(Audio::Sound::InventoryClose,{},.55f,2,true);
    // Если панель закрыли, держа стак на курсоре (или оставив предметы в сетке крафта),
    // всё раскладывается обратно по инвентарю, а не исчезает.
    m_inventory_ptr->drop_carried_into_inventory();
    m_inventory_panel_open.store(false,std::memory_order_release);
}

Game::Panel_View Game::build_container_panel() const {
    Panel_View v;
    const size_t own = m_container_session.get_container_slot_count();
    const size_t paired = m_world_container.paired() ? m_world_container.paired()->slots.size() : 0;
    const size_t content_count = own + paired;
    const int offset = static_cast<int>(content_count);

    switch (m_container_session.get_type()) {
    case Block_Entity_Type::Expedition_Beacon: {
        namespace S=Panel_Layouts::Panel_Slot_Ids;using B=Block_Types;
        v.title=tr("beacon.title");v.layout=Panel_Layouts::beacon(k_hotbar_start);
        const auto p=m_world_container.anchor();const int tier=m_chunk_manager_ptr->expedition_beacon_level(p);
        const auto meta=m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z);
        const auto draft=m_beacon_draft.value_or(Beacon_Draft{Beacon_Logic::focus(meta,tier),Beacon_Logic::secondary(meta,tier)});
        const bool creative=m_inventory_ptr->get_mode()==Game_Mode::Creative;
        const auto payment=draft.payment>=0&&draft.payment<int(Inventory::k_panel_slot_count)?m_inventory_ptr->get_panel_slot(size_t(draft.payment)):Item_Stack{};
        const bool paid=Beacon_Logic::payment(payment.type)&&payment.type==draft.expected&&!payment.is_empty();
        const uint8_t choice=Beacon_Logic::configuration(draft.primary,draft.secondary);
        const bool ready=Beacon_Logic::valid_choice(draft.primary,draft.secondary,tier)&&choice!=meta&&(creative||paid);
        uint64_t token=1469598103934665603ull;const auto mix=[&](uint64_t n){token=(token^n)*1099511628211ull;};
        mix(draft.revision);mix(unsigned(tier));mix(meta);mix(choice);mix(unsigned(draft.payment+1));mix(unsigned(payment.type));mix(unsigned(payment.count));mix(creative);
        v.beacon_token=token?token:1;
        const glm::vec4 gold{.88f,.72f,.39f,1.f},green{.46f,.83f,.48f,1.f},muted{.52f,.52f,.55f,1.f},white{.9f,.88f,.84f,1.f};
        const std::array<std::string,5> names{tr("beacon.speed"),tr("beacon.jump"),tr("beacon.resistance"),tr("effect.haste"),tr("beacon.strength")};
        const std::array<B,5> icons{B::Sugar,B::Rabbit_Foot,B::Iron_Chestplate,B::Gold_Ingot,Zombie_Weapon::iron_sword};
        v.layout.labels.push_back({tier?tr(Beacon_Logic::configured(meta)?"beacon.tier":"beacon.unpaid",{std::to_string(tier),std::to_string(Beacon_Logic::range(tier))}):tr("beacon.inactive"),{12.f,21.f},tier?gold:muted});
        v.layout.labels.push_back({tr("beacon.primary"),{12.f,34.f},white});
        for(unsigned i=0;i<5;++i){
            const bool available=Beacon_Logic::unlocked(i,tier);
            v.layout.labels.push_back({names[i],{8.f+52.f*float(i),70.f},!available?muted:draft.primary==i?green:white});
        }
        v.layout.labels.push_back({tr("beacon.secondary"),{12.f,82.f},white});
        v.layout.labels.push_back({tr("beacon.none"),{9.f,115.f},draft.secondary==Beacon_Logic::Secondary::None?green:white});
        v.layout.labels.push_back({tr("beacon.regen"),{61.f,115.f},tier<4?muted:draft.secondary==Beacon_Logic::Secondary::Regeneration?green:white});
        v.layout.labels.push_back({tr("beacon.upgrade"),{136.f,115.f},tier<4?muted:draft.secondary==Beacon_Logic::Secondary::Upgrade?green:white});
        v.layout.labels.push_back({tr("beacon.confirm"),{234.f,118.f},ready?green:muted});
        v.layout.labels.push_back({creative?tr("beacon.free"):paid?tr("beacon.pay_one",{get_block_props(payment.type).name}):tr("beacon.choose_payment"),{12.f,129.f},paid||creative?gold:muted});
        for(auto& slot:v.layout.slots){
            if(slot.id>=S::k_beacon_primary&&slot.id<S::k_beacon_primary+5){
                const unsigned id=unsigned(slot.id-S::k_beacon_primary);slot.disabled=!Beacon_Logic::unlocked(id,tier);v.slots.push_back(make_hud_slot({icons[id],1}));
            }else if(slot.id==S::k_beacon_none){
                v.slots.push_back(make_hud_slot(Item_Stack{}));
            }else if(slot.id==S::k_beacon_regeneration||slot.id==S::k_beacon_upgrade){
                slot.disabled=tier<4;v.slots.push_back(make_hud_slot({slot.id==S::k_beacon_regeneration?B::Golden_Apple:B::Diamond,1}));
            }else if(slot.id==S::k_beacon_payment){
                slot.disabled=true;v.slots.push_back(make_hud_slot(paid?Item_Stack{payment.type,1}:Item_Stack{}));
            }else if(slot.id==S::k_beacon_confirm){
                slot.disabled=!ready;v.slots.push_back(make_hud_slot({B::Emerald,1}));
            }else{
                const auto item=m_inventory_ptr->get_panel_slot(size_t(slot.id));v.slots.push_back(make_hud_slot(item));
            }
        }
        return v;
    }
    case Block_Entity_Type::Copper_Dispenser:
    case Block_Entity_Type::Copper_Dropper:
    case Block_Entity_Type::Hopper:
        v.title = m_container_session.get_type()==Block_Entity_Type::Hopper?(m_freight_cargo?tr("panel.hopper_cart"):"Hopper"):m_container_session.get_type()==Block_Entity_Type::Copper_Dispenser?"Copper Dispenser":"Copper Dropper";
        v.layout = Panel_Layouts::chest(own, true, offset, k_hotbar_start);
        break;
    case Block_Entity_Type::Pack_Llama:
        v.title=tr("mob.llama");
        v.layout=Panel_Layouts::chest(own,true,offset,k_hotbar_start,std::max(1,int(own/3)));
        break;
    case Block_Entity_Type::Pack_Donkey:
        v.title=tr("panel.pack_donkey");
        v.layout=Panel_Layouts::chest(own,true,offset,k_hotbar_start,5);
        break;
    case Block_Entity_Type::Anchor_Vault:
        v.title=tr("panel.anchor_vault");
        v.layout=Panel_Layouts::chest(own,true,offset,k_hotbar_start);
        break;
    case Block_Entity_Type::Rift_Coffer:
        v.title="Rift Coffer";
        v.layout=Panel_Layouts::chest(own,true,offset,k_hotbar_start);
        break;
    case Block_Entity_Type::Signal_Chest:
        v.title=tr(paired?"panel.large_signal_chest":"panel.signal_chest");
        v.layout=Panel_Layouts::chest(content_count,true,offset,k_hotbar_start);
        break;
    case Block_Entity_Type::Chest:
        v.title = m_freight_cargo ? tr("panel.freight_cart") : m_carrier_cargo ? "Slime Jellyfish cargo ("+std::to_string(own/27)+"/3)" : tr(paired > 0 ? "panel.large_chest" : "panel.chest");
        v.layout = Panel_Layouts::chest(content_count, true, offset, k_hotbar_start);
        break;
    case Block_Entity_Type::Copper_Assembler:
        v.title = tr("block.copper_assembler");
        v.layout = Panel_Layouts::crafting_table(own,true,offset,k_hotbar_start,false);
        for(auto& slot:v.layout.slots)
            if(slot.id>=0&&slot.id<static_cast<int>(own))
                slot.disabled=m_container_session.assembler_disabled(static_cast<size_t>(slot.id));
        v.layout.labels.push_back({tr("panel.assembler_toggle"),{94.f,33.f}});
        break;
    case Block_Entity_Type::Crafting_Table:
        v.title = tr("panel.crafting");
        v.layout = Panel_Layouts::crafting_table(own, true, offset, k_hotbar_start);
        if(m_game_mode==Game_Mode::Survival)v.layout.labels.push_back({tr("notebook.workbench_hint"),{105.f,9.f}});
        break;
    case Block_Entity_Type::Anvil: {
        const auto p=m_world_container.anchor();
        const auto state=m_chunk_manager_ptr->get_block_world(p.x,p.y,p.z);
        v.title=tr(state==Block_Types::Chipped_Anvil?"item.anvil.chipped":
                   state==Block_Types::Damaged_Anvil?"item.anvil.damaged":"panel.anvil");
        v.layout=Panel_Layouts::anvil(offset,k_hotbar_start);
        // These are the two fixed input captions supplied by the anvil layout.
        v.layout.labels[0].text=tr("anvil.item");
        v.layout.labels[1].text=tr("anvil.donor");
        v.anvil_offer=m_container_session.anvil_offer();
        const auto& o=v.anvil_offer;
        const bool survival=m_inventory_ptr->get_mode()==Game_Mode::Survival;
        const bool capped=survival&&o.too_expensive();
        std::string status;
        if(capped) {
            status=tr("anvil.too_expensive");
            for(auto& slot:v.layout.slots)
                if(slot.id==Panel_Layouts::Panel_Slot_Ids::k_container_output)slot.disabled=true;
        } else if(o.result.is_empty()) {
            status=tr("anvil.no_result");
        } else if(!survival) {
            status=o.donor_count>0
                ?tr("anvil.levels_and_materials",{"0",std::to_string(o.donor_count)})
                :tr("anvil.levels",{"0"});
        } else if(m_inventory_ptr->xp_level()<o.cost) {
            status=tr("anvil.need_levels",{std::to_string(o.cost)});
        } else {
            status=o.donor_count>0
                ?tr("anvil.levels_and_materials",{std::to_string(o.cost),std::to_string(o.donor_count)})
                :tr("anvil.levels",{std::to_string(o.cost)});
        }
        v.layout.labels.push_back({std::move(status),{8.f,55.f}});
        const auto item=m_container_session.get_container_slot(0);
        if(m_anvil_name_input.editing(m_ui_actions.ticket().generation))
            v.layout.labels.push_back({tr("anvil.name",{m_anvil_name_input.draft()+"_"}),{8.f,64.f}});
        else if(!item.is_empty())
            v.layout.labels.push_back({tr("anvil.rename_hint"),{8.f,64.f}});
        break;
    }
    case Block_Entity_Type::Enchanting_Table: {
        v.title = "Enchanting Table";
        v.layout = Panel_Layouts::enchanting_table(offset,k_hotbar_start);
        const Block_Types table = m_chunk_manager_ptr->get_block_world(
            m_world_container.anchor().x,m_world_container.anchor().y,m_world_container.anchor().z);
        const int tier = Enchanting::tier_of(table);
        v.layout.enchant_table_tier = tier;
        v.layout.enchant_player_level = m_inventory_ptr->xp_level();
        v.layout.enchant_xp_progress = m_inventory_ptr->xp_progress();
        const Item_Stack input = m_container_session.get_container_slot(0);
        const Item_Stack lapis = m_container_session.get_container_slot(1);
        v.enchant_shelves=Loaded_Shelf_Circle::scan(*m_chunk_manager_ptr,m_world_container.anchor());
        v.layout.labels.push_back({tr("enchant.active_shelves",{std::to_string(v.enchant_shelves.active())}),{8.f,60.f}});
        v.enchant_offers=Enchanting::offers(input,tier,m_enchant_seed,v.enchant_shelves);
        trace_enchant_view(tier,m_enchant_seed,v.enchant_shelves,v.enchant_offers);
        const auto& options=v.enchant_offers;
        for (int i=0;i<3;++i) {
            const auto& option=options[static_cast<size_t>(i)];
            v.layout.enchant_enabled[static_cast<size_t>(i)] = Enchanting::affordable(option,lapis,
                v.layout.enchant_player_level,m_inventory_ptr->get_mode()==Game_Mode::Creative);
            v.layout.enchant_names[static_cast<size_t>(i)] = option.available
                ? enchantment_label(option) : "No enchant";
            v.layout.enchant_costs[static_cast<size_t>(i)] = "LV "+std::to_string(option.required_level)+
                "  XP "+std::to_string(option.xp_cost)+"  L "+std::to_string(option.lapis_cost);
        }
        break;
    }
    case Block_Entity_Type::Infusion_Station: {
        v.title=tr("brew.title");
        const auto* e=m_container_session.get_entity();
        if(e&&Infusion::batch_layout(*e))
            v.layout=Panel_Layouts::infusion(e->brew_progress/Infusion::batch_seconds,
                e->cook_progress/Infusion::seconds,e->brew_charges,Infusion::plan(*e).count,k_hotbar_start);
        else v.layout=Panel_Layouts::furnace(own,0.f,0.f,true,offset,k_hotbar_start);
        break;
    }
    case Block_Entity_Type::Furnace: {
        v.title = tr("panel.furnace");
        float flame = 0.0f, arrow = 0.0f;
        if (const Block_Entity* furnace = m_container_session.get_entity()) {
            if (furnace->is_burning() && furnace->burn_time_total > 0.0f) {
                flame = std::clamp(furnace->burn_time_left / furnace->burn_time_total, 0.0f, 1.0f);
            }
            const Item_Stack& in = furnace->slots[Block_Entity_Slots::furnace_input];
            const Smelting_Recipe* recipe = in.is_empty() ? nullptr : Smelting_Registry::get_instance().find(in.type);
            if (recipe && recipe->time_seconds > 0.0f) arrow = std::clamp(furnace->cook_progress / recipe->time_seconds, 0.0f, 1.0f);
        }
        v.layout = Panel_Layouts::furnace(own, flame, arrow, true, offset, k_hotbar_start);
        break;
    }
    case Block_Entity_Type::None:
        break;
    }

    for (const Hud_Panel_Slot& slot : v.layout.slots) {
        if (slot.id == Panel_Layouts::Panel_Slot_Ids::k_container_output) {
            if(m_container_session.get_type()==Block_Entity_Type::Anvil) {
                v.slots.push_back(make_hud_slot(slot.disabled?Item_Stack{}:v.anvil_offer.result));
            } else if(m_container_session.has_survey_enlarge_pattern()) {
                Item_Stack result;
                if(m_survey_available&&m_world_generator&&workbench_recipe_owner())
                    result=m_container_session.survey_enlarge_preview(m_survey_maps,unsigned(m_world_generator->get_dimension_id()));
                if(!result.is_empty()){
                    if(const auto* source=m_survey_maps.find(m_container_session.get_container_slot(Survey_Enlarge::centre).survey_id)){
                        const auto span=std::to_string(source->span()*2);
                        v.title=tr("survey.enlarge_title")+" "+span+" x "+span;
                    }
                }
                v.slots.push_back(make_hud_slot(result));
            } else {
                v.slots.push_back(make_hud_slot(m_container_session.peek_crafting_output(craft_policy())));
            }
        } else if (slot.id < offset) {
            const size_t k = static_cast<size_t>(slot.id);
            v.slots.push_back(k < own ? make_hud_slot(m_container_session.get_container_slot(k))
                                      : make_hud_slot(m_world_container.paired()->slots[k - own]));
        } else {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_panel_slot(static_cast<size_t>(slot.id - offset))));
        }
    }
    return v;
}

void Game::load_villagers() {
    m_villages.clear();
    m_villages.set_trade_seed(m_world_session.settings().seed);
    if(m_world_session.settings().dimension!="overworld") return;
    std::ifstream in(dimension_data_file("villagers"));
    if(!in)return;
    const std::string saved{std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
    m_villages.deserialize(saved);
}

Game::Panel_View Game::build_trade_panel() const {
    Panel_View v;
    const Village_System::Resident* resident=m_villages.trader();
    if(!resident)return v;
    const bool has_chart=resident->profession==Village::Profession::Surveyor&&m_survey_available&&
        m_world_generator&&m_world_generator->get_dimension_id()==Dimension_Id::Overworld;
    const bool has_heathwatch=has_chart&&m_world_generator->heathwatch_landmarks_enabled();
    const unsigned open_slots=resident->stock.level()*Village::offers_per_rank;
    auto visible_offer=[&](const Village::Offer& offer){
        if(!offer.cost||!offer.result)return false;
        if(offer.modifier==Village::Offer_Modifier::Ocean_Map)return has_chart;
        if(offer.modifier==Village::Offer_Modifier::Heathwatch_Map)return has_heathwatch;
        return true;
    };
    unsigned total=0;
    for(unsigned n=0;n<open_slots;++n)if(visible_offer(Village::offer_at(resident->profession,n,resident->stock.key)))++total;
    constexpr std::array<const char*,9> profession_names{"village.prof_villager","village.prof_farmer","village.prof_fletcher","village.prof_librarian","village.prof_leatherworker","village.prof_butcher","village.prof_smith","village.surveyor","village.cleric"};
    const auto profession=tr(profession_names[std::min(size_t(resident->profession),profession_names.size()-1)]);
    v.title=profession;
    constexpr std::array<Block_Types,9> profession_badges{Block_Types::Emerald,Block_Types::Wheat,Block_Types::Bow,Block_Types::Book,Block_Types::Leather,Block_Types::Cooked_Beef,Block_Types::Iron_Ingot,Block_Types::Wayfarer_Compass,Block_Types::Potion_Regeneration};
    v.layout.merchant_badge=make_hud_slot({profession_badges[std::min(size_t(resident->profession),profession_badges.size()-1)],1});
    v.layout.merchant=true;
    v.layout.size={Merchant_Layout::width,Merchant_Layout::height};
    v.layout.merchant_scroll_total=total;
    v.layout.merchant_scroll_offset=std::min(m_villages.trade_scroll(),total>Merchant_Layout::visible_rows?total-Merchant_Layout::visible_rows:0u);
    constexpr glm::vec4 muted{.25f,.20f,.15f,1},gold{.28f,.16f,.08f,1},green{.10f,.34f,.19f,1},red{.53f,.13f,.10f,1},cream{.97f,.87f,.68f,1},selected_ink{.88f,.96f,.81f,1};
    constexpr std::array<const char*,5> rank_names{"village.rank_novice","village.rank_apprentice","village.rank_journeyman","village.rank_expert","village.rank_master"};
    const auto rank=resident->stock.level();
    const std::string progress=rank==5?tr(rank_names[rank-1]):tr(rank_names[rank-1])+"  "+std::to_string(resident->stock.xp)+"/"+std::to_string(Village::rank_xp[rank]);
    v.layout.merchant_rank=rank;
    v.layout.merchant_rank_progress=rank==5?1.f:std::clamp(float(resident->stock.xp-Village::rank_xp[rank-1])/float(Village::rank_xp[rank]-Village::rank_xp[rank-1]),0.f,1.f);
    v.layout.labels.push_back({tr("village.trade"),{45.f,9.f},cream});
    v.layout.labels.push_back({progress,{222.f,12.f},cream});
    v.layout.labels.push_back({tr("village.offers"),{18.f,46.f},gold});
    v.layout.labels.push_back({tr("village.stock"),{149.f,46.f},muted});
    const int selection=m_villages.trade_selection();
    unsigned row=0;
    for(unsigned n=0;n<open_slots;++n) {
        auto listed=Village::offer_value(resident->profession,n,resident->stock.key);
        auto& offer=listed.offer;
        if(!visible_offer(offer))continue;
        const unsigned ordinal=row++;
        if(ordinal<v.layout.merchant_scroll_offset||ordinal>=v.layout.merchant_scroll_offset+Merchant_Layout::visible_rows)continue;
        if(offer.modifier==Village::Offer_Modifier::Ocean_Map)listed.output.custom_name=tr("survey.ocean_chart");
        if(offer.modifier==Village::Offer_Modifier::Heathwatch_Map)listed.output.custom_name=tr("survey.heathwatch_chart");
        const int base=offer.cost_count;
        offer.cost_count=resident->stock.price(n,offer,max_stack_for(Block_Types(offer.cost)),resident->reputation.special_price(base,offer.price_multiplier));
        const float y=Merchant_Layout::row_y+float(ordinal-v.layout.merchant_scroll_offset)*Merchant_Layout::row_pitch;
        const bool sold=!resident->stock.remaining(resident->profession,n);
        const bool active=selection==int(n);
        const auto ink=active?selected_ink:muted;
        v.layout.merchant_rows.push_back({y,Village::trade_output_id(n),active,sold});
        v.layout.slots.push_back({{22.f,y+3.f},600+int(n)+(n>=3?2:0),false,sold});
        v.slots.push_back(make_hud_slot(Item_Stack{Block_Types(offer.cost),offer.cost_count}));
        if(listed.extra_count>0){
            v.layout.labels.push_back({"+",{43.f,y+8.f},ink});
            v.layout.slots.push_back({{54.f,y+3.f},800+int(n),false,sold});
            v.slots.push_back(make_hud_slot(Item_Stack{listed.extra_cost,listed.extra_count}));
        }
        v.layout.labels.push_back({offer.cost_count>base?"+":offer.cost_count<base?"-":">",{82.f,y+8.f},active?selected_ink:offer.cost_count>base?red:offer.cost_count<base?green:muted});
        v.layout.slots.push_back({{108.f,y+3.f},Village::trade_output_id(n),false,sold});
        v.slots.push_back(make_hud_slot(listed.output));
        v.layout.labels.push_back({std::to_string(resident->stock.remaining(resident->profession,n))+"/"+std::to_string(offer.max_uses),{149.f,y+8.f},sold?red:ink});
    }
    auto selected=selection>=0?Village::offer_value(resident->profession,unsigned(selection),resident->stock.key):Village::Offer_Value{};
    const bool valid=selection>=0&&resident->stock.available(unsigned(selection))&&visible_offer(selected.offer);
    if(selected.offer.modifier==Village::Offer_Modifier::Ocean_Map)selected.output.custom_name=tr("survey.ocean_chart");
    if(selected.offer.modifier==Village::Offer_Modifier::Heathwatch_Map)selected.output.custom_name=tr("survey.heathwatch_chart");
    const bool searching=valid&&Village::chart_modifier(selected.offer.modifier)&&
        m_chart_trade_request.result.valid()&&!m_chart_trade_request.cancelled&&
        m_chart_trade_request.trader_id==resident->id&&m_chart_trade_request.slot==selection;
    const auto base=selected.offer.cost_count;
    const int cost=valid?resident->stock.price(unsigned(selection),selected.offer,max_stack_for(Block_Types(selected.offer.cost)),resident->reputation.special_price(base,selected.offer.price_multiplier)):0;
    const bool sold=valid&&!resident->stock.remaining(resident->profession,unsigned(selection));
    const bool ready=valid&&!sold&&!searching&&m_inventory_ptr->trade_inputs_ready(Block_Types(selected.offer.cost),cost,selected.extra_cost,selected.extra_count);
    v.layout.merchant_ready=ready;
    v.layout.labels.push_back({tr("village.selected_offer"),{218.f,46.f},gold});
    v.layout.labels.push_back({tr("village.pay"),{224.f,67.f},muted});
    v.layout.labels.push_back({tr("village.receive"),{344.f,67.f},muted});
    v.layout.slots.push_back({{224.f,82.f},780,false});
    v.slots.push_back(make_hud_slot(m_inventory_ptr->get_craft_slot(0)));
    v.layout.slots.push_back({{260.f,82.f},781,false});
    v.slots.push_back(make_hud_slot(m_inventory_ptr->get_craft_slot(1)));
    v.layout.slots.push_back({{358.f,82.f},782,true,!ready});
    v.slots.push_back(make_hud_slot(ready?selected.output:Item_Stack{}));
    if(valid){
        v.layout.labels.push_back({std::to_string(cost),{230.f,105.f},muted});
        if(selected.extra_count)v.layout.labels.push_back({std::to_string(selected.extra_count),{266.f,105.f},muted});
        v.layout.labels.push_back({std::to_string(selected.output.count),{364.f,105.f},ready?green:muted});
    }
    v.layout.labels.push_back({tr(!valid?"village.choose_offer":searching?"village.chart_searching":sold?"village.sold_out":ready?"village.ready":"village.add_materials"),{218.f,122.f},ready?green:sold?red:muted});
    // Inventory grid and hotbar are one bottom-anchored block, independent
    // of the number of visible offers. The current career stays in the header.
    const float inventory_y=Merchant_Layout::inventory_y;
    const float hotbar_y=Merchant_Layout::hotbar_y;
    v.layout.labels.push_back({tr("village.inventory"),{218.f,inventory_y-10.f},gold});
    v.layout.labels.push_back({tr("village.hotbar"),{218.f,hotbar_y-12.f},muted});
    v.layout.labels.push_back({tr("village.shift_trade"),{218.f,v.layout.size.y-13.f},cream});
    Panel_Layouts::append_player_slots(v.layout,220.f,inventory_y,hotbar_y,true,1000,k_hotbar_start);
    for(size_t index=0;index<Inventory::k_panel_slot_count;++index)
        v.slots.push_back(make_hud_slot(m_inventory_ptr->get_panel_slot(index)));
    return v;
}

void Game::draw_container_overlay(const Game_Frame_View& frame) {
    if(!frame.ui || !frame.ui->panel) return;
    const auto& v=*frame.ui->panel;
    if(v.kind==Game_Panel_Frame::Kind::Inventory) return;
    const glm::vec2 cursor=get_cursor_position();
    const int w=m_window_ptr->get_width(),h=m_window_ptr->get_height();
    const int hovered=Hud::get_panel_slot_at(w,h,v.layout,cursor.x,cursor.y);
    bool merchant_srgb=false;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(v.layout.merchant&&m_vulkan_game_mirror){
        const auto format=m_vulkan_game_mirror->worldgenRuntime().colorFormat();
        merchant_srgb=format==VK_FORMAT_B8G8R8A8_SRGB||format==VK_FORMAT_R8G8B8A8_SRGB;
    }
#endif
    m_hud_ptr->draw_panel_screen(w,h,m_renderer_ptr->get_texture_atlas(),v.layout,v.slots,hovered,
        v.carried?&*v.carried:nullptr,cursor.x,cursor.y,v.title,merchant_srgb);
    m_frame_input_targets.draft().panel.presented(v,w,h);
    // Запоминаем только действительно показанное предложение.
    m_frame_input_targets.draft().anvil_token=v.anvil_token;
    m_frame_input_targets.draft().anvil_generation=v.generation;
    m_frame_input_targets.draft().anvil_width=w; m_frame_input_targets.draft().anvil_height=h;
    if(v.layout.enchant_choices && v.layout.enchant_table_tier>0) {
        m_frame_input_targets.draft().enchant_offers=v.enchant_offers;
        m_frame_input_targets.draft().enchant_seed=v.enchant_seed;
        m_frame_input_targets.draft().enchant_shelf_mask=v.enchant_shelf_mask;
        m_frame_input_targets.draft().enchant_tier=v.layout.enchant_table_tier;
        m_frame_input_targets.draft().enchant_size=v.layout.size;
        m_frame_input_targets.draft().enchant_width=w; m_frame_input_targets.draft().enchant_height=h;
        m_frame_input_targets.draft().enchant_generation=v.generation;
    }
}

void Game::container_click(bool right) {
    m_frontend_drag_button=right?GLFW_MOUSE_BUTTON_RIGHT:GLFW_MOUSE_BUTTON_LEFT;
    m_frontend_drag_cursor=get_cursor_position();
    m_frontend_drag_generation=m_frame_input_targets.shown().panel.generation;
    post_ui_action(Simulation_Ui_Action_Inbox::Kind::Container_Click, right);
}
void Game::container_release(){update_frontend_drag(true);}
void Game::container_hotbar_swap(int index) {
    if(index>=0&&index<int(Inventory::k_hotbar_size))
        post_ui_action(Simulation_Ui_Action_Inbox::Kind::Container_Hotbar_Swap,false,index);
}
void Game::container_scroll(float wheel){
    if(!std::isfinite(wheel)||std::abs(wheel)<.05f)return;
    const int steps=(wheel>0?-1:1)*int(std::clamp(std::ceil(std::abs(wheel)),1.f,7.f));
    post_ui_action(Simulation_Ui_Action_Inbox::Kind::Container_Scroll,false,steps);
}
void Game::apply_container_scroll(const Simulation_Ui_Action_Inbox::Action& action){
    if(!m_villages.trade_open())return;
    const auto v=build_trade_panel();
    const auto panel=Hud::get_panel_rect(action.width,action.height,v.layout);
    const auto scale=Hud::get_panel_scale(action.width,action.height,v.layout);
    const float x=(action.cursor_x-panel.x)/scale,y=(action.cursor_y-panel.y)/scale;
    if(x<Merchant_Layout::list_x||x>Merchant_Layout::scroll_x+Merchant_Layout::scroll_width||
       y<Merchant_Layout::row_y||y>=Merchant_Layout::row_y+Merchant_Layout::row_pitch*Merchant_Layout::visible_rows)return;
    m_villages.scroll_trade(action.page_direction,v.layout.merchant_scroll_total,Merchant_Layout::visible_rows);
    if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Village trade] Scroll offset="+std::to_string(m_villages.trade_scroll()));}catch(...){}
}


void Game::record_diagnostic_inventory_edit(std::string_view before,std::string_view after) noexcept {
    if(!m_options.diagnostic_wal_enabled||m_diagnostic_wal.failed())return;
    try {
        if(before.empty()||after.empty())m_diagnostic_wal.stop();
        else if(before==after)return;
        else {
            if(!m_diagnostic_wal.active()) {
                const auto base=m_world_session.checkpoint().diagnostic_base();
                if(!base||!m_diagnostic_wal.begin(m_world_session.checkpoint().working().parent_path(),*base))
                    m_diagnostic_wal.stop();
            }
            if(m_diagnostic_wal.active())m_diagnostic_wal.record_inventory(before,after);
        }
    }catch(...){m_diagnostic_wal.stop();}
    if(m_diagnostic_wal.failed()) {
        try {LOG_WARN("Diagnostic WAL stopped: capture, storage or session limit failure; gameplay continues normally");}catch(...){}
    }
}

void Game::apply_container_click(const Simulation_Ui_Action_Inbox::Action& action) {
    m_pending_inventory_drag.reset();
    const auto previous=std::exchange(m_inventory_collect_click,Collect_Click{});
    const bool right = action.right;
    const bool number=action.kind==Simulation_Ui_Action_Inbox::Kind::Container_Hotbar_Swap;
    if(number&&(action.hotbar_slot<0||action.hotbar_slot>=int(Inventory::k_hotbar_size)))return;
    if(m_villages.trade_open()) {
        // A changed demand/price/rank/layout must be presented before acceptance.
        if(!action.trade_token||action.trade_token!=m_villages.trade_token())return;
        const Panel_View v=build_trade_panel();
        const glm::vec2 cursor{action.cursor_x, action.cursor_y};
        if(number){
            const int index=Hud::get_panel_slot_at(action.width,action.height,v.layout,cursor.x,cursor.y);
            if(index<0)return;
            const int id=v.layout.slots[size_t(index)].id;
            if(id<1000||id>=1000+int(Inventory::k_panel_slot_count))return;
            bool swapped=false;
            Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,[&](Inventory& inv){
                swapped=inv.swap_hotbar(Inventory::Hotbar_Target::Panel,size_t(id-1000),size_t(action.hotbar_slot));});
            if(swapped)m_audio.play(Audio::Sound::Click,{},.35f,1,true);
            return;
        }
        const auto panel=Hud::get_panel_rect(action.width,action.height,v.layout);
        const auto scale=Hud::get_panel_scale(action.width,action.height,v.layout);
        const float px=(cursor.x-panel.x)/scale,py=(cursor.y-panel.y)/scale;
        if(v.layout.merchant_scroll_total>Merchant_Layout::visible_rows&&px>=Merchant_Layout::scroll_x&&
           px<Merchant_Layout::scroll_x+Merchant_Layout::scroll_width&&py>=Merchant_Layout::row_y&&
           py<Merchant_Layout::row_y+Merchant_Layout::row_pitch*Merchant_Layout::visible_rows){
            const auto max_offset=v.layout.merchant_scroll_total-Merchant_Layout::visible_rows;
            const auto relative=(py-Merchant_Layout::row_y)/(Merchant_Layout::row_pitch*Merchant_Layout::visible_rows);
            const int wanted=int(std::round(relative*float(max_offset)));
            m_villages.scroll_trade(wanted-int(v.layout.merchant_scroll_offset),v.layout.merchant_scroll_total,Merchant_Layout::visible_rows);
            return;
        }
        const int index=Hud::get_panel_slot_at(action.width,action.height,
            v.layout,cursor.x,cursor.y);
        if(index<0)return;
        const int id=v.layout.slots[static_cast<size_t>(index)].id;
        if(m_chart_trade_request.result.valid()&&id!=782)m_chart_trade_request.cancelled=true;
        if(id==780||id==781){
            const size_t slot=size_t(id-780);
            Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,[&](Inventory& i){
                if(action.shift&&!right)i.quick_move_craft_slot(slot);
                else i.click_craft_slot(slot,right);
            });
        }else if(id==782){
            const int offer_index=m_villages.trade_selection();
            const auto* resident=m_villages.trader();
            if(!resident||offer_index<0)return;
            const bool shift=action.shift&&!right;
            std::optional<Advancements::Id> stamp;
            const auto base=Village::offer_at(resident->profession,unsigned(offer_index),resident->stock.key);
            if(Village::chart_modifier(base.modifier)){
                begin_chart_trade(offer_index,shift);
                return;
            }
            if(milestone_actor_active()&&m_world_session.settings().dimension=="overworld"&&
                glm::distance(resident->mob.get_position(),m_player_ptr->get_position())<=8.f){
                const auto emerald=static_cast<Block_ID>(Block_Types::Emerald);
                if(base.result==emerald&&base.cost!=emerald)stamp=Advancements::Id::Market_Sale;
                if(base.cost==emerald&&base.result!=emerald)stamp=Advancements::Id::Market_Supply;
            }
            auto* rewards=milestone_actor_active()&&m_world_session.settings().dimension=="overworld"?m_dropped_items_ptr.get():nullptr;
            std::string feedback;
            unsigned committed=0;
            for(unsigned i=0;i<(shift?32u:1u);++i){
                resident=m_villages.trader();if(!resident||!resident->stock.remaining(resident->profession,unsigned(offer_index)))break;
                const auto listed=Village::offer_value(resident->profession,unsigned(offer_index),resident->stock.key);
                const auto& o=listed.offer;
                const auto type=Block_Types(o.cost);
                const int price=resident->stock.price(unsigned(offer_index),o,max_stack_for(type),resident->reputation.special_price(o.cost_count,o.price_multiplier));
                if(!m_inventory_ptr->trade_inputs_ready(type,price,listed.extra_cost,listed.extra_count)){
                    if(!shift||!committed)break;
                    bool prepared=false;
                    Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,[&](Inventory& inv){
                        prepared=inv.prepare_trade_inputs(type,listed.extra_cost);
                    });
                    if(!prepared||!m_inventory_ptr->trade_inputs_ready(type,price,listed.extra_cost,listed.extra_count))break;
                }
                if(!m_villages.trade(offer_index,*m_inventory_ptr,feedback,diagnostic_inventory_observer(),this,rewards,true,shift))break;
                ++committed;
            }
            if(committed&&stamp)award_advancement(*stamp);
            if(committed)try{m_audio.play(Audio::Sound::Trade,glm::vec3(0),.8f,2,true);}catch(...){}
            if(!feedback.empty())try{push_chat_message(feedback);}catch(...){}
        }else if(const int offer_index=Village::trade_slot(id)>=0?Village::trade_slot(id):
                     id>=800&&id<800+int(Village::trade_offer_count)?id-800:
                     id>=600&&id<603?id-600:id>=605&&id<602+int(Village::trade_offer_count)?id-602:-1;offer_index>=0){
            const auto* resident=m_villages.trader();if(!resident||!resident->stock.available(unsigned(offer_index)))return;
            const auto listed=Village::offer_value(resident->profession,unsigned(offer_index),resident->stock.key);
            if(!listed.offer.cost)return;
            bool prepared=false;
            Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,[&](Inventory& i){
                prepared=i.prepare_trade_inputs(Block_Types(listed.offer.cost),listed.extra_cost);
            });
            if(prepared&&m_villages.select_trade(offer_index)&&std::getenv("OPTICRAFT_CMDFILE"))
                LOG_INFO("[Village trade] Selected slot="+std::to_string(offer_index));
        } else if(id>=1000 && id<1000+static_cast<int>(Inventory::k_panel_slot_count)) {
            const size_t slot=static_cast<size_t>(id-1000);
            const bool shift=!right && action.shift;
            Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,[&](Inventory& i){
                if(shift){
                    const auto* resident=m_villages.trader();const int selected=m_villages.trade_selection();
                    if(resident&&selected>=0){
                        const auto listed=Village::offer_value(resident->profession,unsigned(selected),resident->stock.key);
                        i.quick_move_trade_input(slot,Block_Types(listed.offer.cost),listed.extra_cost);
                    }else i.quick_move_panel(slot);
                }else if(right)i.right_click_panel_slot(slot);
                else i.click_panel_slot(slot);
            });
        }
        return;
    }
    validate_world_container();
    if (!m_container_session.is_open()) return;
    if(m_freight_cargo && !freight_cargo_reachable()){close_container();return;}
    const Panel_View v = build_container_panel();
    const glm::vec2 cursor{action.cursor_x, action.cursor_y};
    if (!number&&m_container_session.get_type()==Block_Entity_Type::Enchanting_Table) {
        const int option_index = Hud::get_panel_enchant_button_at(action.width,
            action.height,v.layout,cursor.x,cursor.y);
        if (option_index>=0) {
            if (option_index>=3 || action.enchant_index!=option_index || !action.enchant_available) return;
            auto& chunks=*m_chunk_manager_ptr;
            const auto& p=m_world_container.anchor();
            const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
            if (!chunks.is_chunk_loaded(c.x,c.y,c.z)) return;
            const int tier=Enchanting::tier_of(chunks.get_block_world(p.x,p.y,p.z));
            auto* table=m_container_session.get_entity_mutable();
            if (!table || tier!=action.enchant_tier || table!=std::as_const(chunks).get_block_entity(p.x,p.y,p.z) ||
                table->type!=Block_Entity_Type::Enchanting_Table || table->slots.size()!=2) return;
            const Enchanting::Offer expected{static_cast<Enchanting::Kind>(action.enchant_kind),action.enchant_level,
                action.enchant_required_level,action.enchant_xp_cost,action.enchant_lapis_cost,action.enchant_available};
            if (const auto accepted=Enchanting::purchase(table->slots[0],table->slots[1],*m_inventory_ptr,
                    tier,m_enchant_seed,option_index,action.enchant_seed,expected,
                    {action.enchant_shelf_mask},v.enchant_shelves)) {
                award_advancement(Advancements::Id::Enchant);
                try { m_audio.play(Audio::Sound::Enchant,glm::vec3(0),.85f,3,true); } catch (...) {}
                try { push_chat_message(std::string("Enchanted: ")+enchantment_label(*accepted)); } catch (...) {}
            }
            return;
        }
    }

    const int index = Hud::get_panel_slot_at(action.width, action.height,
                                             v.layout, cursor.x, cursor.y);
    if (index < 0) return;
    const int id = v.layout.slots[static_cast<size_t>(index)].id;
    if(m_container_session.get_type()==Block_Entity_Type::Expedition_Beacon){
        namespace S=Panel_Layouts::Panel_Slot_Ids;
        if(number||right||!m_beacon_draft||!action.beacon_token||action.beacon_token!=v.beacon_token||
           v.layout.slots[size_t(index)].disabled||m_spectator||!m_player_ptr->is_alive())return;
        auto& d=*m_beacon_draft;
        const auto p=m_world_container.anchor();const auto tier=m_chunk_manager_ptr->expedition_beacon_level(p);
        if(id>=S::k_beacon_primary&&id<S::k_beacon_primary+5){
            const unsigned choice=unsigned(id-S::k_beacon_primary);
            if(!Beacon_Logic::unlocked(choice,tier))return;d.primary=choice;if(tier<4)d.secondary=Beacon_Logic::Secondary::None;++d.revision;
        }else if(id==S::k_beacon_none){
            d.secondary=Beacon_Logic::Secondary::None;++d.revision;
        }else if(id==S::k_beacon_regeneration||id==S::k_beacon_upgrade){
            if(tier!=4)return;d.secondary=id==S::k_beacon_upgrade?Beacon_Logic::Secondary::Upgrade:Beacon_Logic::Secondary::Regeneration;++d.revision;
        }else if(id>=0&&id<int(Inventory::k_panel_slot_count)){
            const auto payment=m_inventory_ptr->get_panel_slot(size_t(id));if(!Beacon_Logic::payment(payment.type)||payment.is_empty())return;
            d.payment=id;d.expected=payment.type;++d.revision;
        }else if(id==S::k_beacon_confirm){
            if(!Beacon_Logic::valid_choice(d.primary,d.secondary,tier))return;
            const uint8_t config=Beacon_Logic::configuration(d.primary,d.secondary);
            if(m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z)==config)return;
            if(m_inventory_ptr->get_mode()!=Game_Mode::Creative&&!Beacon_Logic::payment(d.expected))return;
            const auto payment=d.payment<0?Inventory::k_panel_slot_count:size_t(d.payment);
            if(m_inventory_ptr->use_panel_after_commit(payment,d.expected,[&]{
                return m_chunk_manager_ptr->set_block_meta_world(p.x,p.y,p.z,config);
            })){
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Beacon] Focus "+std::to_string(d.primary)+" upgrade="+std::to_string(d.secondary==Beacon_Logic::Secondary::Upgrade)+" secondary="+std::to_string(unsigned(d.secondary)));
                m_audio.play(Audio::Sound::Enchant,glm::vec3(p)+glm::vec3(.5f),.65f,2);
                close_container();return;
            }
        }
        m_audio.play(Audio::Sound::Click,{},.35f,1,true);return;
    }
    const size_t session_index = id == Panel_Layouts::Panel_Slot_Ids::k_container_output ? Container_Session::k_output_slot : static_cast<size_t>(id);
    const bool shift = !right && action.shift;
    if(m_container_session.get_type()==Block_Entity_Type::Anvil&&session_index==Container_Session::k_output_slot){
        auto& chunks=*m_chunk_manager_ptr;
        const auto p=m_world_container.anchor();
        const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
        if(!chunks.is_chunk_loaded(c.x,c.y,c.z))return;
        const auto state=chunks.get_block_world(p.x,p.y,p.z);
        const auto* station=m_container_session.get_entity();
        if(!Anvil_Wear::is_anvil(state)||station!=std::as_const(chunks).get_block_entity(p.x,p.y,p.z))return;
        if(!m_container_session.take_displayed_anvil_output(*m_inventory_ptr,shift,action.anvil_display_token,number?action.hotbar_slot:-1))return;
        // The work is irreversible once paid/issued. A wear preparation
        // failure can only skip wear, never retry the work or charge again.
        auto sound=Audio::Sound::Enchant;
        try{
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Anvil] Output taken");
        }catch(...){}
        try{
            if(m_inventory_ptr->get_mode()==Game_Mode::Survival && Anvil_Wear::wears(anvil_wear_roll())){
                const auto spill_at=glm::vec3(p)+glm::vec3(.5f,.6f,.5f);
                if(chunks.advance_anvil_wear_world(p,station,state,[&](std::span<const Item_Stack> slots,
                                                               std::function<void()>& publish){
                    return m_dropped_items_ptr && m_dropped_items_ptr->prepare_stack_batch(slots,spill_at,
                        glm::vec3(0.f,.5f,0.f),Config::dropped_item_pickup_delay,publish);
                })){
                    const auto next=Anvil_Wear::advanced(state);
                    sound=next==Block_Types::Air?Audio::Sound::ToolBreak:Audio::Sound::Metal;
                    // The ordinary block listener may already have detached.
                    // Detach now as well if that notification deferred.
                    if(next==Block_Types::Air&&m_world_container.active()&&m_world_container.anchor()==p)
                        detach_world_container();
                    if(std::getenv("OPTICRAFT_CMDFILE"))
                        LOG_INFO("[Anvil] Wear "+std::to_string(static_cast<unsigned>(state))+
                                 " -> "+std::to_string(static_cast<unsigned>(next)));
                }
            }
        }catch(...){}
        try{m_audio.play(sound,sound==Audio::Sound::Enchant?glm::vec3{}:glm::vec3(p)+glm::vec3(.5f),
                         .65f,2,sound==Audio::Sound::Enchant);}catch(...){}
        return;
    }
    const bool crafting=m_container_session.has_output_slot()&&session_index==Container_Session::k_output_slot;
    if(crafting&&(action.survey_enlarge_token||m_container_session.has_survey_enlarge_pattern())){
        if(number)return; // unique map allocation has a separate displayed transaction
        if(!m_survey_available||!m_world_generator||!workbench_recipe_owner())return;
        const auto old=m_container_session.get_container_slot(Survey_Enlarge::centre).survey_id;
        const auto made=m_container_session.take_survey_enlarge(m_survey_maps,unsigned(m_world_generator->get_dimension_id()),
            *m_inventory_ptr,shift,action.survey_enlarge_token);
        if(!made){
            if(!action.survey_enlarge_token&&m_container_session.has_survey_enlarge_pattern()&&
               !m_survey_maps.can_enlarge(old,unsigned(m_world_generator->get_dimension_id())))
                push_chat_message(tr("survey.enlarge_refused"));
            return;
        }
        m_survey_dirty=true;
        award_advancement(Advancements::Id::Craft);
        try{
            if(std::getenv("OPTICRAFT_CMDFILE"))
                LOG_INFO("[Survey] Enlarged old="+std::to_string(old)+" new="+std::to_string(made)+" span="+std::to_string(m_survey_maps.find(made)->span()));
            m_audio.play(Audio::Sound::Craft,glm::vec3(0),.65f,2,true);
        }catch(...){}
        return;
    }
    const bool smelting=m_container_session.get_type()==Block_Entity_Type::Furnace&&session_index==Block_Entity_Slots::furnace_output;
    const int furnace_before=smelting?m_container_session.get_container_slot(Block_Entity_Slots::furnace_output).count:0;
    auto ingredients=[&](){int n=0;if(crafting)for(size_t i=0;i<m_container_session.get_container_slot_count();++i)n+=m_container_session.get_container_slot(i).count;return n;};
    int before=ingredients();
    const auto type=m_container_session.get_type();
    const auto* metered=!m_freight_cargo&&!m_carrier_cargo&&
        (shared_chest_entity(type)||type==Block_Entity_Type::Infusion_Station||
         type==Block_Entity_Type::Hopper||type==Block_Entity_Type::Furnace||
         type==Block_Entity_Type::Copper_Dropper||type==Block_Entity_Type::Copper_Dispenser||
         type==Block_Entity_Type::Copper_Assembler)?m_container_session.get_entity():nullptr;
    const auto meter_level=[&](){
        if(!metered)return -1;
        if(type==Block_Entity_Type::Copper_Assembler)return Copper_Assembler::analog(*metered);
        if(type==Block_Entity_Type::Infusion_Station)return Copper_Meter::infusion_fullness(*metered);
        return Copper_Meter::fullness(*metered,m_world_container.paired());
    };
    if(type==Block_Entity_Type::Anchor_Vault){
        // Both files publish together. Mark it before any movement, including
        // a shift-click from the player's half of the panel.
        if(!m_anchor_vault_ready||m_spectator)return;
        m_anchor_vault_dirty=true;
    }
    const int before_level=meter_level();
    const auto notice=crafting?craft_notice():Recipe_Craft_Notice{};
    auto* origin=!number&&!shift&&!action.shift&&action.click_ms?
        m_container_session.collect_source(session_index,*m_inventory_ptr,m_world_container.paired()):nullptr;
    const bool collect=!right&&origin&&origin->is_empty()&&m_container_session.has_carried()&&previous.ms&&
        previous.slot==id&&previous.generation==action.generation&&previous.width==action.width&&previous.height==action.height&&
        action.click_ms>=previous.ms&&action.click_ms-previous.ms<=250;
    const bool pickup=!right&&origin&&!origin->is_empty()&&!m_container_session.has_carried();
    if(!collect&&origin&&m_container_session.drag_target(session_index,*m_inventory_ptr,m_world_container.paired())){
        auto& pending=m_pending_inventory_drag.emplace();
        pending.origin=action;pending.order[0]=session_index;pending.count=1;
        return;
    }
    if(collect){
        const int moved=m_container_session.collect_matching_owned(*m_inventory_ptr,m_world_container.paired());
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Container Collect] moved="+std::to_string(moved));
    }else if(number){
        const bool done=crafting?m_container_session.take_crafting_hotbar(*m_inventory_ptr,size_t(action.hotbar_slot),notice):
            m_container_session.swap_hotbar(session_index,*m_inventory_ptr,size_t(action.hotbar_slot),m_world_container.paired());
        if(!done)return;
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Container Hotbar] slot="+std::to_string(id)+" key="+std::to_string(action.hotbar_slot+1));
    }else if (shift) m_container_session.quick_move(session_index,*m_inventory_ptr,m_world_container.paired(),notice);
    else {
        m_container_session.click_slot(session_index,*m_inventory_ptr,m_world_container.paired(),right,notice);
        if(pickup&&origin->is_empty()&&m_container_session.has_carried())
            m_inventory_collect_click={id,action.width,action.height,action.generation,action.click_ms};
    }
    if(metered&&meter_level()!=before_level){
        const auto world=make_chunk_world(*m_chunk_manager_ptr);
        // UI actions are drained before Tick_Scheduler::run_frame. The
        // committed inventory event starts its two future game-tick deadline.
        m_logic.notify_chest_signal_between_ticks(world,m_world_container.anchor());
        if(m_world_container.paired())
            m_logic.notify_chest_signal_between_ticks(world,m_world_container.anchor()+glm::ivec3(metered->paired_dx,0,metered->paired_dz));
    }
    if(m_freight_cargo)m_rail_carts.cargo_changed();
    if(crafting&&ingredients()<before)award_advancement(Advancements::Id::Craft);
    if(smelting&&m_container_session.get_container_slot(Block_Entity_Slots::furnace_output).count<furnace_before){
        award_advancement(Advancements::Id::Smelt);
        if(m_game_mode==Game_Mode::Survival&&!m_spectator&&m_dropped_items_ptr){
            if(auto* furnace=m_container_session.get_entity_mutable()){
                const auto pos=glm::vec3(m_world_container.anchor())+glm::vec3(.5f,.6f,.5f);
                const int xp=Furnace_Experience::claim(*furnace,[&](int amount,std::function<void()>& commit){
                    return m_dropped_items_ptr->prepare_mob_rewards(pos,{},amount,commit,true);
                });
                if(xp&&std::getenv("OPTICRAFT_CMDFILE"))
                    LOG_INFO("[Furnace XP] Claimed "+std::to_string(xp));
            }
        }
    }
    m_audio.play(crafting&&ingredients()<before?Audio::Sound::Craft:Audio::Sound::Click,glm::vec3(0),.45f,2,true);
}

void Game::apply_container_drag(const Simulation_Ui_Action_Inbox::Action& action){
    if(!m_pending_inventory_drag)return;
    validate_world_container();
    if(!m_pending_inventory_drag||!m_container_session.is_open()||(m_freight_cargo&&!freight_cargo_reachable())){
        m_pending_inventory_drag.reset();return;
    }
    auto& pending=*m_pending_inventory_drag;
    if(pending.origin.kind!=Simulation_Ui_Action_Inbox::Kind::Container_Click||pending.origin.generation!=action.generation||
       pending.origin.width!=action.width||pending.origin.height!=action.height||pending.origin.right!=action.right||
       !m_container_session.has_carried()){
        m_pending_inventory_drag.reset();return;
    }
    const auto v=build_container_panel();
    const auto hover=Hud::get_panel_slot_at(action.width,action.height,v.layout,action.cursor_x,action.cursor_y);
    if(hover>=0){
        const int id=v.layout.slots[size_t(hover)].id;
        if(id>=0&&id!=Panel_Layouts::Panel_Slot_Ids::k_container_output){
            const auto target=size_t(id);
            if(m_container_session.drag_target(target,*m_inventory_ptr,m_world_container.paired())&&pending.count<pending.order.size()&&
               std::find(pending.order.begin(),pending.order.begin()+pending.count,target)==pending.order.begin()+pending.count)
                pending.order[pending.count++]=target;
        }
    }
    if(action.kind!=Simulation_Ui_Action_Inbox::Kind::Container_Drag_End)return;
    auto finished=std::move(pending);m_pending_inventory_drag.reset();
    if(finished.count<=1){finished.origin.click_ms=0;apply_container_click(finished.origin);return;}
    const auto type=m_container_session.get_type();
    const auto* metered=!m_freight_cargo&&!m_carrier_cargo&&
        (shared_chest_entity(type)||type==Block_Entity_Type::Hopper||type==Block_Entity_Type::Copper_Dropper||
         type==Block_Entity_Type::Copper_Dispenser||type==Block_Entity_Type::Copper_Assembler)?m_container_session.get_entity():nullptr;
    const auto meter_level=[&](){return !metered?-1:type==Block_Entity_Type::Copper_Assembler?
        Copper_Assembler::analog(*metered):Copper_Meter::fullness(*metered,m_world_container.paired());};
    if(type==Block_Entity_Type::Anchor_Vault){if(!m_anchor_vault_ready||m_spectator)return;m_anchor_vault_dirty=true;}
    const int before=meter_level();
    const int moved=m_container_session.distribute_owned({finished.order.data(),finished.count},*m_inventory_ptr,m_world_container.paired(),finished.origin.right);
    if(metered&&meter_level()!=before){
        const auto world=make_chunk_world(*m_chunk_manager_ptr);
        m_logic.notify_chest_signal_between_ticks(world,m_world_container.anchor());
        if(m_world_container.paired())m_logic.notify_chest_signal_between_ticks(world,m_world_container.anchor()+glm::ivec3(metered->paired_dx,0,metered->paired_dz));
    }
    if(moved&&m_freight_cargo)m_rail_carts.cargo_changed();
    if(moved)m_audio.play(Audio::Sound::Click,{},.35f,1,true);
    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Container Distribute] slots="+std::to_string(finished.count)+" moved="+std::to_string(moved)+(finished.origin.right?" right":" left"));
}

bool Game::post_anvil_text(Simulation_Ui_Action_Inbox::Kind kind,char32_t codepoint){
    if(!m_frame_input_targets.shown().panel.kind || *m_frame_input_targets.shown().panel.kind!=Game_Panel_Frame::Kind::Container ||
       (!m_frame_input_targets.shown().panel.anvil_can_edit && !m_frame_input_targets.shown().panel.anvil_editing)) return false;
    Simulation_Ui_Action_Inbox::Action action;action.kind=kind;action.codepoint=codepoint;
    const auto result=m_ui_actions.post({m_frame_input_targets.shown().panel.generation},action);
    if(result==Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)
        LOG_WARN("Anvil text queue full: input not applied");
    return result==Simulation_Ui_Action_Inbox::Post_Result::Accepted;
}

bool Game::handle_anvil_name_input(){
    using K=Simulation_Ui_Action_Inbox::Kind;
    if(m_frame_input_targets.shown().panel.anvil_editing){
        if(m_input_ptr->is_key_pressed(GLFW_KEY_ESCAPE))post_anvil_text(K::Anvil_Cancel);
        else if(m_input_ptr->is_key_pressed(GLFW_KEY_ENTER)||m_input_ptr->is_key_pressed(GLFW_KEY_KP_ENTER))
            post_anvil_text(K::Anvil_Commit);
        return true;
    }
    if(m_frame_input_targets.shown().panel.anvil_can_edit && m_input_ptr->is_key_pressed(GLFW_KEY_R)){
        m_anvil_backspace_timer=0.f;post_anvil_text(K::Anvil_Begin);return true;
    }
    return false;
}

void Game::apply_anvil_text(const Simulation_Ui_Action_Inbox::Action& action){
    if(m_inventory_panel_open || !m_container_session.is_open() ||
       m_container_session.get_type()!=Block_Entity_Type::Anvil || m_villages.trade_open()) return;
    const auto item=m_container_session.get_container_slot(0);
    m_anvil_name_input.apply(action,m_ui_actions.ticket().generation,Anvil::target(item),
        [&]{return m_container_session.anvil_name().value_or(item.custom_name);},
        [&](const std::string& name){m_container_session.set_anvil_name(name);});
}

bool Game::recover_detached_container_cursor() noexcept {
    if(!m_container_session.has_detached_cursor())return true;
    if(!m_inventory_ptr)return false;
    try { return m_container_session.close(*m_inventory_ptr); }
    catch(...) { return false; } // Следующий шаг повторит только возврат предмета.
}

void Game::detach_world_container() {
    m_pending_inventory_drag.reset();
    if(!m_world_container.active())return;
    if(m_workbench_recipe_book){
        close_crypt_menu();
        if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Recipe book] Workbench detached");}catch(...){}
    }
    m_container_session.detach_owner();
    m_world_container.clear();
    m_ui_actions.reset_session(); // Старые щелчки уже не принадлежат новой панели.
    m_anvil_name_input.cancel();
    if(m_chunk_manager_ptr)
        m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr),std::nullopt);
    (void)recover_detached_container_cursor();
    publish_panel_state();
}

bool Game::open_pack_cargo(const std::shared_ptr<Block_Entity>& cargo){
    if(m_spectator||!m_player_ptr||!m_player_ptr->is_alive()||!m_inventory_ptr||!m_chunk_manager_ptr||
       is_container_open()||inventory_panel_open()||
       !m_mobs.pack_cargo_reachable(cargo,m_player_ptr->get_position(),*m_chunk_manager_ptr))return false;
    m_inventory_ptr->retry_container_return();
    if(!recover_detached_container_cursor()||m_inventory_ptr->has_pending_container_return()){
        push_chat_message(tr("pack_donkey.cursor"));
        return false;
    }
    m_pack_cargo=cargo;
    m_ui_actions.reset_session();
    m_container_session.open(*cargo);
    m_world_container.clear();
    m_block_interaction_ptr->cancel_actions();
    m_audio.play(Audio::Sound::Chest,{},.65f,2,true);
    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(cargo->type==Block_Entity_Type::Pack_Llama?"[Llama] Cargo opened":"[Pack Donkey] Cargo opened");
    return true;
}

void Game::validate_world_container() {
    if(m_pack_cargo&&(!m_chunk_manager_ptr||!m_player_ptr||m_spectator||!m_player_ptr->is_alive()||
       !m_mobs.pack_cargo_reachable(m_pack_cargo,m_player_ptr->get_position(),*m_chunk_manager_ptr))){
        m_container_session.detach_owner();
        m_pack_cargo.reset();
        m_ui_actions.reset_session();
        (void)recover_detached_container_cursor();
        publish_panel_state();
    }
    if (!m_world_container.active()) return;
    if (!m_chunk_manager_ptr || !m_player_ptr ||
        !m_world_container.valid_for(*m_chunk_manager_ptr, m_player_ptr->get_position(),
                                     m_container_session.get_entity())) {
        detach_world_container();
    }
}

void Game::close_container() {
    m_beacon_draft.reset();
    m_pending_inventory_drag.reset();
    if(m_workbench_recipe_book)close_crypt_menu();
    if(m_book_edit){m_book_edit.reset();m_ui_actions.reset_session();return;}
    if(m_sign_edit){m_sign_edit.reset();m_ui_actions.reset_session();return;}
    m_inventory_ptr->drop_carried_into_inventory();
    const bool was_open=m_container_session.is_open();
    const auto type=m_container_session.get_type();
    if (!m_container_session.close(*m_inventory_ptr)) {
        LOG_ERROR("Container cursor still owned by session; close deferred");
        return;
    }
    m_ui_actions.reset_session();
    m_anvil_name_input.cancel();
    if(was_open&&type==Block_Entity_Type::Signal_Chest&&m_chunk_manager_ptr)
        m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr),std::nullopt);
    if(was_open)m_audio.play((type==Block_Entity_Type::Chest||type==Block_Entity_Type::Signal_Chest)?Audio::Sound::Chest:Audio::Sound::Click,glm::vec3(0),.55f,2,true);
    m_villages.close_trade();
    m_carrier_cargo.reset();
    m_pack_cargo.reset();
    m_freight_cargo.reset();
    m_world_container.clear();
}

void Game::begin_chart_trade(int slot,bool shift){
    const auto* resident=m_villages.trader();
    if(!resident||resident->profession!=Village::Profession::Surveyor||!m_player_ptr||!m_player_ptr->is_alive()||
       m_spectator||!m_inventory_ptr||!m_survey_available||!m_world_generator||
       m_world_generator->get_dimension_id()!=Dimension_Id::Overworld||slot<0||
       m_villages.trade_selection()!=slot||!resident->stock.remaining(resident->profession,unsigned(slot)))return;
    const auto listed=Village::offer_value(resident->profession,unsigned(slot),resident->stock.key);
    if(!Village::chart_modifier(listed.offer.modifier))return;
    const bool forest=listed.offer.modifier==Village::Offer_Modifier::Heathwatch_Map;
    if(forest&&!m_world_generator->heathwatch_landmarks_enabled())return;
    const int price=resident->stock.price(unsigned(slot),listed.offer,max_stack_for(Block_Types(listed.offer.cost)),
        resident->reputation.special_price(listed.offer.cost_count,listed.offer.price_multiplier));
    if(!m_inventory_ptr->trade_inputs_ready(Block_Types(listed.offer.cost),price,listed.extra_cost,listed.extra_count)||
       !m_survey_maps.stage_id())return;
    if(m_chart_trade_request.result.valid())return;
    const auto p=resident->mob.get_position();
    if(!std::isfinite(p.x)||!std::isfinite(p.z)||std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f)return;
    const int x=int(std::floor(p.x)),z=int(std::floor(p.z));
    const auto world=m_world_generator;
    try{
        auto result=std::async(std::launch::async,[world,x,z,forest](){
            return forest?world->locate_heathwatch_landmark(x,z):world->locate_ocean_landmark(x,z);
        });
        m_chart_trade_request={world,m_world_session.generation(),resident->id,
            m_ui_actions.ticket().generation,m_villages.trade_token(false),slot,forest,shift,false,std::move(result)};
    }catch(...){push_chat_message(tr("survey.unavailable"));}
}

void Game::poll_chart_trade(){
    auto& pending=m_chart_trade_request;
    if(!pending.result.valid()||pending.result.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    auto request=std::move(pending);pending={};
    std::optional<glm::ivec3> target;bool failed=false;
    try{target=request.result.get();}catch(...){failed=true;}
    const auto* resident=m_villages.trader();
    const bool still_valid=!request.cancelled&&m_player_ptr&&m_player_ptr->is_alive()&&!m_spectator&&m_inventory_ptr&&
        m_survey_available&&resident&&resident->id==request.trader_id&&resident->profession==Village::Profession::Surveyor&&
        request.world&&m_world_generator==request.world&&request.generation==m_world_session.generation()&&
        request.panel_generation==m_ui_actions.ticket().generation&&m_villages.trade_selection()==request.slot&&
        m_villages.trade_token(false)==request.trade_token&&m_world_generator->get_dimension_id()==Dimension_Id::Overworld&&
        (!request.heathwatch||m_world_generator->heathwatch_landmarks_enabled());
    if(!still_valid)return;
    if(failed){push_chat_message(tr("survey.unavailable"));return;}
    if(!target){push_chat_message(tr(request.heathwatch?"survey.no_heathwatch_site":"survey.no_ocean_site"));return;}
    unsigned committed=0;
    for(unsigned n=0;n<(request.shift?32u:1u);++n){
        resident=m_villages.trader();if(!resident||resident->id!=request.trader_id||
            !resident->stock.remaining(resident->profession,unsigned(request.slot)))break;
        const auto listed=Village::offer_value(resident->profession,unsigned(request.slot),resident->stock.key);
        const auto& offer=listed.offer;
        if(!Village::chart_modifier(offer.modifier))break;
        const int price=resident->stock.price(unsigned(request.slot),offer,max_stack_for(Block_Types(offer.cost)),
            resident->reputation.special_price(offer.cost_count,offer.price_multiplier));
        if(!m_inventory_ptr->trade_inputs_ready(Block_Types(offer.cost),price,listed.extra_cost,listed.extra_count)){
            if(!request.shift||!committed)break;
            bool prepared=false;
            Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,[&](Inventory& inv){
                prepared=inv.prepare_trade_inputs(Block_Types(offer.cost),listed.extra_cost);
            });
            if(!prepared||!m_inventory_ptr->trade_inputs_ready(Block_Types(offer.cost),price,listed.extra_cost,listed.extra_count))break;
        }
        Village_Trade_Reward::Reward reward{milestone_actor_active()?m_dropped_items_ptr.get():nullptr,resident->mob.get_position(),chart_trade_rng()};
        reward.bonus_xp=Village::merchant_level(unsigned(resident->stock.xp)+offer.merchant_xp)>resident->stock.level()?5:0;
        const auto kind=request.heathwatch?Survey_Map::Landmark_Kind::Heathwatch:Survey_Map::Landmark_Kind::Ocean;
        const auto result=Ocean_Chart::exchange_chart(*m_inventory_ptr,m_survey_maps,target->x,target->z,price,kind,
            diagnostic_inventory_observer(),this,chart_reward(reward),true,request.shift);
        if(result!=Inventory::Exchange_Result::Success){
            if(!committed)push_chat_message(tr(result==Inventory::Exchange_Result::Full?
                (request.heathwatch?"survey.heathwatch_full":"survey.chart_full"):"survey.unavailable"));
            break;
        }
        // Versioned stock is still owned by the same simulation tick. No
        // other operation can change this validated slot between debit/commit.
        (void)m_villages.chart_trade_completed(unsigned(request.slot));m_survey_dirty=true;++committed;
    }
    if(committed){
        if(milestone_actor_active())award_advancement(Advancements::Id::Market_Supply);
        try{m_audio.play(Audio::Sound::Trade,glm::vec3(0),.8f,2,true);}catch(...){}
        push_chat_message(tr(request.heathwatch?"survey.heathwatch_purchased":"survey.chart_purchased"));
    }
}
