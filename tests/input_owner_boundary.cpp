#include "input/Input_Manager.h"
#include "rendering/vulkan/core/VulkanGraphicsWorldExecutor.h"
#include "core/game/Simulation_Worker.h"
#include <chrono>
#include <array>
#include <atomic>
#include <thread>
#include <iostream>
struct GLFWwindow {};
std::array<int,GLFW_KEY_LAST+1> keys{};
std::array<int,GLFW_MOUSE_BUTTON_LAST+1> mouse{};
int key_queries=0;
extern "C" int glfwGetKey(GLFWwindow*,int k){++key_queries;return keys.at(k);}
extern "C" int glfwGetMouseButton(GLFWwindow*,int k){return mouse.at(k);}
extern "C" void glfwGetCursorPos(GLFWwindow*,double* x,double* y){*x=*y=0;}
int passed=0,total=0;
void check(const char* label,bool b){++total;passed+=b;std::cout<<(b?"PASS ":"FAIL ")<<label<<'\n';}
bool tick_pressed(const Input_Manager& i,int b){
#ifdef OPTICRAFT_INPUT_OWNER_BOUNDARY
 return i.tick_mouse_button_pressed(b);
#else
 return i.is_mouse_button_pressed(b);
#endif
}
bool tick_held(const Input_Manager& i,int b){
#ifdef OPTICRAFT_INPUT_OWNER_BOUNDARY
 return i.tick_mouse_button_held(b);
#else
 return i.is_mouse_button_held(b);
#endif
}
void frame(Input_Manager& i,bool left,bool jump,bool enabled=true){mouse[0]=left;keys[GLFW_KEY_SPACE]=jump;i.update();(void)i.latch_tick_input(enabled);}
template<class Input> void key_event(Input& i,int key,int action){
 if constexpr(requires {i.record_key_event(key,action);}) i.record_key_event(key,action);
}
template<class Input> void mouse_event(Input& i,int button,int action){
 if constexpr(requires {i.record_mouse_button_event(button,action);}) i.record_mouse_button_event(button,action);
}
template<class Input> void cancel_edges(Input& i){
 if constexpr(requires {i.discard_pending_edges();}) i.discard_pending_edges();
}
template<class Input> void refresh_levels(Input& i,bool enabled){
 if constexpr(requires {i.refresh_tick_levels(enabled);}) i.refresh_tick_levels(enabled);
}
template<class Input> bool pending_press(const Input& i,int key){
 if constexpr(requires {i.pending_key_press(key);}) return i.pending_key_press(key);
 return false;
}
template<class Box> bool post_levels(Box& box,typename Box::Ticket t,const typename Box::Move& move){
 if constexpr(requires {box.publish_levels(t,move,std::array<bool,Box::k_mouse_buttons>{});})
   return box.publish_levels(t,move,std::array<bool,Box::k_mouse_buttons>{})==Box::Post_Result::Accepted;
 return false;
}
int main(){
 GLFWwindow window;Input_Manager i(&window);
 frame(i,false,false);frame(i,true,false);frame(i,false,false);i.begin_tick_input();
 check("tick retains deferred click",tick_pressed(i,0)&&tick_held(i,0));
 check("frontend cannot observe deferred click",!i.is_mouse_button_pressed(0)&&!i.is_mouse_button_held(0));
 frame(i,true,false);frame(i,false,false);
 check("tick stays unchanged during frontend polling",tick_pressed(i,0)&&tick_held(i,0));
 (void)i.latch_tick_input(false);
 check("frontend cancellation does not modify in-flight tick",tick_pressed(i,0)&&tick_held(i,0));
 i.begin_tick_input();check("next tick has cancelled edges",!tick_pressed(i,0)&&!tick_held(i,0));
 frame(i,false,true);frame(i,false,false);i.begin_tick_input();
 check("short jump pulse reaches tick",i.get_tick_movement_input().jump);
 i.begin_tick_input();check("jump pulse consumed once",!i.get_tick_movement_input().jump);
 frame(i,false,true);i.begin_tick_input();check("held jump first tick",i.get_tick_movement_input().jump);
 i.begin_tick_input();check("held jump next tick",i.get_tick_movement_input().jump);
 frame(i,false,false);i.begin_tick_input();check("released jump stops",!i.get_tick_movement_input().jump);
 frame(i,false,true);frame(i,false,false);(void)i.latch_tick_input(false);i.begin_tick_input();
 check("cancelled jump never replays",!i.get_tick_movement_input().jump);
 check("invalid mouse indices rejected",!tick_pressed(i,-1)&&!tick_held(i,8));
 i.reset_tick_input();i.begin_tick_input();check("quiescent reset clears sample",!tick_pressed(i,0)&&!i.get_tick_movement_input().jump);
#ifdef OPTICRAFT_INPUT_OWNER_BOUNDARY
 // Real producer and consumer. Only producer touches mocked GLFW state.
 std::atomic<bool> ready=false,done=false;std::atomic<int> seen=0, errors=0;
 std::thread consumer([&]{ready=true;for(int tail=0;!done.load()||tail<100000;tail+=done.load()?1:0){i.begin_tick_input();if(tick_pressed(i,0)){if(!tick_held(i,0))++errors;++seen;}if(done.load()&&seen.load()>=2000)break;std::this_thread::yield();}});
 while(!ready.load())std::this_thread::yield();
 for(int n=0;n<2000;++n){frame(i,true,false);if(!i.is_mouse_button_pressed(0)||!i.is_mouse_button_held(0))++errors;frame(i,false,false);if(i.is_mouse_button_pressed(0)||i.is_mouse_button_held(0))++errors;}
 done=true;consumer.join();check("2000 concurrent clicks delivered with independent frontend",seen==2000&&errors==0);
#endif
 // Both press and release were delivered by one event pump: polling sees only release.
 keys.fill(0);mouse.fill(0);i.rebind_window(&window);i.update();
 key_event(i,GLFW_KEY_Q,GLFW_PRESS);key_event(i,GLFW_KEY_Q,GLFW_RELEASE);
 key_event(i,GLFW_KEY_SPACE,GLFW_PRESS);key_event(i,GLFW_KEY_SPACE,GLFW_RELEASE);
 mouse_event(i,0,GLFW_PRESS);mouse_event(i,0,GLFW_RELEASE);
 key_queries=0;i.update();
 check("short Q press and release survive same pump",i.is_key_pressed(GLFW_KEY_Q)&&i.is_key_released(GLFW_KEY_Q)&&!i.is_key_held(GLFW_KEY_Q));
 check("short click survives same pump",i.is_mouse_button_pressed(0)&&!i.is_mouse_button_held(0));
 check("key polling skips undefined token gaps",key_queries<GLFW_KEY_LAST-GLFW_KEY_SPACE+1);
 std::cout<<"KEY_QUERIES "<<key_queries<<'\n';
 (void)i.latch_tick_input(true);i.begin_tick_input();
 check("same-pump edges reach simulation",i.tick_drop_request()==1&&tick_pressed(i,0)&&i.get_tick_movement_input().jump);
 i.update();(void)i.latch_tick_input(true);i.begin_tick_input();
 check("same-pump edges consumed only once",!i.is_key_pressed(GLFW_KEY_Q)&&!tick_pressed(i,0)&&!i.get_tick_movement_input().jump&&i.tick_drop_request()==0);
 key_event(i,GLFW_KEY_Q,GLFW_PRESS);mouse_event(i,0,GLFW_PRESS);cancel_edges(i);i.update();
 check("focus cancellation drops pending edges",!i.is_key_pressed(GLFW_KEY_Q)&&!i.is_mouse_button_pressed(0));
 key_event(i,GLFW_KEY_Q,GLFW_PRESS);mouse_event(i,0,GLFW_PRESS);i.rebind_window(&window);i.update();
 check("rebind drops pending edges",!i.is_key_pressed(GLFW_KEY_Q)&&!i.is_mouse_button_pressed(0));
 key_event(i,-1,GLFW_PRESS);key_event(i,9999,GLFW_PRESS);mouse_event(i,-1,GLFW_PRESS);mouse_event(i,9999,GLFW_PRESS);i.update();
 check("unknown event tokens rejected",!i.is_key_pressed(-1)&&!i.is_key_pressed(9999)&&!i.is_mouse_button_pressed(-1)&&!i.is_mouse_button_pressed(9999));
 // Same input manager and submission rendezvous as production. No driver
 // dependency: the graphics job deliberately holds the borrowed backend.
 keys.fill(0);mouse.fill(0);i.rebind_window(&window);
 keys[GLFW_KEY_W]=1;frame(i,true,true);i.begin_tick_input();
 check("initial held movement/button/jump admitted",i.get_tick_movement_input().forward==1&&tick_held(i,0)&&i.get_tick_movement_input().jump);
 keys[GLFW_KEY_W]=0;keys[GLFW_KEY_A]=1;keys[GLFW_KEY_SPACE]=0;mouse[0]=0;
 refresh_levels(i,true);i.begin_tick_input();
 check("movement changes before next graphics frame",i.get_tick_movement_input().forward==0&&i.get_tick_movement_input().strafe==-1);
 check("held click and jump release before next frame",!tick_held(i,0)&&!i.get_tick_movement_input().jump);
 keys[GLFW_KEY_SPACE]=1;mouse[0]=1;
 key_event(i,GLFW_KEY_SPACE,GLFW_PRESS);mouse_event(i,0,GLFW_PRESS);
 key_event(i,GLFW_KEY_Q,GLFW_PRESS);key_event(i,GLFW_KEY_Q,GLFW_RELEASE);
 refresh_levels(i,true);i.begin_tick_input();
 check("fresh click and jump not admitted by heartbeat",!tick_pressed(i,0)&&!tick_held(i,0)&&!i.get_tick_movement_input().jump&&i.tick_drop_request()==0);
 check("pending Q survives heartbeat for ordinary routing",pending_press(i,GLFW_KEY_Q));
 i.update();(void)i.latch_tick_input(true);i.begin_tick_input();
 check("normal frame admits deferred edges exactly once",tick_pressed(i,0)&&i.tick_drop_request()==1&&i.get_tick_movement_input().jump);
 refresh_levels(i,true);i.begin_tick_input();
 check("heartbeat does not duplicate discrete events",!tick_pressed(i,0)&&i.tick_drop_request()==0);
 refresh_levels(i,false);i.begin_tick_input();
 check("modal/focus gate suppresses continuous input",i.get_tick_movement_input().strafe==0&&!tick_held(i,0)&&!i.get_tick_movement_input().jump);
 (void)i.latch_tick_input(false);refresh_levels(i,true);i.begin_tick_input();
 check("heartbeat cannot reopen disabled gameplay",i.get_tick_movement_input().strafe==0&&!tick_held(i,0));
 keys.fill(0);mouse.fill(0);i.rebind_window(&window);frame(i,false,false);
 using Clock=std::chrono::steady_clock;
 OptiCraft::Vulkan::VulkanFrameSubmissionWorker worker;
 int pumps=0;bool moved=false,released=false;
 const auto start=Clock::now();double first_move_ms=-1,release_ms=-1;
 worker.execute([]{std::this_thread::sleep_for(std::chrono::milliseconds(150));},[&]{
   ++pumps;
   if(pumps==1)keys[GLFW_KEY_W]=1;
   if(pumps==4)keys[GLFW_KEY_W]=0;
   refresh_levels(i,true);i.begin_tick_input();
   const auto ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
   if(i.get_tick_movement_input().forward==1&&!moved){moved=true;first_move_ms=ms;}
   if(moved&&i.get_tick_movement_input().forward==0&&!released){released=true;release_ms=ms;}
 });
 const auto elapsed_ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
 check("worker wait delivers movement and release before graphics returns",moved&&released&&first_move_ms<release_ms&&release_ms<elapsed_ms);
 std::cout<<"WAIT_INPUT_MS "<<first_move_ms<<" "<<release_ms<<" "<<elapsed_ms<<" pumps="<<pumps<<'\n';
 // True independent simulation consumer during a borrowed Vulkan operation.
 keys.fill(0);mouse.fill(0);i.rebind_window(&window);frame(i,false,false);
 std::atomic<bool> sim_moved=false,sim_released=false;
 std::atomic<int> samples=0;
 Simulation_Worker sim(std::chrono::milliseconds(2));
 sim.start([&](Gameplay_Step_Request){
   i.begin_tick_input();++samples;
   const auto m=i.get_tick_movement_input();
   if(m.forward==1)sim_moved=true;
   if(sim_moved.load()&&m.forward==0)sim_released=true;
   return true;
 });
 Gameplay_Step_Request request;request.active=request.player_actions=true;
 sim.resume(request);
 pumps=0;bool sent_release=false;
 worker.execute([]{std::this_thread::sleep_for(std::chrono::milliseconds(150));},[&]{
   ++pumps;
   if(pumps==1)keys[GLFW_KEY_W]=1;
   if(sim_moved.load()&&!sent_release){keys[GLFW_KEY_W]=0;sent_release=true;}
   refresh_levels(i,true);
 });
 const bool observed_while_busy=sim_moved.load()&&sim_released.load();
 sim.stop_and_drain([]{});
 check("independent simulation consumes movement and release during graphics borrow",observed_while_busy&&samples.load()>2);
 // Preserve the original action look and queued edge ordering. Reset invalidates
 // a captured ticket even if the heartbeat races the reset.
 Simulation_Input_Inbox mailbox;
 auto ticket=mailbox.ticket();Simulation_Input_Inbox::Sample edge;
 edge.look.yaw=23;edge.pressed[0]=true;edge.drop_request=2;
 (void)mailbox.publish(ticket,edge);
 Simulation_Input_Inbox::Move motion;motion.forward=-1;
 const bool accepted=post_levels(mailbox,ticket,motion);
 auto snapshot=mailbox.take_tick();
 check("heartbeat preserves original edge and look",accepted&&snapshot.move.forward==-1&&snapshot.pressed[0]&&snapshot.drop_request==2&&snapshot.action_look.yaw==23&&snapshot.look.yaw==23);
 mailbox.reset_world();
 check("stale heartbeat cannot restore old world input",!post_levels(mailbox,ticket,motion)&&mailbox.take_tick().move.forward==0);
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
