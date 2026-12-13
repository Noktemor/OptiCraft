#include "core/game/Gameplay_Step_Dispatch.h"
#include "core/game/Simulation_Worker.h"
#include "core/game/Tick.h"
#include "input/Simulation_Input_Inbox.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <string>
using namespace std::chrono_literals;
int main(){
 int pass=0,total=0;
 auto ck=[&](bool ok,const char* name){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
 bool panel=false,open=false,ui_open=false,ui_close=false;std::string order;
 auto step=[&](bool active,bool actions){order.clear();return dispatch_gameplay_step(active,actions,[&]{return panel;},[&]{order+='G';if(open)panel=true;return open;},[&]{order+='C';},[&]{order+='U';if(ui_open)panel=true;if(ui_close)panel=false;});};
 ck(step(true,true)&&order=="GU","normal order gameplay then UI");
 ck(!step(false,true)&&order=="CU","paused UI still serviced");
 ck(!step(true,false)&&order=="CU","chat/input gate cancels gameplay");
 panel=true;ui_close=true;ck(!step(true,true)&&!panel&&order=="CU","closing old panel cannot replay world input");
 ui_close=false;ck(step(true,true)&&order=="GU","next sample re-enables gameplay");
 open=true;ck(!step(true,true)&&panel&&order=="GU","gameplay panel opening blocks same-step input");
 panel=false;ui_close=true;ck(!step(true,true)&&!panel,"open and close in one step still consumes input");
 open=false;ui_close=false;ui_open=true;ck(!step(true,true)&&panel,"UI opening blocks same-step input");
 Simulation_Input_Inbox inbox;Simulation_Input_Inbox::Sample sample;sample.move.jump=true;sample.move.forward=1;sample.pressed[0]=sample.held[0]=true;sample.drop_request=2;sample.look.yaw=44;
 auto ticket=inbox.ticket();ck(inbox.publish(ticket,sample)==Simulation_Input_Inbox::Post_Result::Accepted,"queued initial input");
 auto first=inbox.take_tick();ck(first.pressed[0]&&first.move.jump&&first.drop_request==2,"active tick acquired before cancellation");
 (void)inbox.publish(ticket,sample);Simulation_Input_Inbox::Look_Basis neutral;neutral.yaw=77;inbox.cancel_pending(neutral);
 auto next=inbox.take_tick();ck(!next.pressed[0]&&!next.held[0]&&!next.move.jump&&next.move.forward==0&&next.drop_request==0,"owner clears pending levels and edges");
 ck(next.look.yaw==77&&next.action_look.yaw==77,"owner retains current look");
 ck(first.pressed[0]&&first.move.jump&&first.drop_request==2,"previous tick unchanged");
 ck(inbox.publish(ticket,sample)==Simulation_Input_Inbox::Post_Result::Stale_World,"stale producer ticket rejected");
 ck(inbox.publish(inbox.ticket(),sample)==Simulation_Input_Inbox::Post_Result::Accepted&&inbox.take_tick().pressed[0],"new input accepted after cancellation");
 // Real worker and real Tick_Scheduler, production dispatch; no GLFW or Game.
 Simulation_Worker worker;Tick_Scheduler tick;std::atomic<int> ticks=0,ui=0,wrong=0;auto main=std::this_thread::get_id();
 tick.add("physics",Tick_Phase::Physics,0,[&](float){++ticks;if(std::this_thread::get_id()==main)++wrong;});
 worker.start([&](Gameplay_Step_Request req){
   dispatch_gameplay_step(req.active,req.player_actions,[]{return false;},[]{return false;},[]{},[&]{++ui;});
   if(req.active)tick.run_frame(req.elapsed);else tick.pause();return true;
 });
 Gameplay_Step_Request request{};request.active=true;request.player_actions=true;
 ck(worker.resume(request),"worker resumes into active gameplay");
 auto start=std::chrono::steady_clock::now();std::this_thread::sleep_for(1250ms);auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
 ck(ticks>=20&&ticks<=30&&wrong==0,"real scheduler progresses on worker during stalled frontend");
 std::cout<<"STALL_TICKS "<<ticks.load()<<" SECONDS "<<elapsed<<"\n";
 request.active=false;request.player_actions=false;ck(worker.submit(request),"submit pause to active worker");
 std::this_thread::sleep_for(120ms);auto paused=ticks.load(),before=ui.load();std::this_thread::sleep_for(300ms);
 ck(ticks==paused&&ui>before,"pause stops ticks but continues UI maintenance");
 ck(worker.park_and_drain([]{}),"park worker before exclusive world lifecycle");
 auto park_ui=ui.load();std::this_thread::sleep_for(100ms);ck(ui==park_ui,"parked worker does not access world");
 request.active=true;request.player_actions=true;ck(worker.resume(request),"resume after lifecycle");
 std::this_thread::sleep_for(200ms);ck(ticks>paused&&ticks-paused<=6,"resumed worker does not accumulate parked wall time");
 ck(worker.stop_and_drain([]{}),"stop and join worker");
 std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;
}
