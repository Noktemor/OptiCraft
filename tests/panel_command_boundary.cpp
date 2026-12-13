#include "input/Simulation_Ui_Action_Inbox.h"
#include <atomic>
#include <iostream>
#include <thread>
#include <type_traits>
using Q=Simulation_Ui_Action_Inbox;using P=Minimap_Panel_Input;
struct Marker{std::string name;};
int main(){int n=0,p=0;auto check=[&](const char* name,bool ok){++n;p+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
static_assert(std::is_trivially_copyable_v<Q::Action>);
P::Display d;d.names={"Alpha","Beta","Дом"};d.rows=3;d.selection=0;
Marker a{"Alpha"},b{"Beta"},c{"Дом"};std::vector<const Marker*> ordered{&a,&b,&c};
P input;input.click=true;input.keys=P::Remove;
check("mouse target follows displayed row",input.capture(d,800,600,400,72)&&input.target==1&&input.target_name.equals("Beta"));
check("same row identity accepted",input.matches(false,0,ordered));
check("reordered row rejected",!input.matches(false,0,std::vector<const Marker*>{&a,&c,&b}));
check("changed initial selection rejected",!input.matches(false,1,ordered));
check("removed row rejected",!input.matches(false,0,std::vector<const Marker*>{&a,&b}));
Marker replacement{"Other"};check("replacement of target name rejected",!input.matches(false,0,std::vector<const Marker*>{&a,&replacement,&c}));
check("other panel type rejected",!input.matches(true,0,ordered));
input={};input.keys=P::Up|P::Rename;check("keyboard wrap and exact UTF-8 target",input.capture(d,800,600,0,0)&&input.target==2&&input.target_name.equals("Дом"));
check("UTF-8 matches actual row",input.matches(false,0,ordered));
P::Name name;check("40 byte exact name",name.assign(std::string(40,'x'))&&name.equals(std::string(40,'x'))&&!name.equals(std::string(39,'x')));
check("oversize name rejected",!name.assign(std::string(41,'x')));
P::Display big;big.settings=true;big.rows=34;big.selection=22;
input={};input.click=true;input.scroll=1;check("scroll click maps actual visible row not hypothetical new scroll",input.capture(big,800,600,400,52)&&input.target==13);
input={};input.click=true;big.selection=0;check("selected settings row activates",input.capture(big,800,600,400,52)&&input.clicked_same&&input.target==0);
check("outside and invalid viewport rejected",big.mouse_row(800,600,0,52)==-1&&big.mouse_row(10,600,5,52)==-1&&big.mouse_row(800,600,400,51)==-1);
input={};input.keys=P::Close;check("close allowed after selection changed",input.capture(d,0,0,0,0)&&input.matches(false,2,ordered));
input={};input.keys=P::Group|P::Remove;check("group change treated as list command",input.capture(d,800,600,0,0)&&input.matches(false,2,ordered));
P::Display empty;input={};input.keys=P::Down;check("empty list no invalid indexing",input.capture(empty,800,600,0,0)&&input.matches(false,0,std::vector<const Marker*>{})&&input.target==0);
Q q;Q::Action act;act.kind=Q::Kind::Container_Close;auto old=q.ticket();check("close request queued",q.post(old,act)==Q::Post_Result::Accepted);
q.reset_session();check("old close discarded and cannot repost",!q.take_one()&&q.post(old,act)==Q::Post_Result::Stale_Session);
Q::Frontend_Effect effect;effect.save_options=true;effect.minimap_options="minimap_zoom=2\n";effect.chat_draft="/waypoint rename \"Дом\" ";q.publish_effect(effect);
auto out=q.take_effect();check("frontend receives owned draft and options once",out&&out->chat_draft==effect.chat_draft&&out->minimap_options==effect.minimap_options&&!q.take_effect());
q.publish_effect(effect);q.reset_session();check("world/session reset clears frontend effect",!q.take_effect());
std::atomic<bool> failed=false;constexpr int iterations=20000;
std::thread producer([&]{for(int i=0;i<iterations;++i){Q::Action next;next.kind=Q::Kind::Minimap_Panel;next.page_direction=i;next.minimap.keys=P::Remove;next.minimap.click=true;next.minimap.capture(d,800,600,400,72);while(q.post(q.ticket(),next)==Q::Post_Result::Queue_Full)std::this_thread::yield();}});
for(int i=0;i<iterations;++i){std::optional<Q::Action> next;while(!(next=q.take_one()))std::this_thread::yield();if(next->page_direction!=i||next->kind!=Q::Kind::Minimap_Panel||!next->minimap.target_name.equals("Beta"))failed=true;}producer.join();check("20000 ordered POD actions between threads",!failed);
std::cout<<"RESULT "<<p<<'/'<<n<<'\n';return p!=n;
}
