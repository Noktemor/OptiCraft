//
// Created by noktemor on 28.03.2026.
//

#ifndef OPTICRAFT_INPUT_MANAGER_H
#define OPTICRAFT_INPUT_MANAGER_H

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <array>
#include "input/Simulation_Input_Inbox.h"

class Input_Manager {
private:
    GLFWwindow* m_window_ptr;

    // Состояния клавиш
    using Key_State = std::array<bool, GLFW_KEY_LAST + 1>;
    Key_State m_key_current{}, m_key_previous{};
    Key_State m_key_pending_press{}, m_key_pending_release{};
    Key_State m_key_frame_press{}, m_key_frame_release{};

    // Мышь
    bool m_is_first_mouse;
    float m_last_mouse_x;
    float m_last_mouse_y;
    float m_mouse_delta_x;
    float m_mouse_delta_y;
    float m_scroll_accum = 0.0f;
    float m_scroll_frame = 0.0f;
    using Button_State = std::array<bool, GLFW_MOUSE_BUTTON_LAST + 1>;
    Button_State m_mouse_current{}, m_mouse_previous{};
    Button_State m_mouse_pending_press{}, m_mouse_frame_press{};

    Simulation_Input_Inbox m_tick_inbox;
    Simulation_Input_Inbox::Sample m_tick_snapshot{};
    bool m_tick_input_enabled = false;
public:
    unsigned tick_drop_request() const { return m_tick_snapshot.drop_request; }
private:
    // Настройки
    float m_mouse_sensitivity;

    // Маппинг клавиш (можно грузить из конфига)
    int m_key_forward;
    int m_key_backward;
    int m_key_left;
    int m_key_right;
    int m_key_jump;
    int m_key_crouch;
    int m_key_sprint;


public:
    Input_Manager(GLFWwindow* window_ptr);
    void rebind_window(GLFWwindow* window_ptr);

    // Frontend captures inputs once per rendered frame. Returns false when a
    // bounded edge queue is full; the caller should surface the overflow.
    // Platform thread only: poll movement/release levels without consuming
    // GLFW edges, changing frame maps, or admitting a new jump/click.
    void refresh_tick_levels(bool enabled);
    [[nodiscard]] bool pending_key_press(int key) const noexcept;
    [[nodiscard]] bool latch_tick_input(bool enabled);
    [[nodiscard]] bool latch_tick_input(bool enabled, const Simulation_Input_Inbox::Look_Basis& look);
    [[nodiscard]] Simulation_Input_Inbox::Look_Basis tick_look_basis() const { return m_tick_snapshot.look; }
    [[nodiscard]] Simulation_Input_Inbox::Look_Basis tick_action_look_basis() const { return m_tick_snapshot.action_look; }
    // Lifecycle operation: both owners must be quiescent (world reset/rebind).
    void reset_tick_input();
    void cancel_pending_tick_input(const Simulation_Input_Inbox::Look_Basis& look) { m_tick_inbox.cancel_pending(look); }
    void begin_tick_input();
    // Frontend mouse queries never read simulation state. Simulation queries
    // never read the GLFW maps. The tick sample stays valid through Post/Physics.
    bool tick_mouse_button_pressed(int button) const noexcept;
    bool tick_mouse_button_held(int button) const noexcept;
    // Frontend-only callbacks: retain short edges even if press and release
    // are both delivered during one glfwPollEvents(). No heap allocations.
    void record_key_event(int key, int action) noexcept;
    void record_mouse_button_event(int button, int action) noexcept;
    void discard_pending_edges() noexcept;
    void update(); // Вызывать каждый кадр

    // Проверка состояния клавиш
    bool is_key_pressed(int key) const;      // Только в этом кадре нажата
    bool is_key_held(int key) const;         // Удерживается
    bool is_key_released(int key) const;     // Только в этом кадре отпущена

    // Ввод движения
    struct Move_Input {
        float forward;  // W/S: -1..1
        float strafe;   // A/D: -1..1
        bool jump;
        bool crouch;
        bool sprint = false;   // Ctrl: бег на земле, ускорение в полёте (лошадь читает Ctrl сама)
    };
    Move_Input get_movement_input() const;
    // Simulation-owned immutable movement state, captured at begin_tick_input.
    Move_Input get_tick_movement_input() const;

    // Ввод мыши
    struct Mouse_Delta {
        float x;
        float y;
    };
    void update_mouse(double xpos, double ypos);
    Mouse_Delta get_mouse_delta() const;
    void reset_mouse_delta();
    void reset_mouse_tracking();

    // Колесо: накапливается между кадрами, update() переносит накопленное в «значение кадра».
    void add_scroll(double yoffset) { m_scroll_accum += static_cast<float>(yoffset); }
    float get_scroll_delta() const { return m_scroll_frame; }

    bool is_mouse_button_pressed(int button) const;
    bool is_mouse_button_held(int button) const;

    // Настройки
    void set_mouse_sensitivity(float sens) { m_mouse_sensitivity = sens; }
    float get_mouse_sensitivity() const { return m_mouse_sensitivity; }

    void set_key_binding(int action, int key);
    int get_key_binding(int action) const;
};

#endif //OPTICRAFT_INPUT_MANAGER_H
