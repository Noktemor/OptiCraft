#include "input/Input_Manager.h"
#include "core/game/Tick.h"
#include <chrono>
#include <array>
#include <atomic>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
#if __has_include("input/Simulation_Input_Inbox.h")
#include "input/Simulation_Input_Inbox.h"
#define HAS_INPUT_INBOX 1
#else
#define HAS_INPUT_INBOX 0
#endif

struct GLFWwindow {};
namespace {
std::array<int,GLFW_KEY_LAST+1> keys{};
std::array<int,GLFW_MOUSE_BUTTON_LAST+1> mouse{};
int passed = 0, total = 0;
void check(const char* label, bool ok) {
  ++total; passed += ok;
  std::cout << (ok?"PASS ":"FAIL ") << label << '\n';
}
void frame(Input_Manager& im, bool mouse_down, bool q_down, bool w_down=true) {
  mouse[0]=mouse_down; keys[GLFW_KEY_Q]=q_down; keys[GLFW_KEY_W]=w_down;
  im.update(); (void)im.latch_tick_input(true);
}
}
extern "C" int glfwGetKey(GLFWwindow*,int key) { return keys.at(key); }
extern "C" int glfwGetMouseButton(GLFWwindow*,int button) { return mouse.at(button); }
extern "C" void glfwGetCursorPos(GLFWwindow*,double* x,double* y){*x=0;*y=0;}

