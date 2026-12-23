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
#include "world/survey/Ocean_Chart.h"
#include "world/enchanting/Enchanting.h"
#include "world/enchanting/Anvil_Wear.h"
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
Shelf_Circle::Snapshot loaded_shelf_circle(const Chunk_Manager& chunks,const glm::ivec3& anchor){
    return Shelf_Circle::scan([&](int dx,int dy,int dz){
        using C=Shelf_Circle::Cell;
        const auto x=int64_t(anchor.x)+dx,y=int64_t(anchor.y)+dy,z=int64_t(anchor.z)+dz;
        if (x<std::numeric_limits<int>::min()||x>std::numeric_limits<int>::max()||
            z<std::numeric_limits<int>::min()||z>std::numeric_limits<int>::max()||
            y<Config::world_min_y||y>Config::world_max_y) return C::Unavailable;
        const auto c=chunks.get_chunk_coords_for_world(int(x),int(y),int(z));
        if(!chunks.is_chunk_loaded(c.x,c.y,c.z))return C::Unavailable;
        switch(chunks.get_loaded_block_world(int(x),int(y),int(z))){
            case Block_Types::Air:return C::Air;
            case Block_Types::Scribe_Shelf:return C::Shelf;
            default:return C::Obstruction;
        }
    });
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

    using namespace Panel_Layouts::Panel_Slot_Ids;
    for (const Hud_Panel_Slot& slot : v.layout.slots) {
        if (slot.id >= k_inventory_craft_base && slot.id < k_inventory_craft_base + k_inventory_craft_count) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_craft_slot(static_cast<size_t>(slot.id - k_inventory_craft_base))));
        } else if (slot.id == k_inventory_craft_output) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->peek_craft_output()));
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
    action.page_direction = page;
    const auto cursor = get_cursor_position();
    action.cursor_x = cursor.x;
    action.cursor_y = cursor.y;
    action.width = m_window_ptr->get_width();
    action.height = m_window_ptr->get_height();
    action.left_held = m_input_ptr->is_mouse_button_held(GLFW_MOUSE_BUTTON_LEFT);
    action.shift = m_input_ptr->is_key_held(GLFW_KEY_LEFT_SHIFT) ||
                   m_input_ptr->is_key_held(GLFW_KEY_RIGHT_SHIFT);
    const auto ticket=m_ui_actions.ticket();
    if(!m_frame_input_targets.shown().panel.accepts(kind!=Simulation_Ui_Action_Inbox::Kind::Container_Click,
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
    if (kind==Simulation_Ui_Action_Inbox::Kind::Container_Click &&
        ticket.generation==m_frame_input_targets.shown().anvil_generation && action.width==m_frame_input_targets.shown().anvil_width &&
        action.height==m_frame_input_targets.shown().anvil_height) action.anvil_display_token=m_frame_input_targets.shown().anvil_token;
    if(kind==Simulation_Ui_Action_Inbox::Kind::Container_Click)
        action.survey_enlarge_token=m_frame_input_targets.shown().panel.survey_enlarge_token;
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
        if (action.width != width || action.height != height) continue;
        switch (action.kind) {
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Click:
            if (m_inventory_panel_open && !is_container_open()) apply_inventory_click(action);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Release:
            if (m_inventory_panel_open && !is_container_open()) apply_inventory_release(action);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Page:
            if (m_inventory_panel_open && !is_container_open()) apply_inventory_page(action.page_direction);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Container_Click:
            if (!m_inventory_panel_open && !m_workbench_recipe_book && is_container_open() && !m_anvil_name_input.editing(action.generation)) apply_container_click(action);
            break;
        default: break; // text handled above
        }
    }
    publish_panel_state();
}

void Game::inventory_click(bool right) {
    post_ui_action(Simulation_Ui_Action_Inbox::Kind::Inventory_Click, right);
}

