//
// Created by noktemor on 28.03.2026.
//

#include "utils/configs/Config_Render.h"
#include <glad/gl.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <system_error>
#include <thread>
#include "core/app/Window.h"
#include "utils/logging/Logger.h"

namespace {
void GLAD_API_PTR driver_debug_message(GLenum,GLenum type,GLuint id,GLenum severity,GLsizei,
                                      const GLchar* message,const void*) noexcept {
    if(type==GL_DEBUG_TYPE_ERROR || severity==GL_DEBUG_SEVERITY_HIGH)
        std::fprintf(stderr,"OpenGL driver [%u]: %s\n",id,message?message:"");
}
}

// Single frame in flight. Only the immutable GLFW handle crosses the lane;
// resize, input, frame ownership and swap telemetry stay on the frontend.
class Window::Present_Worker final {
public:
    explicit Present_Worker(GLFWwindow* window)
        : window_(window), thread_([this]{ run(); }) {}
    ~Present_Worker() {
        { std::lock_guard lock(mutex_); stop_=true; }
        changed_.notify_all();
        if (thread_.joinable()) thread_.join();
    }

    enum class Result { Presented, Retry_Synchronous, Swap_Error, Driver_Detach_Error };
    struct Outcome { Result result; double seconds; };

    Outcome present(const std::function<void()>& service_events) {
        if (glfwGetCurrentContext()!=window_)
            throw std::logic_error("OpenGL present requires the frontend context");
        // Do not queue until GLFW has released the context on this thread.
        glfwMakeContextCurrent(nullptr);
        if (glfwGetCurrentContext()!=nullptr)
            return {Result::Retry_Synchronous,0.0};

        std::exception_ptr frontend_error;
        Outcome done;
        {
            std::unique_lock lock(mutex_);
            pending_=true;
            changed_.notify_all();
            while (!changed_.wait_for(lock,std::chrono::milliseconds(1),[this]{ return !pending_; })) {
                lock.unlock();
                if (!frontend_error) {
                    try { service_events(); }
                    catch (...) { frontend_error=std::current_exception(); }
                }
                lock.lock();
            }
            done=outcome_;
        }
        if (done.result==Result::Driver_Detach_Error) {
            thread_.join();
        }
        glfwMakeContextCurrent(window_);
        if (glfwGetCurrentContext()!=window_)
            throw std::runtime_error("OpenGL present failed to restore the frontend context");
        if (frontend_error) std::rethrow_exception(frontend_error);
        return done;
    }
private:
    void run() {
        std::unique_lock lock(mutex_);
        for (;;) {
            changed_.wait(lock,[this]{ return pending_ || stop_; });
            if (stop_ && !pending_) return;
            lock.unlock();
            Outcome result{Result::Retry_Synchronous,0.0};
            glfwMakeContextCurrent(window_);
            if (glfwGetCurrentContext()==window_) {
                glfwGetError(nullptr);
                const double begin=glfwGetTime();
                glfwSwapBuffers(window_);
                const double elapsed=glfwGetTime()-begin;
                result={glfwGetError(nullptr)==GLFW_NO_ERROR ? Result::Presented : Result::Swap_Error,elapsed};
                glfwMakeContextCurrent(nullptr);
                // Never acknowledge a hand-back while the driver still owns
                // the context. Exiting the driver thread releases its binding.
                if (glfwGetCurrentContext()!=nullptr) {
                    lock.lock();
                    outcome_={Result::Driver_Detach_Error,0.0};
                    stop_=true;
                    pending_=false;
                    lock.unlock();
                    changed_.notify_all();
                    return;
                }
            }
            lock.lock();
            outcome_=result;
            pending_=false;
            changed_.notify_all();
        }
    }

    GLFWwindow* const window_;
    std::mutex mutex_;
    std::condition_variable changed_;
    bool pending_=false, stop_=false;
    Outcome outcome_{Result::Retry_Synchronous,0.0};
    std::thread thread_;
};

Window::Window(int width, int height, const std::string& title)
    : m_window_ptr(nullptr)
    , m_width(width)
    , m_height(height)
    , m_title(title)
    , m_is_open(false)
{}

