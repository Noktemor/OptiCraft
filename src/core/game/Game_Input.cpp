#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"

#include "commands/Command_System.h"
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
#include "utils/text/Utf8.h"
#include "world/storage/Diagnostic_Inventory_Edit.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <glm/gtc/matrix_transform.hpp>
#include <optional>
#include <string_view>
#include <utility>

void Game::handle_gameplay_input() {
    using K=Gameplay_Input_Inbox::Key;
    const auto ticket=m_gameplay_inputs.ticket();
    Gameplay_Input_Inbox::Frame frame;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F8)) frame.keys|=K::Settings;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_U)) frame.keys|=K::Waypoints;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_G)) frame.keys|=K::Grid;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_P)) frame.keys|=K::Circle;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_L)) frame.keys|=K::Labels;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_M)) frame.keys|=K::Map;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_I)) frame.keys|=K::ZoomOut;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_O)) frame.keys|=K::ZoomIn;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_Z)) frame.keys|=K::Enlarged;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_Y)) frame.keys|=K::Rotating;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_K)) frame.keys|=K::Radar;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_N)) frame.keys|=K::Mode;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_B)) frame.keys|=K::Add;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_J)) frame.keys|=K::Remove;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F1)) frame.keys|=K::CycleGame;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F3)) frame.keys|=K::Debug;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F4)) frame.keys|=K::Extended;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F10)) frame.keys|=K::AdvanceTime;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_LEFT_BRACKET)) frame.keys|=K::Previous;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_RIGHT_BRACKET)) frame.keys|=K::Next;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F)) frame.keys|=K::Cargo;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_V)) frame.keys|=K::Swap_Offhand;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_SPACE)) frame.keys|=K::Jump;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_LEFT_SHIFT)) frame.keys|=K::Dismount;
    if (!frame.pressed(K::Settings) && !frame.pressed(K::Waypoints)) {
        auto mouse_delta=m_input_ptr->get_mouse_delta();
        m_camera_ptr->rotate(mouse_delta.x,mouse_delta.y);
        m_input_ptr->reset_mouse_delta();
    }
    frame.scroll=m_input_ptr->get_scroll_delta();
    for(int key=GLFW_KEY_1;key<=GLFW_KEY_9;++key) {
        if(m_input_ptr->is_key_pressed(key)){frame.slot=key-GLFW_KEY_1;break;}
    }
    const auto move=m_input_ptr->get_movement_input();
    frame.forward=move.forward; frame.strafe=move.strafe;
    frame.space_held=m_input_ptr->is_key_held(GLFW_KEY_SPACE);
    frame.ctrl_held=m_input_ptr->is_key_held(GLFW_KEY_LEFT_CONTROL);
    frame.ctrl_pressed=m_input_ptr->is_key_pressed(GLFW_KEY_LEFT_CONTROL);
    frame.ctrl_released=m_input_ptr->is_key_released(GLFW_KEY_LEFT_CONTROL);
    const auto front=m_camera_ptr->get_front(),right=m_camera_ptr->get_right();
    frame.look.front={front.x,front.y,front.z};frame.look.right={right.x,right.y,right.z};
    if(m_gameplay_inputs.post(ticket,frame)==Gameplay_Input_Inbox::Result::Full)
        LOG_WARN("Gameplay input queue is full; frame commands rejected");
}

bool Game::process_gameplay_frame_commands() {
    bool ride_jump=false,ride_sprint_toggle=false;
    for(std::size_t i=0;i<Gameplay_Input_Inbox::drain_budget;++i) {
        const auto packet=m_gameplay_inputs.take();
        if(!packet)break;
        if(!m_gameplay_inputs.current(packet->ticket))continue;
        if(apply_gameplay_frame_commands(packet->frame)) {
            // The newly opened UI owns subsequent input. Do not execute old
            // gameplay packets behind its opening packet.
            m_gameplay_inputs.reset();
            publish_panel_state();
            return true;
        }
        if (m_mobs.is_riding()) {
            ride_jump |= packet->frame.pressed(Gameplay_Input_Inbox::Jump);
            if (packet->frame.pressed(Gameplay_Input_Inbox::Dismount))m_mobs.request_dismount();
            ride_sprint_toggle |= packet->ctrl_released_after &&
                *packet->ctrl_released_after < Config::horse_sprint_tap_max_seconds;
        }
    }
    apply_ride_levels(ride_jump,ride_sprint_toggle);
    publish_panel_state();
    return false;
}

