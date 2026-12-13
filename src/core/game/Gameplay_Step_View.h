#ifndef OPTICRAFT_GAMEPLAY_STEP_VIEW_H
#define OPTICRAFT_GAMEPLAY_STEP_VIEW_H

#include "input/Simulation_Input_Inbox.h"
#include <type_traits>

// Frontend captures once, the simulation consumes by value. No Camera, Window,
// GLFW or render-resource lifetime crosses this boundary.
struct Gameplay_Step_View {
    Simulation_Input_Inbox::Look_Basis look{};
    float fov=70.f, near_clip=.1f, far_clip=1000.f;
    int width=0, height=0;
    bool vulkan=false;

    template<class Camera, class Window>
    static Gameplay_Step_View capture(const Camera& camera, const Window& window) {
        Gameplay_Step_View view;
        const auto front=camera.get_front(), right=camera.get_right(), up=camera.get_up();
        view.look.front={front.x,front.y,front.z};
        view.look.right={right.x,right.y,right.z};
        view.look.up={up.x,up.y,up.z};
        view.look.yaw=camera.get_yaw(); view.look.pitch=camera.get_pitch();
        view.fov=camera.get_fov(); view.near_clip=camera.get_near_clip(); view.far_clip=camera.get_far_clip();
        view.width=window.get_width(); view.height=window.get_height(); view.vulkan=window.is_vulkan();
        return view;
    }
};
struct Gameplay_Step_Request {
    Gameplay_Step_View view{};
    double elapsed=0.0; // unclamped elapsed time for the fixed tick scheduler
    float presentation_delta=0.f; // existing clamped animation delta
    bool active=false, player_actions=false;
};
static_assert(std::is_trivially_copyable_v<Gameplay_Step_Request>);
#endif
