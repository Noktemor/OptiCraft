//
// Created by noktemor on 28.03.2026.
//

#include "utils/configs/Config_Camera.h"
#include "utils/profiling/Profiler.h"
#include "input/Input_Manager.h"
Input_Manager::Input_Manager(GLFWwindow* window_ptr)
    : m_window_ptr(window_ptr)
    , m_is_first_mouse(true)
    , m_last_mouse_x(0.0f)
    , m_last_mouse_y(0.0f)
    , m_mouse_delta_x(0.0f)
    , m_mouse_delta_y(0.0f)
    , m_mouse_sensitivity(Config::mouse_sensitivity)
    , m_key_forward(GLFW_KEY_W)
    , m_key_backward(GLFW_KEY_S)
    , m_key_left(GLFW_KEY_A)
    , m_key_right(GLFW_KEY_D)
    , m_key_jump(GLFW_KEY_SPACE)
    ,m_key_crouch(GLFW_KEY_LEFT_SHIFT)
    ,m_key_sprint(GLFW_KEY_LEFT_CONTROL)
{}

namespace {
// GLFW key tokens are sparse. Do not query the undefined gaps.
constexpr bool valid_key(int key) noexcept {
    return key == 32 || key == 39 || (key >= 44 && key <= 57) ||
           key == 59 || key == 61 || (key >= 65 && key <= 93) || key == 96 ||
           (key >= 161 && key <= 162) || (key >= 256 && key <= 269) ||
           (key >= 280 && key <= 284) || (key >= 290 && key <= 314) ||
           (key >= 320 && key <= 336) || (key >= 340 && key <= GLFW_KEY_LAST);
}
constexpr bool valid_button(int button) noexcept {
    return button >= 0 && button <= GLFW_MOUSE_BUTTON_LAST;
}
}

void Input_Manager::record_key_event(int key, int action) noexcept {
    if (!valid_key(key)) return;
    if (action == GLFW_PRESS) m_key_pending_press[key] = true;
    if (action == GLFW_RELEASE) m_key_pending_release[key] = true;
}

void Input_Manager::record_mouse_button_event(int button, int action) noexcept {
    if (valid_button(button) && action == GLFW_PRESS) m_mouse_pending_press[button] = true;
}

void Input_Manager::discard_pending_edges() noexcept {
    m_key_pending_press.fill(false);
    m_key_pending_release.fill(false);
    m_mouse_pending_press.fill(false);
    m_key_frame_press.fill(false);
    m_key_frame_release.fill(false);
    m_mouse_frame_press.fill(false);
}

void Input_Manager::update() {
    OC_ZONE("Input_Manager::update");
    m_scroll_frame = m_scroll_accum;
    m_scroll_accum = 0.0f;
    m_key_previous = m_key_current;
    m_mouse_previous = m_mouse_current;
    m_key_frame_press = m_key_pending_press;
    m_key_frame_release = m_key_pending_release;
    m_mouse_frame_press = m_mouse_pending_press;
    m_key_pending_press.fill(false);
    m_key_pending_release.fill(false);
    m_mouse_pending_press.fill(false);

    for (int key = GLFW_KEY_SPACE; key <= GLFW_KEY_LAST; ++key) {
        if (!valid_key(key)) continue;
        m_key_current[key] = (glfwGetKey(m_window_ptr, key) == GLFW_PRESS);
    }
    for (int button = GLFW_MOUSE_BUTTON_1; button <= GLFW_MOUSE_BUTTON_LAST; ++button) {
        m_mouse_current[button] = (glfwGetMouseButton(m_window_ptr, button) == GLFW_PRESS);
    }
}

bool Input_Manager::is_key_pressed(int key) const {
    return valid_key(key) && (m_key_frame_press[key] ||
           (m_key_current[key] && !m_key_previous[key]));
}

bool Input_Manager::is_key_held(int key) const {
    return valid_key(key) && m_key_current[key];
}

bool Input_Manager::is_key_released(int key) const {
    return valid_key(key) && (m_key_frame_release[key] ||
           (m_key_previous[key] && !m_key_current[key]));
}