bool Game::apply_gameplay_frame_commands(const Gameplay_Input_Inbox::Frame& frame) {
    using K=Gameplay_Input_Inbox::Key;
    if (frame.pressed(K::Settings) || frame.pressed(K::Waypoints)) {
        m_minimap.bind(dimension_data_file("waypoints"),m_world_session.settings().seed);
        m_minimap.panel=frame.pressed(K::Settings)?Minimap::Panel::Settings:Minimap::Panel::Waypoints;
        m_minimap.selection=0;m_ui_actions.reset_session();return true;
    }
    if (frame.pressed(K::Grid)) m_minimap.grid=!m_minimap.grid;
    if (frame.pressed(K::Circle)) m_minimap.circle=!m_minimap.circle;
    if (frame.pressed(K::Labels)) m_minimap.world_labels=!m_minimap.world_labels;
    if (frame.pressed(K::Map)) m_minimap.enabled=!m_minimap.enabled;
    if (frame.pressed(K::ZoomOut)) m_minimap.zoom=std::max(0,m_minimap.zoom-1);
    if (frame.pressed(K::ZoomIn)) m_minimap.zoom=std::min(2,m_minimap.zoom+1);
    if (frame.pressed(K::Enlarged)) m_minimap.enlarged=!m_minimap.enlarged;
    if (frame.pressed(K::Rotating)) m_minimap.rotating=!m_minimap.rotating;
    if (frame.pressed(K::Radar)) m_minimap.radar=!m_minimap.radar;
    if (frame.pressed(K::Mode)) m_minimap.mode=static_cast<Minimap::Mode>((static_cast<int>(m_minimap.mode)+1)%3);
    
    if (frame.pressed(K::Add)) {m_minimap.bind(dimension_data_file("waypoints"),m_world_session.settings().seed);m_minimap.add_waypoint(m_player_ptr->get_position());}
    if (frame.pressed(K::Remove)) {m_minimap.bind(dimension_data_file("waypoints"),m_world_session.settings().seed);m_minimap.remove_nearest(m_player_ptr->get_position());}

    if (frame.pressed(K::CycleGame) && !m_mobs.is_riding()) {
        cycle_game_mode();
    }

    if (frame.pressed(K::Debug)) {
        m_show_debug_hud = !m_show_debug_hud;
    }

    // F4 — расширенный отладочный блок, работает только при открытом F3.
    if (m_show_debug_hud && frame.pressed(K::Extended)) {
        m_show_debug_extended = !m_show_debug_extended;
    }

    // F10 — только в debug-режиме (F3), по требованию: не хотим, чтобы обычный игрок
    // случайно перематывал время суток нажатием функциональной клавиши. 1 нажатие = 1 минута
    // игрового времени; при цикле в 20 минут 10 нажатий переводят день в ночь и наоборот.
    if (m_show_debug_hud && frame.pressed(K::AdvanceTime)) {
        m_day_night_cycle.advance(60.0f);
    }

    if(m_rail_carts.ridden()&&frame.pressed(K::Dismount))dismount_rail_cart(true);
    if(m_row_boats.ridden()&&frame.pressed(K::Dismount))dismount_row_boat(true);
    frame.apply_hotbar(*m_inventory_ptr);
    if(frame.pressed(K::Swap_Offhand)&&!m_spectator&&m_player_ptr->is_alive()){
        Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,
            [](Inventory& inv){inv.swap_offhand();});
        m_player_actions.reset_shield();
        m_audio.play(Audio::Sound::Equip,{},.55f,2,true);
    }

    if(frame.pressed(K::Cargo)){
        if(const auto cargo=m_mobs.ridden_pack_cargo();cargo&&open_pack_cargo(cargo)){
            m_mobs.clear_ride_input();
            return true;
        }
    }
    if(m_mobs.riding_slime() && frame.pressed(K::Cargo)){
        auto cargo=m_mobs.ridden_cargo();
        if(cargo&&!cargo->slots.empty()){
            m_inventory_ptr->retry_container_return();
            if(!recover_detached_container_cursor()||m_inventory_ptr->has_pending_container_return()) {push_chat_message("Free inventory space or recover the previous cursor in inventory first.");return false;}
            m_carrier_cargo=std::move(cargo);m_ui_actions.reset_session();m_container_session.open(*m_carrier_cargo);m_world_container.clear();
            m_mobs.clear_ride_input();m_block_interaction_ptr->cancel_actions();
            m_audio.play(Audio::Sound::Chest,{},.65f,2,true);return true;
        }
        push_chat_message("Attach a chest with right click first.");
    }
    return false;
}

