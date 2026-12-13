#include "core/game/Dimension_Transition.h"
#include "core/game/Tick.h"
#include "world/storage/World_Checkpoint.h"
#include <chrono>
#include <iostream>
#include <stdexcept>
namespace fs=std::filesystem;
using R=Dimension_Transition::Result;
static bool put(const fs::path& p,std::string_view text){return Atomic_File::replace(p,[&](auto& out){out<<text;});}
static std::string read(const fs::path& p){std::ifstream in(p);return {std::istreambuf_iterator<char>(in),{}};}
int main(){
 int total=0,pass=0;auto ck=[&](bool ok,const char* msg){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';};
 Dimension_Transition queue;
 ck(!queue.pending()&&!queue.take(),"idle queue");
 ck(queue.request("nether",true),"first request accepted");
 ck(!queue.request("end",false),"second request cannot replace first");
 auto q=queue.take();ck(q&&q->name=="nether"&&q->via_portal&&!queue.pending(),"request consumed once");
 ck(queue.request("end",false),"new epoch can request");queue.clear();ck(!queue.take(),"teardown cancels pending request");
 {Tick_Scheduler tick;int input=0,post=0,events=0;struct Event{int n;};tick.events().subscribe<Event>([&](const Event& e){events+=e.n;});
 tick.add("request",Tick_Phase::Input,0,[&](float){++input;if(input==1){queue.request("nether",true);tick.request_frame_stop();}tick.events().emit(Event{1});});
 tick.add("post",Tick_Phase::Post,0,[&](float){++post;});
 ck(tick.run_frame(.20)==1,"yield after current tick, not after catch-up batch");
 ck(input==1&&post==1&&events==1&&!tick.in_tick()&&queue.pending(),"all phases and events complete before reload");
 ck(tick.backlog_ticks()==3,"unexecuted source ticks remain debt on rejection");queue.clear();
 ck(tick.run_frame(0)==3&&input==4&&post==4&&events==4,"rejected transition resumes debt");}
 {Tick_Scheduler tick;int count=0;tick.add("throw",Tick_Phase::Input,0,[&](float){++count;if(count==1){tick.request_frame_stop();throw std::runtime_error("fault");}});try{tick.run_frame(.10);}catch(...){} ck(!tick.in_tick()&&tick.run_frame(.10)==2,"exception clears pending tick stop");}
 {Tick_Scheduler tick;int n=0;tick.request_frame_stop();tick.add("ordinary",Tick_Phase::Input,0,[&](float){++n;});ck(tick.run_frame(.1)==2&&n==2,"idle stop request has no effect");}
 const auto base=fs::temp_directory_path()/("oc-dimension-boundary-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 for(int fault=0;fault<10;++fault){auto root=base/std::to_string(fault);World_Checkpoint tx;bool incomplete=false;int recovered=0;std::optional<Checkpoint_Integrity::Digest> source;
 ck(put(root/"world.json","source-v1")&&put(root/"pets.txt","pet-a,pet-b")&&tx.open(root),"fixture opens");
 const auto result=Dimension_Transition::execute(incomplete,[&]()->R{
 if(fault==0)throw std::bad_alloc();
 if(!put(tx.working()/"world.json","source-v2")||!tx.commit())throw std::runtime_error("source save");source=tx.diagnostic_base();
 if(fault==1)return R::Rejected;
 incomplete=true;
 if(fault==2)throw std::bad_alloc();
 if(!put(tx.working()/"pets.txt","pet-b")||!put(tx.working()/"world.json","destination"))throw std::runtime_error("write");
 if(fault==3||fault==6||fault==7||fault==8)throw std::runtime_error("reload failed");
 incomplete=false;
 if(fault==4)return R::Destination_Unsaved;
 if(!tx.commit())return R::Destination_Unsaved;
 if(fault==9)return R::Destination_Unsaved; // simulate an uncertain result after visible publication
 return R::Completed;
 },[&]{++recovered;tx.close();if(fault==6)return false;if(fault==7)throw std::bad_alloc();if(fault==8)put(root/".world_tx/b/pets.txt","corrupted");return tx.open(root)&&tx.diagnostic_base()==source;});
 const R expected=fault<=1?R::Rejected:fault<=3?R::Restored:(fault==4||fault==9)?R::Destination_Unsaved:fault==5?R::Completed:R::Fatal;
 ck(result==expected,"expected transition outcome");ck(recovered==((fault==2||fault==3||(fault>=6&&fault<=8))?1:0),"rollback only before destination publication");ck(incomplete==(fault>=6&&fault<=8),"fatal remains incomplete");
 if(fault==2||fault==3){ck(read(tx.working()/"world.json")=="source-v2"&&read(tx.working()/"pets.txt")=="pet-a,pet-b","exact source checkpoint and pets restored");ck(tx.diagnostic_base()==source&&fs::exists(root/".world_tx/uncommitted"),"identity verified; abandoned work preserved");}
 if(fault==8)ck(read(tx.working()/"world.json")=="source-v1"&&tx.diagnostic_base()!=source,"older same-world fallback is not exact rollback");
 if(fault==4||fault==9)ck(read(tx.working()/"world.json")=="destination","unconfirmed live destination retained");
 tx.close();World_Checkpoint reopened;ck(reopened.open(root),"published snapshot remains recoverable");
 ck(read(reopened.working()/"world.json")== ((fault==0||fault==8)?"source-v1":(fault==5||fault==9)?"destination":"source-v2"),"published world is coherent");
 ck(read(reopened.working()/"pets.txt")== ((fault==5||fault==9)?"pet-b":"pet-a,pet-b"),"published source pets not lost");
 }
 {bool incomplete=false;auto r=Dimension_Transition::execute(incomplete,[&]{incomplete=true;return R::Rejected;},[]{return true;});ck(r==R::Restored&&!incomplete,"nonexception incomplete return also recovers");}
 fs::remove_all(base);std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;
}