Input_Manager::Move_Input Input_Manager::get_movement_input() const {
    Move_Input input{0.0f, 0.0f, false};

    if (is_key_held(m_key_forward)) input.forward += 1.0f;
    if (is_key_held(m_key_backward)) input.forward -= 1.0f;
    if (is_key_held(m_key_left)) input.strafe -= 1.0f;
    if (is_key_held(m_key_right)) input.strafe += 1.0f;
    if (is_key_held(m_key_jump)) input.jump = true;
    if (is_key_held(m_key_crouch)) input.crouch = true;
    if (is_key_held(m_key_sprint)) input.sprint = true;

    return input;
}

void Input_Manager::update_mouse(double xpos, double ypos) {
    if (m_is_first_mouse) {
        m_last_mouse_x = static_cast<float>(xpos);
        m_last_mouse_y = static_cast<float>(ypos);
        m_is_first_mouse = false;
        m_mouse_delta_x = 0.0f;
        m_mouse_delta_y = 0.0f;
        return;
    }

    // Multiple GLFW cursor callbacks can arrive before one gameplay frame.
    // Accumulate every movement rather than silently keeping only the last event.
    m_mouse_delta_x += (static_cast<float>(xpos) - m_last_mouse_x) * m_mouse_sensitivity;
    m_mouse_delta_y += (m_last_mouse_y - static_cast<float>(ypos)) * m_mouse_sensitivity;

    m_last_mouse_x = static_cast<float>(xpos);
    m_last_mouse_y = static_cast<float>(ypos);
}

Input_Manager::Mouse_Delta Input_Manager::get_mouse_delta() const {
    return {m_mouse_delta_x, m_mouse_delta_y};
}

void Input_Manager::reset_mouse_delta() {
    m_mouse_delta_x = 0.0f;
    m_mouse_delta_y = 0.0f;
}

void Input_Manager::reset_mouse_tracking() {
    double xpos = 0.0;
    double ypos = 0.0;
    glfwGetCursorPos(m_window_ptr, &xpos, &ypos);
    m_last_mouse_x = static_cast<float>(xpos);
    m_last_mouse_y = static_cast<float>(ypos);
    m_mouse_delta_x = 0.0f;
    m_mouse_delta_y = 0.0f;
    m_is_first_mouse = false;
}

bool Input_Manager::pending_key_press(int key) const noexcept {
    return valid_key(key) && m_key_pending_press[key];
}

void Input_Manager::refresh_tick_levels(bool enabled) {
    const auto ticket = m_tick_inbox.ticket();
    Simulation_Input_Inbox::Move move{};
    std::array<bool, Simulation_Input_Inbox::k_mouse_buttons> held{};
    // Never enable a route that the last ordinary gameplay frame disabled.
    if (enabled && m_tick_input_enabled) {
        const auto down = [this](int key) {
            return valid_key(key) && glfwGetKey(m_window_ptr, key) == GLFW_PRESS;
        };
        move.forward = float(down(m_key_forward)) - float(down(m_key_backward));
        move.strafe = float(down(m_key_right)) - float(down(m_key_left));
        move.crouch = down(m_key_crouch);
        move.sprint = down(m_key_sprint);
        // New presses must pass the ordinary input router first. Only carry
        // an already-admitted hold, and stop it immediately on release.
        move.jump = valid_key(m_key_jump) && m_key_current[m_key_jump] &&
            !m_key_pending_press[m_key_jump] && down(m_key_jump);
        for (int b = 0; b <= GLFW_MOUSE_BUTTON_LAST; ++b)
            held[b] = m_mouse_current[b] && !m_mouse_pending_press[b] &&
                glfwGetMouseButton(m_window_ptr, b) == GLFW_PRESS;
    }
    (void)m_tick_inbox.publish_levels(ticket, move, held);
}

bool Input_Manager::latch_tick_input(bool enabled) {
    return latch_tick_input(enabled, Simulation_Input_Inbox::Look_Basis{});
}