Window::~Window() {
    m_present.reset();
    if (m_vk_window) glfwDestroyWindow(m_vk_window);
    if (m_gl_window) glfwDestroyWindow(m_gl_window);
    // glfwTerminate() вызывается в Game::~Game
}

bool Window::initialize(bool try_vulkan) {
    if (!glfwInit()) {
        LOG_ERROR("Failed to initialize GLFW");
        return false;
    }

    if (try_vulkan && glfwVulkanSupported()) {
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        m_vk_window = glfwCreateWindow(m_width, m_height, m_title.c_str(), nullptr, nullptr);
        if (m_vk_window) {
            m_window_ptr=m_vk_window;
            attach_callbacks(m_vk_window);
            int w=0,h=0;
            glfwGetFramebufferSize(m_vk_window,&w,&h);
            update_framebuffer_size(w,h);
            m_is_open=true;
            return true;
        }
        else LOG_WARN("Vulkan window creation failed; selecting OpenGL");
    } else if (try_vulkan) {
        LOG_WARN("Vulkan loader unavailable; selecting OpenGL");
    }

    return initialize_opengl();
}

bool Window::initialize_opengl() {
    if (m_gl_window && m_gl_ready) return true;
    // Ask for a modern context first so EXT/NV mesh shading can be used when the driver
    // exposes it. Keep the GL 4.3 fallback because the existing compute mesher needs 4.3,
    // not 4.6; machines without mesh shaders therefore keep working unchanged.
    int window_width=m_width, window_height=m_height;
    int window_x=0, window_y=0;
    const bool replacing_visible_vulkan=is_vulkan() && glfwGetWindowAttrib(m_vk_window,GLFW_VISIBLE);
    if (replacing_visible_vulkan) {
        glfwGetWindowSize(m_vk_window,&window_width,&window_height);
        glfwGetWindowPos(m_vk_window,&window_x,&window_y);
    }
    const char* present_mode=std::getenv("OPTICRAFT_ASYNC_GL_PRESENT");
    const bool request_async=!present_mode || std::strcmp(present_mode,"0")!=0;
    constexpr int requested_versions[][2] = {{4, 6}, {4, 5}, {4, 3}};
    for (const auto& version : requested_versions) {
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, version[0]);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, version[1]);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        // A release-triggered flush could move the original stall back to
        // the frontend. Enable hand-off only if the driver honors this hint.
        if (request_async) glfwWindowHint(GLFW_CONTEXT_RELEASE_BEHAVIOR,GLFW_RELEASE_BEHAVIOR_NONE);
        m_gl_window = glfwCreateWindow(window_width, window_height, m_title.c_str(), nullptr, nullptr);
        if (m_gl_window) {
            LOG_INFO("Created OpenGL context request " + std::to_string(version[0]) + "." +
                     std::to_string(version[1]));
            break;
        }
    }
    if (!m_gl_window) {
        LOG_ERROR("Failed to create an OpenGL 4.3+ core context");
        return false;
    }

    glfwMakeContextCurrent(m_gl_window);
    m_async_present=request_async &&
        glfwGetWindowAttrib(m_gl_window,GLFW_CONTEXT_RELEASE_BEHAVIOR)==GLFW_RELEASE_BEHAVIOR_NONE;
    // Make VSync explicit: if swap time remains near 16.6 ms with this disabled,
    // the remaining 60 FPS cap is imposed by the compositor or graphics driver.
    glfwSwapInterval(Config::vsync_enabled ? 1 : 0);
    LOG_INFO(std::string("VSync: ") + (Config::vsync_enabled ? "on" : "off"));

    if (glfwGetCurrentContext()!=m_gl_window || !gladLoadGL((GLADloadfunc)glfwGetProcAddress)) {
        LOG_ERROR("Failed to initialize GLAD");
        return false;
    }

    // Generated GLAD debug wrappers call glGetError both before and after
    // every GL command. They consume errors the engine needs for recovery,
    // and even wrap glGetError itself. Use the raw loaded dispatch instead.
    gladUninstallGLDebug();
    // Optional driver diagnostics do not drain the context error flags.
    if (const char* debug=std::getenv("OPTICRAFT_GL_DRIVER_DEBUG");
        debug && std::strcmp(debug,"1")==0 && glDebugMessageCallback) {
        glEnable(GL_DEBUG_OUTPUT);
        glDebugMessageCallback(driver_debug_message,nullptr);
    }

    const auto* gl_version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    LOG_INFO(std::string("OpenGL driver version: ") + (gl_version ? gl_version : "unknown"));
    const auto* gl_vendor = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
    const auto* gl_renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    LOG_INFO(std::string("OpenGL vendor: ") + (gl_vendor ? gl_vendor : "unknown"));
    LOG_INFO(std::string("OpenGL renderer: ") + (gl_renderer ? gl_renderer : "unknown"));

    // Настройки OpenGL
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glDepthFunc(GL_LESS);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    if (replacing_visible_vulkan) glfwSetWindowPos(m_gl_window,window_x,window_y);
    m_gl_ready=true;
    if (!m_window_ptr) m_window_ptr=m_gl_window;
    attach_callbacks(m_gl_window);
    int framebuffer_width = 0, framebuffer_height = 0;
    glfwGetFramebufferSize(m_gl_window, &framebuffer_width, &framebuffer_height);
    update_framebuffer_size(framebuffer_width, framebuffer_height);
    apply_pending_viewport();
    sample_cursor_position();
    m_is_open = true;
    return true;
}