int main() {
  GLFWwindow window;
  Input_Manager im(&window);
  frame(im,false,false);
  frame(im,true,true);
  frame(im,false,false);
  frame(im,true,true);
  frame(im,false,false);
  im.begin_tick_input();
  check("first click preserved before tick",im.tick_mouse_button_pressed(0));
  check("first Q action preserved before tick",im.tick_drop_request()==1);
  check("mouse held during deferred click",im.tick_mouse_button_held(0));

  im.begin_tick_input();
  check("second click survives without intervening tick",im.tick_mouse_button_pressed(0));
  check("second Q action survives without intervening tick",im.tick_drop_request()==1);

  im.begin_tick_input();
  check("no spurious third mouse click",!im.tick_mouse_button_pressed(0));
  check("no spurious third Q action",im.tick_drop_request()==0);

  frame(im,true,false);
  (void)im.latch_tick_input(false);
  im.begin_tick_input();
  check("pause cancels queued clicks",!im.tick_mouse_button_pressed(0));


#if HAS_INPUT_INBOX
  // End-to-end physical-input capture with a stable movement value throughout a tick.
  frame(im,false,false,true);
  im.begin_tick_input();
  auto held=im.get_tick_movement_input();
  frame(im,false,false,false); // producer changes after tick capture
  check("movement snapshot is stable across frontend updates",held.forward==1 && im.get_tick_movement_input().forward==1);

  im.begin_tick_input();
  check("movement updates at next tick boundary",im.get_tick_movement_input().forward==0);


  using Mailbox=Simulation_Input_Inbox;
  Mailbox box;
  const auto token=box.ticket();
  Mailbox::Sample s;
  s.move.forward=1;
  s.pressed[0]=true;
  s.drop_request=1;
  check("mailbox accepts first input",box.publish(token,s)==Mailbox::Post_Result::Accepted);
  s.pressed[0]=false; s.drop_request=0; s.move.forward=-1;
  check("continuous motion updates without queue growth",box.publish(token,s)==Mailbox::Post_Result::Accepted && box.pending_events()==1);
  s.pressed[0]=true;s.drop_request=2;
  (void)box.publish(token,s);
  auto first=box.take_tick(); auto second=box.take_tick();auto third=box.take_tick();
  check("mouse event batches replay one per tick",first.pressed[0]&&second.pressed[0]&&!third.pressed[0]);
  check("drop requests remain ordered",first.drop_request==1 && second.drop_request==2 && third.drop_request==0);
  check("latest movement does not queue behind clicks",first.move.forward==-1 && second.move.forward==-1);
  auto old=box.ticket();
  box.reset_world();
  check("old epoch rejected after world change",box.publish(old,s)==Mailbox::Post_Result::Stale_World);
  check("old world events cleared",box.take_tick().drop_request==0 && box.pending_events()==0);
  const auto new_token=box.ticket();
  check("new epoch accepts events",box.publish(new_token,s)==Mailbox::Post_Result::Accepted);
  box.reset_world();
  check("world reset also clears held buttons",!box.take_tick().held[0]);

  Mailbox bounds;
  const auto bt=bounds.ticket();
  Mailbox::Sample edge;
  edge.pressed[0]=true;
  bool all=true;
  for(std::size_t i=0;i<Mailbox::k_capacity;++i)
    all &= bounds.publish(bt,edge)==Mailbox::Post_Result::Accepted;
  check("finite queue capacity",all && bounds.pending_events()==Mailbox::k_capacity);
  check("overflow is reported explicitly",bounds.publish(bt,edge)==Mailbox::Post_Result::Queue_Full);
  edge.pressed[0]=false; edge.move.forward=0.5f;
  check("continuous input remains current on full queue",bounds.publish(bt,edge)==Mailbox::Post_Result::Accepted && bounds.take_tick().move.forward==0.5f);

  Mailbox parallel;
  const auto pt=parallel.ticket();
  std::atomic<int> accepted{0};
  std::vector<std::thread> threads;
  for(int t=0;t<4;++t) threads.emplace_back([&] {
    Mailbox::Sample live;
    for(int i=0;i<250;++i){live.move.forward=float(i); if(parallel.publish(pt,live)==Mailbox::Post_Result::Accepted)++accepted;}
  });
  for(auto& t:threads)t.join();
  check("concurrent producers publish safely",accepted==1000 && parallel.pending_events()==0);
  check("consumer receives complete latest state",parallel.take_tick().move.forward==249);

  // A blocked frontend must not leave continuous movement or mining latched.
  Mailbox stalled;
  auto st=stalled.ticket();
  Mailbox::Sample held_input;
  held_input.move={1.f,-1.f,true,true,true};
  held_input.held[0]=true;
  held_input.look.yaw=47.f;
  held_input.pressed[1]=true;
  held_input.drop_request=2;
  (void)stalled.publish(st,held_input);
  auto fresh=stalled.take_tick();
  check("fresh movement and held buttons remain active",fresh.move.forward==1.f && fresh.move.jump && fresh.held[0]);
  (void)stalled.publish(st,held_input);
  std::this_thread::sleep_for(std::chrono::milliseconds(1100));
  auto stale=stalled.take_tick();
  check("stalled frontend releases movement and modifiers",stale.move.forward==0 && stale.move.strafe==0 && !stale.move.jump && !stale.move.crouch && !stale.move.sprint);
  check("stalled frontend releases held mining",!stale.held[0]);
  check("previously posted discrete action survives",stale.pressed[1] && stale.held[1] && stale.drop_request==2 && stale.action_look.yaw==47.f);
  check("stale look remains stable without speculative rotation",stale.look.yaw==47.f);
  check("stale discrete action is not repeated",!stalled.take_tick().held[1]);
  held_input.pressed={}; held_input.drop_request=0;
  (void)stalled.publish(st,held_input);
  check("fresh frontend publication restores controls",stalled.take_tick().move.forward==1.f);
  stalled.cancel_pending({});
  check("canceled input cannot be republished with old ticket",stalled.publish(st,held_input)==Mailbox::Post_Result::Stale_World && stalled.take_tick().move.forward==0);

  // Real scheduler and real input manager: catch-up ticks must consume distinct
  // queued edge batches rather than replaying just the final input frame.
  Input_Manager game_input(&window);
  keys.fill(0); mouse.fill(0);
  frame(game_input,false,false);
  frame(game_input,true,true);
  frame(game_input,false,false);
  frame(game_input,true,true);
  frame(game_input,false,false);
  Tick_Scheduler scheduler;
  std::vector<unsigned> drops;
  std::vector<bool> clicks;
  std::vector<float> physics_movement;
  scheduler.add("input",Tick_Phase::Input,-5,[&](float){
    game_input.begin_tick_input();
    clicks.push_back(game_input.tick_mouse_button_pressed(0));
    drops.push_back(game_input.tick_drop_request());

  });
  scheduler.add("physics",Tick_Phase::Physics,0,[&](float){
    physics_movement.push_back(game_input.get_tick_movement_input().forward);
  });
  check("real scheduler executes two catch-up ticks",scheduler.run_frame(2*Tick::STEP)==2);
  check("catch-up ticks consume two distinct clicks",clicks==std::vector<bool>({true,true}));
  check("catch-up ticks consume two distinct drops",drops==std::vector<unsigned>({1,1}));
  check("physics reads tick snapshots",physics_movement==std::vector<float>({1,1}));
  (void)game_input.latch_tick_input(false);
  scheduler.run_frame(Tick::STEP);
  check("paused input does not replay stale edge",!clicks.back() && drops.back()==0);
#else
  for(const char* name : {"movement snapshot is stable across frontend updates", "movement updates at next tick boundary", "mailbox accepts first input", "continuous motion updates without queue growth", "mouse event batches replay one per tick", "drop requests remain ordered", "latest movement does not queue behind clicks", "old epoch rejected after world change", "old world events cleared", "new epoch accepts events", "world reset also clears held buttons", "finite queue capacity", "overflow is reported explicitly", "continuous input remains current on full queue", "concurrent producers publish safely", "consumer receives complete latest state", "real scheduler executes two catch-up ticks", "catch-up ticks consume two distinct clicks", "catch-up ticks consume two distinct drops", "physics reads tick snapshots", "paused input does not replay stale edge"}) check(name,false);
#endif
  // Costs of normal polling/capture (excluding actual game simulation).
  Input_Manager benchmark(&window);
  keys.fill(0); mouse.fill(0);
  constexpr int iterations = 5000;
  const auto bench_start=std::chrono::steady_clock::now();
  for (int i=0;i<iterations;++i) {
    benchmark.update();
    (void)benchmark.latch_tick_input(true);
    benchmark.begin_tick_input();

  }
  const auto elapsed=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-bench_start).count();
  std::cout<<"BENCH capture_and_tick_us="<<elapsed/iterations<<'\n';
  std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
  return passed==total?0:1;
}