bool Input_Manager::latch_tick_input(bool enabled, const Simulation_Input_Inbox::Look_Basis& look) {
    // Producer cancellation must not modify a tick already being consumed.
    if (!enabled && m_tick_input_enabled) m_tick_inbox.reset_world();
    m_tick_input_enabled = enabled;
    // Obtain the epoch before sampling. Cancellation during capture must
    // invalidate this frame, rather than re-tag it as a new-world sample.
    const auto ticket = m_tick_inbox.ticket();
    Simulation_Input_Inbox::Sample sample;
    sample.look = look;
    // Paused/inventory input should publish the current view without adding
    // any clicks. In-world simulation still needs the view for target refresh.
    if (!enabled)
        return m_tick_inbox.publish(ticket, sample) !=
               Simulation_Input_Inbox::Post_Result::Queue_Full;
    const auto movement = get_movement_input();
    sample.move = {movement.forward, movement.strafe, movement.jump,
                   movement.crouch, movement.sprint};
    sample.move.jump |= is_key_pressed(m_key_jump);
    if (is_key_pressed(GLFW_KEY_Q))
        sample.drop_request = (is_key_held(GLFW_KEY_LEFT_CONTROL) ||
                               is_key_held(GLFW_KEY_RIGHT_CONTROL)) ? 2u : 1u;
    static_assert(GLFW_MOUSE_BUTTON_LAST < static_cast<int>(Simulation_Input_Inbox::k_mouse_buttons));
    for (int button=0; button<=GLFW_MOUSE_BUTTON_LAST; ++button) {
        sample.held[button] = m_mouse_current[button];
        sample.pressed[button] = is_mouse_button_pressed(button);
    }
    return m_tick_inbox.publish(ticket, sample) !=
           Simulation_Input_Inbox::Post_Result::Queue_Full;
}

void Input_Manager::reset_tick_input() {
    m_tick_inbox.reset_world();
    m_tick_snapshot = {};
    m_tick_input_enabled = false;
}

void Input_Manager::begin_tick_input() {
    m_tick_snapshot = m_tick_inbox.take_tick();
}

Input_Manager::Move_Input Input_Manager::get_tick_movement_input() const {
    const auto& move = m_tick_snapshot.move;
    return {move.forward, move.strafe, move.jump, move.crouch, move.sprint};
}

bool Input_Manager::is_mouse_button_pressed(int button) const {
    return valid_button(button) && (m_mouse_frame_press[button] ||
           (m_mouse_current[button] && !m_mouse_previous[button]));
}

bool Input_Manager::is_mouse_button_held(int button) const {
    return valid_button(button) && m_mouse_current[button];
}

bool Input_Manager::tick_mouse_button_pressed(int button) const noexcept {
    return button >= 0 && button < static_cast<int>(Simulation_Input_Inbox::k_mouse_buttons) &&
           m_tick_snapshot.pressed[button];
}

bool Input_Manager::tick_mouse_button_held(int button) const noexcept {
    return button >= 0 && button < static_cast<int>(Simulation_Input_Inbox::k_mouse_buttons) &&
           m_tick_snapshot.held[button];
}

void Input_Manager::set_key_binding(int action, int key) {
    switch (action) {
        case 0: m_key_forward = key; break;
        case 1: m_key_backward = key; break;
        case 2: m_key_left = key; break;
        case 3: m_key_right = key; break;
        case 4: m_key_jump = key; break;
    }
}

int Input_Manager::get_key_binding(int action) const {
    switch (action) {
        case 0: return m_key_forward;
        case 1: return m_key_backward;
        case 2: return m_key_left;
        case 3: return m_key_right;
        case 4: return m_key_jump;
        default: return -1;
    }
}

void Input_Manager::rebind_window(GLFWwindow* window_ptr) {
    m_window_ptr = window_ptr;
    m_key_current.fill(false); m_key_previous.fill(false);
    m_mouse_current.fill(false); m_mouse_previous.fill(false);
    discard_pending_edges();
    reset_tick_input();
    m_scroll_accum = m_scroll_frame = 0.0f;
    reset_mouse_tracking();
}