void Game::apply_inventory_click(const Simulation_Ui_Action_Inbox::Action& action) {
    const bool right = action.right;
    m_inventory_drag_origin=-1;
    const Panel_View v = build_inventory_panel();
    const glm::vec2 cursor{action.cursor_x, action.cursor_y};
    const int w = action.width, h = action.height;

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
        if(pickup&&m_inventory_ptr->has_carried_stack()&&m_game_mode==Game_Mode::Creative)m_inventory_drag_origin=id;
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

void Game::inventory_release() {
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
    if (direction > 0) m_inventory_ptr->next_page();
    else m_inventory_ptr->previous_page();
}

void Game::on_inventory_opened(){
    m_ui_actions.reset_session();
    m_inventory_ptr->reveal_container_return();
    m_audio.play(Audio::Sound::InventoryOpen,{},.55f,2,true);
    m_inventory_panel_open.store(true,std::memory_order_release);}
void Game::on_inventory_closed() {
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
    case Block_Entity_Type::Copper_Dispenser:
    case Block_Entity_Type::Copper_Dropper:
    case Block_Entity_Type::Hopper:
        v.title = m_container_session.get_type()==Block_Entity_Type::Hopper?(m_freight_cargo?tr("panel.hopper_cart"):"Hopper"):m_container_session.get_type()==Block_Entity_Type::Copper_Dispenser?"Copper Dispenser":"Copper Dropper";
        v.layout = Panel_Layouts::chest(own, true, offset, k_hotbar_start);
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
        v.enchant_shelves=loaded_shelf_circle(*m_chunk_manager_ptr,m_world_container.anchor());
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
                if(!result.is_empty())v.title=tr("survey.enlarge_title");
                v.slots.push_back(make_hud_slot(result));
            } else {
                v.slots.push_back(make_hud_slot(m_container_session.peek_crafting_output()));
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
    const float extra=(has_chart?25.f:0.f)+(has_heathwatch?25.f:0.f);
    const std::string profession=resident->profession==Village::Profession::Surveyor
        ?tr("village.surveyor"):Village::name(resident->profession);
    v.title=tr("village.trade")+" - "+profession;
    v.layout.size={176.0f,200.0f+extra};
    v.layout.labels.push_back({tr("village.offers"),{8.0f,8.0f}});
    const auto offers=Village::offers(resident->profession);
    for(int n=0;n<3;++n) {
        const auto offer=offers[static_cast<size_t>(n)];
        if(offer.cost==0 || offer.result==0)continue;
        const float y=22.0f+n*25.0f;
        v.layout.slots.push_back({{22.0f,y},600+n,false});
        v.slots.push_back(make_hud_slot(Item_Stack{static_cast<Block_Types>(offer.cost),offer.cost_count}));
        v.layout.labels.push_back({"=>",{92.0f,y+4.0f}});
        v.layout.slots.push_back({{128.0f,y},700+n,true});
        v.slots.push_back(make_hud_slot(Item_Stack{static_cast<Block_Types>(offer.result),offer.result_count}));
    }
    if(has_chart){
        v.layout.slots.push_back({{22.0f,97.0f},603,false});
        v.slots.push_back(make_hud_slot({Ocean_Chart::currency,Ocean_Chart::price}));
        v.layout.labels.push_back({"=>",{92.0f,101.0f}});
        v.layout.slots.push_back({{128.0f,97.0f},700+Ocean_Chart::offer_index,true});
        Item_Stack chart{k_filled_survey_map,1};chart.custom_name=tr("survey.ocean_chart");
        v.slots.push_back(make_hud_slot(chart));
    }
    if(has_heathwatch){
        v.layout.slots.push_back({{22.0f,122.0f},604,false});
        v.slots.push_back(make_hud_slot({Heathwatch_Chart::currency,Heathwatch_Chart::price}));
        v.layout.labels.push_back({"=>",{92.0f,126.0f}});
        v.layout.slots.push_back({{128.0f,122.0f},700+Heathwatch_Chart::offer_index,true});
        Item_Stack chart{k_filled_survey_map,1};chart.custom_name=tr("survey.heathwatch_chart");
        v.slots.push_back(make_hud_slot(chart));
    }
    v.layout.labels.push_back({tr("village.inventory"),{8.0f,102.0f+extra}});
    // Trade slots don't store player items. The inventory remains the same 36 slots.
    Panel_Layouts::append_player_slots(v.layout,8.0f,114.0f+extra,172.0f,true,1000,k_hotbar_start);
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
    m_hud_ptr->draw_panel_screen(w,h,m_renderer_ptr->get_texture_atlas(),v.layout,v.slots,hovered,
        v.carried?&*v.carried:nullptr,cursor.x,cursor.y,v.title);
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
    post_ui_action(Simulation_Ui_Action_Inbox::Kind::Container_Click, right);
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
    const bool right = action.right;
    if(m_villages.trade_open()) {
        const Panel_View v=build_trade_panel();
        const glm::vec2 cursor{action.cursor_x, action.cursor_y};
        const int index=Hud::get_panel_slot_at(action.width,action.height,
            v.layout,cursor.x,cursor.y);
        if(index<0)return;
        const int id=v.layout.slots[static_cast<size_t>(index)].id;
        if(id==700+Heathwatch_Chart::offer_index){
            const auto* resident=m_villages.trader();
            if(!resident||resident->profession!=Village::Profession::Surveyor||!m_survey_available||!m_world_generator||
               m_world_generator->get_dimension_id()!=Dimension_Id::Overworld||!m_world_generator->heathwatch_landmarks_enabled())return;
            if(!m_inventory_ptr->has_resource(Heathwatch_Chart::currency,Heathwatch_Chart::price)){
                push_chat_message(tr("survey.heathwatch_cost"));return;
            }
            if(!m_survey_maps.stage_id()){push_chat_message(tr("survey.unavailable"));return;}
            if(m_heathwatch_chart_request.result.valid()){
                push_chat_message(tr("survey.heathwatch_searching"));return;
            }
            const auto p=resident->mob.get_position();
            if(!std::isfinite(p.x)||!std::isfinite(p.z)||std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f){
                push_chat_message(tr("survey.no_heathwatch_site"));return;
            }
            const int x=int(std::floor(p.x)),z=int(std::floor(p.z));
            const auto world=m_world_generator;
            try{
                auto result=std::async(std::launch::async,[world,x,z](){
                    return world->locate_heathwatch_landmark(x,z);
                });
                m_heathwatch_chart_request={world,m_world_session.generation(),resident->id,
                    m_ui_actions.ticket().generation,std::move(result)};
            }catch(...){push_chat_message(tr("survey.unavailable"));return;}
            push_chat_message(tr("survey.heathwatch_searching"));
        }else if(id==700+Ocean_Chart::offer_index){
            if(!m_inventory_ptr->has_resource(Ocean_Chart::currency,Ocean_Chart::price)){
                push_chat_message(tr("survey.chart_cost"));return;
            }
            if(!m_survey_maps.stage_id()){
                push_chat_message(tr("survey.unavailable"));return;
            }
            const auto* resident=m_villages.trader();
            if(!resident||!m_world_generator)return;
            const auto p=resident->mob.get_position();
            if(!std::isfinite(p.x)||!std::isfinite(p.z)||std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f){
                push_chat_message(tr("survey.no_ocean_site"));return;
            }
            std::optional<glm::ivec3> target;
            try{target=m_world_generator->locate_ocean_landmark(int(std::floor(p.x)),int(std::floor(p.z)));}
            catch(const std::bad_alloc&){}
            if(!target){push_chat_message(tr("survey.no_ocean_site"));return;}
            const auto result=Ocean_Chart::buy(*m_inventory_ptr,m_survey_maps,target->x,target->z,diagnostic_inventory_observer(),this);
            if(result==Inventory::Exchange_Result::Success){
                m_survey_dirty=true;
                try {m_audio.play(Audio::Sound::Trade,glm::vec3(0),.8f,2,true);}catch(...){}
                push_chat_message(tr("survey.chart_purchased"));
            }else push_chat_message(tr(result==Inventory::Exchange_Result::Full?"survey.chart_full":"survey.unavailable"));
        } else if(id>=700 && id<703) {
            std::string feedback;
            // Read the concrete offer, but only award after the owner has
            // completed the exchange; the rendered preview/price is not evidence.
            const auto* resident=m_villages.trader();
            std::optional<Advancements::Id> trade_stamp;
            if(resident&&milestone_actor_active()&&m_world_session.settings().dimension=="overworld"){
                const auto delta=resident->mob.get_position()-m_player_ptr->get_position();
                if(glm::dot(delta,delta)<=8.f*8.f){
                    const auto offer=Village::offers(resident->profession)[static_cast<std::size_t>(id-700)];
                    const auto emerald=static_cast<Block_ID>(Block_Types::Emerald);
                    if(offer.cost_count>0&&offer.result_count>0){
                        if(offer.result==emerald&&offer.cost!=emerald)trade_stamp=Advancements::Id::Market_Sale;
                        if(offer.cost==emerald&&offer.result!=emerald)trade_stamp=Advancements::Id::Market_Supply;
                    }
                }
            }
            const bool committed=m_villages.trade(id-700,*m_inventory_ptr,feedback,diagnostic_inventory_observer(),this);
            if(committed&&trade_stamp)award_advancement(*trade_stamp);
            if(committed)try { m_audio.play(Audio::Sound::Trade,glm::vec3(0),.8f,2,true); } catch (...) {}
            if(!feedback.empty())try { push_chat_message(feedback); } catch (...) {}
        } else if(id>=1000 && id<1000+static_cast<int>(Inventory::k_panel_slot_count)) {
            const size_t slot=static_cast<size_t>(id-1000);
            const bool shift=!right && action.shift;
            Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,[&](Inventory& i){
                if(shift)i.quick_move_panel(slot);
                else if(right)i.right_click_panel_slot(slot);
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
    if (m_container_session.get_type()==Block_Entity_Type::Enchanting_Table) {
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
        if(!m_container_session.take_displayed_anvil_output(*m_inventory_ptr,shift,action.anvil_display_token))return;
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
                LOG_INFO("[Survey] Enlarged old="+std::to_string(old)+" new="+std::to_string(made)+" span=384");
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
    if (shift) m_container_session.quick_move(session_index,*m_inventory_ptr,m_world_container.paired(),notice);
    else m_container_session.click_slot(session_index,*m_inventory_ptr,m_world_container.paired(),right,notice);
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
    if(smelting&&m_container_session.get_container_slot(Block_Entity_Slots::furnace_output).count<furnace_before)
        award_advancement(Advancements::Id::Smelt);
    m_audio.play(crafting&&ingredients()<before?Audio::Sound::Craft:Audio::Sound::Click,glm::vec3(0),.45f,2,true);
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
    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Pack Donkey] Cargo opened");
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

void Game::poll_heathwatch_chart(){
    auto& pending=m_heathwatch_chart_request;
    if(!pending.result.valid()||pending.result.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    // get() above a ready future cannot wait on the worker. Keep the old
    // World_Generator alive until this point, including across world switches.
    std::optional<glm::ivec3> target;
    bool failed=false;
    try{target=pending.result.get();}
    catch(...){failed=true;}
    const auto* resident=m_villages.trader();
    const bool still_valid=m_player_ptr&&m_player_ptr->is_alive()&&!m_spectator&&m_inventory_ptr&&
        m_survey_available&&resident&&resident->id==pending.trader_id&&resident->profession==Village::Profession::Surveyor&&
        pending.world&&m_world_generator==pending.world&&pending.generation==m_world_session.generation()&&
        pending.panel_generation==m_ui_actions.ticket().generation&&
        m_world_generator->get_dimension_id()==Dimension_Id::Overworld&&m_world_generator->heathwatch_landmarks_enabled();
    pending.world.reset();
    if(!still_valid)return;
    if(failed){push_chat_message(tr("survey.unavailable"));return;}
    if(!target){push_chat_message(tr("survey.no_heathwatch_site"));return;}
    if(!m_inventory_ptr->has_resource(Heathwatch_Chart::currency,Heathwatch_Chart::price)){
        push_chat_message(tr("survey.heathwatch_cost"));return;
    }
    const auto result=Heathwatch_Chart::buy(*m_inventory_ptr,m_survey_maps,target->x,target->z,
        diagnostic_inventory_observer(),this);
    if(result==Inventory::Exchange_Result::Success){
        m_survey_dirty=true;
        try{m_audio.play(Audio::Sound::Trade,glm::vec3(0),.8f,2,true);}catch(...){}
        push_chat_message(tr("survey.heathwatch_purchased"));
    }else push_chat_message(tr(result==Inventory::Exchange_Result::Full?"survey.heathwatch_full":"survey.unavailable"));
}
