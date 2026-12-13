// OptiCraft 0.14.0: identical before/after tests, compiled against either tree.
#include "input/Input_Manager.h"
#include "core/game/Tick.h"
#include <array>
#include <atomic>
#include <cmath>
#include <iostream>
#include <thread>
#include <vector>
struct GLFWwindow {};
namespace {
std::array<int,GLFW_KEY_LAST+1> keys{};
std::array<int,GLFW_MOUSE_BUTTON_LAST+1> buttons{};
int successes=0, checks=0;
void check(const char* name,bool okay) {
    ++checks; successes+=okay;
    std::cout << (okay?"PASS ":"FAIL ") << name << '\n';
}
void frame(Input_Manager& im, bool click=false,bool move=false) {
    buttons[0]=click;
    keys[GLFW_KEY_W]=move;
    im.update();
}
}
extern "C" int glfwGetKey(GLFWwindow*,int key) { return keys.at(key); }
extern "C" int glfwGetMouseButton(GLFWwindow*,int b) { return buttons.at(b); }
extern "C" void glfwGetCursorPos(GLFWwindow*,double*x,double*y) { *x=0;*y=0; }
int main() {
    GLFWwindow window;
    Input_Manager im(&window);
    frame(im); (void)im.latch_tick_input(true);
    frame(im,true,true); (void)im.latch_tick_input(true);
    frame(im,false,true); (void)im.latch_tick_input(true);
    frame(im,true,true); (void)im.latch_tick_input(true);
    frame(im,false,true); (void)im.latch_tick_input(true);
    im.begin_tick_input();
    check("existing click #1",im.tick_mouse_button_pressed(0));

    im.begin_tick_input();
    check("existing click #2",im.tick_mouse_button_pressed(0));

    im.begin_tick_input();
    check("existing no phantom click #3",!im.tick_mouse_button_pressed(0));
    check("existing latest movement",im.get_tick_movement_input().forward==1.0f);

    (void)im.latch_tick_input(false);
    im.begin_tick_input();
    check("existing pause clears mouse",!im.tick_mouse_button_pressed(0));

#if defined(OPTICRAFT_INPUT_LOOK_BOUNDARY)
    using Inbox=Simulation_Input_Inbox;
    auto make_look=[](float x){
        Inbox::Look_Basis b;
        b.front={x,0.0f,-x};
        b.right={-x,0.0f,x};
        b.up={0.0f,1.0f,0.0f};
        b.yaw=x*10; b.pitch=x*3;
        return b;
    };
    Inbox box;
    const auto token=box.ticket();
    Inbox::Sample sample;
    sample.move.forward=1.0f;
    sample.look=make_look(1);
    sample.pressed[0]=true;
    check("accept first click with look",box.publish(token,sample)==Inbox::Post_Result::Accepted);
    sample.pressed[0]=false; sample.look=make_look(2); sample.move.forward=2.0f;
    check("publish continuous look",box.publish(token,sample)==Inbox::Post_Result::Accepted);
    sample.pressed[0]=true; sample.look=make_look(3);
    check("accept second click with look",box.publish(token,sample)==Inbox::Post_Result::Accepted);
    sample.pressed[0]=false; sample.look=make_look(4); sample.move.forward=4.0f;
    (void)box.publish(token,sample);
    auto a=box.take_tick(); auto b=box.take_tick(); auto c=box.take_tick();
    check("first action retains original look",a.pressed[0]&&a.action_look.front[0]==1.0f);
    check("second action retains its look",b.pressed[0]&&b.action_look.front[0]==3.0f);
    check("both ticks move with newest look",a.look.front[0]==4.0f&&b.look.front[0]==4.0f);
    check("movement remains latest",a.move.forward==4.0f&&b.move.forward==4.0f);
    check("empty tick uses latest action look",!c.pressed[0]&&c.action_look.front[0]==4.0f);
    check("right/up basis copied consistently",a.look.right[0]==-4.0f&&a.look.up[1]==1.0f);
    check("yaw/pitch from event frozen",a.action_look.yaw==10.0f&&b.action_look.pitch==9.0f);
    auto old=box.ticket();
    box.reset_world();
    check("stale world rejected",box.publish(old,sample)==Inbox::Post_Result::Stale_World);
    check("reset restores neutral basis",box.take_tick().look.front==Inbox::Look_Basis{}.front);
    Inbox overflow;
    auto over_token=overflow.ticket();
    sample.pressed[0]=true;
    bool filled=true;
    for(std::size_t i=0;i<Inbox::k_capacity;++i)
        filled &= overflow.publish(over_token,sample)==Inbox::Post_Result::Accepted;
    check("finite look event capacity",filled);
    sample.look=make_look(9);
    check("overflow signalled",overflow.publish(over_token,sample)==Inbox::Post_Result::Queue_Full);
    check("overflow still publishes continuous look",overflow.take_tick().look.front[0]==9.0f);
    Inbox parallel;
    auto parallel_token=parallel.ticket();
    std::atomic<int> accepted{0};
    std::vector<std::thread> threads;
    for(int t=0;t<4;++t) threads.emplace_back([&,t] {
        Inbox::Sample v;
        for(int i=0;i<1000;++i){
            float number=float(10000*t+i);
            v.look.front={number,number,number};
            if(parallel.publish(parallel_token,v)==Inbox::Post_Result::Accepted)++accepted;
        }
    });
    for(auto& t:threads)t.join();
    auto concurrent=parallel.take_tick();
    check("multi-producer look updates accepted",accepted==4000);
    check("no torn look fields",concurrent.look.front[0]==concurrent.look.front[1]&&concurrent.look.front[1]==concurrent.look.front[2]);
    check("level samples do not grow edge queue",parallel.pending_events()==0);

    Input_Manager actual(&window);
    keys.fill(0);buttons.fill(0);
    frame(actual);
    (void)actual.latch_tick_input(true,make_look(1));
    frame(actual,true,true);
    check("real Input_Manager accepts captured camera",actual.latch_tick_input(true,make_look(2)));
    frame(actual,false,true);
    (void)actual.latch_tick_input(true,make_look(3));
    actual.begin_tick_input();
    check("real Input_Manager click look frozen",actual.tick_mouse_button_pressed(0)&&actual.tick_action_look_basis().front[0]==2.0f);
    check("real Input_Manager movement look current",actual.tick_look_basis().front[0]==3.0f);

    (void)actual.latch_tick_input(false,make_look(7));
    actual.begin_tick_input();
    check("paused simulation retains view without action",actual.tick_look_basis().front[0]==7.0f&&!actual.tick_mouse_button_pressed(0));


    Input_Manager catchup(&window);
    keys.fill(0);buttons.fill(0);
    frame(catchup); (void)catchup.latch_tick_input(true,make_look(1));
    frame(catchup,true); (void)catchup.latch_tick_input(true,make_look(2));
    frame(catchup,false); (void)catchup.latch_tick_input(true,make_look(3));
    frame(catchup,true); (void)catchup.latch_tick_input(true,make_look(4));
    frame(catchup,false); (void)catchup.latch_tick_input(true,make_look(5));
    Tick_Scheduler tick;
    std::vector<float> action_look,physics_look;
    tick.add("input",Tick_Phase::Input,0,[&](float){
        catchup.begin_tick_input();
        action_look.push_back(catchup.tick_action_look_basis().front[0]);

    });
    tick.add("physics",Tick_Phase::Physics,0,[&](float){physics_look.push_back(catchup.tick_look_basis().front[0]);});
    check("real Tick executes two catchup ticks",tick.run_frame(Tick::STEP*2)==2);
    check("two catchup clicks preserve individual directions",action_look==std::vector<float>({2,4}));
    check("physics gets latest look for both catchup ticks",physics_look==std::vector<float>({5,5}));
#else
    for(const char* name : {
        "accept first click with look", "publish continuous look", "accept second click with look",
        "first action retains original look", "second action retains its look", "both ticks move with newest look",
        "movement remains latest", "empty tick uses latest action look", "right/up basis copied consistently",
        "yaw/pitch from event frozen", "stale world rejected", "reset restores neutral basis",
        "finite look event capacity", "overflow signalled", "overflow still publishes continuous look",
        "multi-producer look updates accepted", "no torn look fields", "level samples do not grow edge queue",
        "real Input_Manager accepts captured camera", "real Input_Manager click look frozen",
        "real Input_Manager movement look current", "paused simulation retains view without action",
        "real Tick executes two catchup ticks", "two catchup clicks preserve individual directions",
        "physics gets latest look for both catchup ticks"
    }) check(name,false);
#endif
    std::cout<<"RESULT "<<successes<<'/'<<checks<<'\n';
    return successes==checks?0:1;
}