void Game::apply_ride_levels(bool jump,bool sprint_toggle) {
    if (!m_mobs.is_riding()) {
        m_mobs.clear_ride_input();
        return;
    }
    const auto levels=m_gameplay_inputs.ride_levels();
    // S brakes a horse; it also steers a ridden slime. Held Ctrl and jump
    // control the slime's vertical movement.
    glm::vec3 front(levels.look.front[0],0.f,levels.look.front[2]);
    glm::vec3 right(levels.look.right[0],0.f,levels.look.right[2]);
    if (glm::length(front)>0.001f)front=glm::normalize(front);
    if (glm::length(right)>0.001f)right=glm::normalize(right);
    const bool slime=m_mobs.riding_slime();
    glm::vec3 wish=front*(slime?levels.forward:std::max(levels.forward,0.f))+right*levels.strafe;
    if (glm::length(wish)>0.001f)wish=glm::normalize(wish);
    Horse_Ride_Input ride;
    ride.wish_dir=wish;
    ride.throttle=levels.forward;
    ride.vertical=slime?float(levels.space_held)-float(levels.ctrl_held):0.f;
    ride.jump=jump;
    ride.jump_held=levels.space_held;
    ride.controls_active=true;
    ride.sprint_toggle=sprint_toggle;
    ride.handbrake=levels.ctrl_held && levels.ctrl_held_seconds>=Config::horse_drift_hold_seconds;
    m_mobs.set_ride_input(ride);
}