void Window::attach_callbacks(GLFWwindow* window) {
    glfwSetWindowUserPointer(window, this);
    glfwSetCursorPosCallback(window, mouse_callback_static);
    glfwSetKeyCallback(window, key_callback_static);
    glfwSetMouseButtonCallback(window, mouse_button_callback_static);
    glfwSetWindowFocusCallback(window, focus_callback_static);
    glfwSetCharCallback(window, char_callback_static);
    glfwSetScrollCallback(window, scroll_callback_static);
    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback_static);
}

void Window::select_vulkan(bool enabled) {
    GLFWwindow* next = enabled && m_vk_window ? m_vk_window : m_gl_window;
    if (!next) return;
    if (m_window_ptr && m_window_ptr != next) glfwHideWindow(m_window_ptr);
    m_window_ptr = next;
    glfwMakeContextCurrent(enabled ? nullptr : m_gl_window);
    int w=0,h=0;
    glfwGetFramebufferSize(next,&w,&h);
    update_framebuffer_size(w,h);
    apply_pending_viewport();
    glfwSetInputMode(next, GLFW_CURSOR, m_cursor_mode);
    glfwSetWindowTitle(next, m_title.c_str());
    glfwShowWindow(next);
    sample_cursor_position();
    if (!enabled && m_vk_window) {
        glfwDestroyWindow(m_vk_window); m_vk_window = nullptr;
    }
}

bool Window::should_close() const {
    return glfwWindowShouldClose(m_window_ptr);
}

bool Window::is_focused() const {
    return m_window_ptr && glfwGetWindowAttrib(m_window_ptr, GLFW_FOCUSED) == GLFW_TRUE;
}

bool Window::swap_buffers(const std::function<void()>& service_events) {
    if (is_vulkan()) return false;
    if (m_async_present) {
        if (!m_present) {
            try {
                m_present=std::make_unique<Present_Worker>(m_gl_window);
                LOG_INFO("[OpenGL] Asynchronous present worker started");
            } catch (const std::system_error& error) {
                m_async_present=false;
                LOG_WARN(std::string("[OpenGL] Present worker unavailable: ")+error.what());
            }
        }
        if (m_present) {
            using R=Present_Worker::Result;
            const auto outcome=m_present->present(service_events);
            if (outcome.result==R::Presented) {
                record_swap_time(outcome.seconds);
                return true;
            }
            m_async_present=false;
            m_present.reset();
            LOG_WARN("[OpenGL] Present hand-off failed; using synchronous present");
            if (outcome.result!=R::Retry_Synchronous) return false;
        }
    }
    const double start_time=glfwGetTime();
    glfwGetError(nullptr);
    glfwSwapBuffers(m_gl_window);
    const bool presented=glfwGetError(nullptr)==GLFW_NO_ERROR;
    record_swap_time(glfwGetTime()-start_time);
    return presented;
}

