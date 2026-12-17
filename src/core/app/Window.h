//
// Created by noktemor on 28.03.2026.
//

#ifndef OPTICRAFT_WINDOW_H
#define OPTICRAFT_WINDOW_H

#include <GLFW/glfw3.h>
#include <string>
#include <functional>
#include <memory>

class Window {
private:
    GLFWwindow* m_window_ptr;
    GLFWwindow* m_gl_window = nullptr;
    bool m_gl_ready=false;
    GLFWwindow* m_vk_window = nullptr;
    int m_cursor_mode = GLFW_CURSOR_NORMAL;
    bool m_viewport_pending = false;
    double m_cursor_x = 0.0, m_cursor_y = 0.0;
    void sample_cursor_position();
    void attach_callbacks(GLFWwindow* window);
    int m_width;
    int m_height;
    std::string m_title;
    bool m_is_open;
    class Present_Worker;
    std::unique_ptr<Present_Worker> m_present;
    bool m_async_present = false;
    void record_swap_time(double seconds);
    double m_swap_time_sum = 0.0;
    int m_swap_time_samples = 0;

    // Коллбэки
    std::function<void(double, double)> m_mouse_callback;
    std::function<void(int, int, int)> m_key_callback;
    std::function<void(int, int)> m_mouse_button_callback;
    std::function<void(bool)> m_focus_callback;
    std::function<void(unsigned int)> m_char_callback;
    std::function<void(double, double)> m_scroll_callback;

    // Статические коллбэки для GLFW
    static void mouse_callback_static(GLFWwindow* window, double xpos, double ypos);
    static void key_callback_static(GLFWwindow* window, int key, int scancode, int action, int mods);
    static void mouse_button_callback_static(GLFWwindow* window, int button, int action, int mods);
    static void focus_callback_static(GLFWwindow* window, int focused);
    static void char_callback_static(GLFWwindow* window, unsigned int codepoint);
    static void scroll_callback_static(GLFWwindow* window, double xoffset, double yoffset);
    static void framebuffer_size_callback_static(GLFWwindow* window, int width, int height);
    void update_framebuffer_size(int width, int height);

public:
    Window(int width, int height, const std::string& title);
    ~Window();

    // Запрет копирования
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    bool initialize(bool try_vulkan = false);
    bool initialize_opengl();
    bool has_opengl() const noexcept { return m_gl_ready; }
    GLFWwindow* vulkan_candidate() const noexcept { return m_vk_window; }
    bool is_vulkan() const noexcept { return m_vk_window && m_window_ptr == m_vk_window; }
    void select_vulkan(bool enabled);
    bool should_close() const;
    bool is_focused() const;
    // Called on the frontend, with the GL context current. While a swap is
    // lent to the driver thread, service_events must not access OpenGL.
    [[nodiscard]] bool swap_buffers(const std::function<void()>& service_events);
    void poll_events();
    // Graphics-owner operation, not part of event delivery.
    void apply_pending_viewport();

    // Геттеры
    GLFWwindow* get_glfw_ptr() { return m_window_ptr; }
    int get_width() const { return m_width; }
    int get_height() const { return m_height; }
    // Frontend-owned sample; reading it does not call the window system.
    struct Cursor_Position { double x, y; };
    Cursor_Position cursor_position() const noexcept { return {m_cursor_x, m_cursor_y}; }
    bool is_open() const { return m_is_open; }

    // Настройки
    void set_cursor_mode(int mode);
    void set_window_user_pointer(void* ptr);

    // Регистрация коллбэков
    void set_mouse_callback(std::function<void(double, double)> callback);
    void set_key_callback(std::function<void(int, int, int)> callback);
    void set_mouse_button_callback(std::function<void(int, int)> callback);
    void set_focus_callback(std::function<void(bool)> callback);
    // Ввод текста (символ уже с учётом раскладки/Shift) — нужен чату.
    void set_char_callback(std::function<void(unsigned int)> callback);
    // Колесо мыши: прокрутка списка миров и смена слота хотбара.
    void set_scroll_callback(std::function<void(double, double)> callback);
    void set_title(const std::string& title);
};

#endif //OPTICRAFT_WINDOW_H