void Game::set_gameplay_input_active(bool active) {
    m_frontend_input_active.store(active,std::memory_order_release);
    m_window_ptr->set_cursor_mode(active ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    m_input_ptr->reset_mouse_tracking();
}

// ============================================================================
//  Экраны и текстовый ввод
// ============================================================================
glm::vec2 Game::get_cursor_position() const {
    const auto cursor = m_window_ptr->cursor_position();
    return {static_cast<float>(cursor.x), static_cast<float>(cursor.y)};
}

glm::ivec2 Game::get_window_size() const {
    return {m_window_ptr->get_width(), m_window_ptr->get_height()};
}

bool Game::is_caret_visible() const {
    return std::fmod(static_cast<float>(glfwGetTime()), 1.0f) < 0.5f;
}

void Game::clear_menu_frame() {
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (m_vulkan_game_mirror) {
        m_vulkan_game_mirror->setMenuClear({Config::clear_color_r, Config::clear_color_g, Config::clear_color_b});
        return;
    }
#endif
    m_renderer_ptr->drain_chunk_cache();
    m_renderer_ptr->clear_screen(Config::clear_color_r, Config::clear_color_g, Config::clear_color_b);
}

bool Game::has_presented_pause_screen(bool hardcore_death) const {
    const auto& targets=m_frame_input_targets.shown();
    return targets.pause_menu && targets.hardcore_death_menu==hardcore_death && targets.pause_width==m_window_ptr->get_width() &&
        targets.pause_height==m_window_ptr->get_height();
}

void Game::render_pause_screen(const Hud_Screen& screen,int hovered,bool hardcore_death) {
    render_hud_screen(screen,hovered);
    auto& targets=m_frame_input_targets.draft();
    targets.pause_menu=true;targets.hardcore_death_menu=hardcore_death;
    targets.pause_width=m_window_ptr->get_width();
    targets.pause_height=m_window_ptr->get_height();
}

void Game::render_hud_screen(const Hud_Screen& screen, int hovered,
                             const std::vector<Hud_World_Entry>* worlds,
                             int selected_world, float scroll_px) {
    if (screen.dirt_background) clear_menu_frame();
    m_hud_ptr->draw_menu_screen(m_window_ptr->get_width(), m_window_ptr->get_height(), screen, hovered,
                                worlds, selected_world, scroll_px, is_caret_visible());
}

void Game::render_loading_screen(const std::string& title, const std::string& status, float progress) {
    clear_menu_frame();
    m_hud_ptr->draw_loading_screen(m_window_ptr->get_width(), m_window_ptr->get_height(), title, status, progress);
}

void Game::begin_text_input(std::string* target, size_t max_length) {
    m_text_target = target;
    m_text_max = max_length;
    m_text_backspace_timer = 0.0f;
}

void Game::end_text_input() { m_text_target = nullptr; }

void Game::update_text_input(float delta_time) {
    if (m_chat.is_open()) return;
    if (!m_text_target) {
        if (!m_frame_input_targets.shown().panel.anvil_editing) return;
        using K=Simulation_Ui_Action_Inbox::Kind;
        if (m_input_ptr->is_key_pressed(GLFW_KEY_BACKSPACE)) {
            post_anvil_text(K::Anvil_Backspace);m_anvil_backspace_timer=.4f;
        } else if (m_input_ptr->is_key_held(GLFW_KEY_BACKSPACE)) {
            m_anvil_backspace_timer-=delta_time;
            if (m_anvil_backspace_timer<=0.f) {
                post_anvil_text(K::Anvil_Backspace);m_anvil_backspace_timer=.04f;
            }
        }
        return;
    }
    if (m_input_ptr->is_key_pressed(GLFW_KEY_BACKSPACE)) {
        Utf8::pop_back(*m_text_target);
        m_text_backspace_timer = 0.4f;
    } else if (m_input_ptr->is_key_held(GLFW_KEY_BACKSPACE)) {
        m_text_backspace_timer -= delta_time;
        if (m_text_backspace_timer <= 0.0f) {
            Utf8::pop_back(*m_text_target);
            m_text_backspace_timer = 0.04f;
        }
    }
}

void Game::on_text_char(unsigned int codepoint) {
    // Принимаем только то, что умеет рисовать шрифт HUD (ASCII + кириллица): иначе в строке
    // были бы невидимые символы. Лимиты длины — в символах, а не в байтах.
    if (!Utf8::is_supported_by_font(codepoint)) return;
    if(m_frame_input_targets.shown().panel.kind==Game_Panel_Frame::Kind::Book){
        if(!m_input_ptr->is_key_held(GLFW_KEY_LEFT_CONTROL)&&!m_input_ptr->is_key_held(GLFW_KEY_RIGHT_CONTROL))
            post_book_input(Simulation_Ui_Action_Inbox::Kind::Book_Character,codepoint);
        return;
    }
    if(m_frame_input_targets.shown().panel.kind==Game_Panel_Frame::Kind::Sign){
        post_sign_input(Simulation_Ui_Action_Inbox::Kind::Sign_Character,codepoint);
        return;
    }
    if (m_chat.is_open()) {
        m_chat.append(codepoint);
    } else if (m_text_target) {
        if(Utf8::length(*m_text_target) < m_text_max) Utf8::append(*m_text_target, codepoint);
    } else if (const auto& shown=m_frame_input_targets.shown();shown.expedition&&shown.expedition->recipes) {
        Simulation_Ui_Action_Inbox::Action action;
        action.kind=Simulation_Ui_Action_Inbox::Kind::Recipe_Character;action.codepoint=codepoint;
        if(m_ui_actions.post({shown.expedition_generation},action)==Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)
            LOG_WARN("Recipe search character queue full");
    } else if (m_frame_input_targets.shown().panel.anvil_can_edit || m_frame_input_targets.shown().panel.anvil_editing) {
        post_anvil_text(Simulation_Ui_Action_Inbox::Kind::Anvil_Character,codepoint);
    }
}

bool Game::is_key_pressed(int key) const {
    return m_input_ptr->is_key_pressed(key);
}

bool Game::is_mouse_button_pressed(int button) const {
    return m_input_ptr->is_mouse_button_pressed(button);
}

bool Game::is_mouse_button_held(int button) const {
    return m_input_ptr->is_mouse_button_held(button);
}

void Game::request_exit() {
    m_is_running = false;
}

void Game::open_chat(bool with_slash) {
    m_chat.open(with_slash);
    // Фронтенд снимает захват ввода; нейтральное движение применяется владельцем тика.
    set_gameplay_input_active(false);
}

void Game::close_chat() {
    if (m_chat.close()) set_gameplay_input_active(true);
}

void Game::push_chat_message(const std::string& text, bool is_error) {
    m_chat.push(text, is_error);
}

void Game::update_chat(float delta_time) {
    m_chat.update(delta_time, m_chat.is_open() && m_input_ptr->is_key_pressed(GLFW_KEY_BACKSPACE),
        m_chat.is_open() && m_input_ptr->is_key_held(GLFW_KEY_BACKSPACE));
}

void Game::submit_chat_line() {
    const bool was_open = m_chat.is_open();
    const auto line = m_chat.submit();
    if (was_open) set_gameplay_input_active(true);
    if (line.empty()) return;
    if (line.front() == '/') run_command(line.substr(1));
    else push_chat_message("<You> " + line);
}

void Game::chat_history_prev() { m_chat.history_prev(); }
void Game::chat_history_next() { m_chat.history_next(); }
void Game::chat_autocomplete() { m_chat.autocomplete(get_command_completions(m_chat.text())); }