void Window::record_swap_time(double seconds) {
    m_swap_time_sum += seconds;
    ++m_swap_time_samples;
    if (m_swap_time_samples == 120) {
        const double average_ms = (m_swap_time_sum / m_swap_time_samples) * 1000.0;
        LOG_INFO("Average glfwSwapBuffers time: " + std::to_string(average_ms) + " ms");
        m_swap_time_sum = 0.0;
        m_swap_time_samples = 0;
    }
}

void Window::poll_events() {
    glfwPollEvents();
    sample_cursor_position();
}

void Window::sample_cursor_position() {
    if (m_window_ptr) glfwGetCursorPos(m_window_ptr, &m_cursor_x, &m_cursor_y);
}

void Window::set_cursor_mode(int mode) {
    m_cursor_mode = mode;
    glfwSetInputMode(m_window_ptr, GLFW_CURSOR, mode);
    sample_cursor_position();
}

void Window::set_window_user_pointer(void* ptr) {
    glfwSetWindowUserPointer(m_window_ptr, ptr);
}

void Window::set_mouse_callback(std::function<void(double, double)> callback) {
    m_mouse_callback = callback;
}

void Window::set_key_callback(std::function<void(int, int, int)> callback) {
    m_key_callback = callback;
}

void Window::set_mouse_button_callback(std::function<void(int, int)> callback) {
    m_mouse_button_callback = std::move(callback);
}

void Window::set_focus_callback(std::function<void(bool)> callback) {
    m_focus_callback = std::move(callback);
}

void Window::set_char_callback(std::function<void(unsigned int)> callback) {
    m_char_callback = callback;
}

void Window::set_scroll_callback(std::function<void(double, double)> callback) {
    m_scroll_callback = callback;
}

void Window::set_title(const std::string& title) {
    m_title = title;
    if (m_window_ptr) glfwSetWindowTitle(m_window_ptr, m_title.c_str());
}

// Статические коллбэки
void Window::scroll_callback_static(GLFWwindow* window, double xoffset, double yoffset) {
    Window* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self && self->m_window_ptr == window && self->m_scroll_callback) {
        self->m_scroll_callback(xoffset, yoffset);
    }
}
void Window::mouse_callback_static(GLFWwindow* window, double xpos, double ypos) {
    Window* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self && self->m_window_ptr == window) {
        self->m_cursor_x = xpos;
        self->m_cursor_y = ypos;
        if (self->m_mouse_callback) self->m_mouse_callback(xpos, ypos);
    }
}

void Window::key_callback_static(GLFWwindow* window, int key, int scancode, int action, int mods) {
    Window* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self && self->m_window_ptr == window && self->m_key_callback) {
        self->m_key_callback(key, action, mods);
    }
}

void Window::mouse_button_callback_static(GLFWwindow* window, int button, int action, int) {
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self && self->m_window_ptr == window && self->m_mouse_button_callback)
        self->m_mouse_button_callback(button, action);
}

void Window::focus_callback_static(GLFWwindow* window, int focused) {
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self && self->m_window_ptr == window && self->m_focus_callback)
        self->m_focus_callback(focused == GLFW_TRUE);
}

void Window::char_callback_static(GLFWwindow* window, unsigned int codepoint) {
    Window* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self && self->m_window_ptr == window && self->m_char_callback) {
        self->m_char_callback(codepoint);
    }
}

void Window::framebuffer_size_callback_static(GLFWwindow* window, int width, int height) {
    Window* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self && self->m_window_ptr == window) {
        self->update_framebuffer_size(width, height);
    }
}

void Window::update_framebuffer_size(int width, int height) {
    m_width = width;
    m_height = height;
    m_viewport_pending = true;
}

void Window::apply_pending_viewport() {
    if (!m_viewport_pending) return;
    m_viewport_pending = false;
    if (!is_vulkan()) glViewport(0, 0, m_width, m_height);
}
