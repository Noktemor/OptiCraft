#include "core/game/Chat_Presentation_Exchange.h"
#include <atomic>
#include <iostream>
#include <thread>
int main(){
 int n=0,p=0;auto check=[&](const char* label,bool ok){++n;p+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
 Chat_Presentation_Exchange chat;
 check("inactive chat allocates no frame",!chat.capture());
 chat.push("one\n\ntwo\n",true);auto f=chat.capture();check("multiline message split without blanks",f&&f->lines.size()==2&&f->lines[0].text=="one"&&f->lines[1].text=="two");
 check("error and lifetime captured",f&&f->lines[0].is_error&&f->lines[0].time_left==10.f);
 chat.update_frontend(11.f,false,"");check("expired closed chat not shown",!chat.capture());
 chat.update_frontend(0.f,true,"/help");f=chat.capture();check("open chat includes expired history and draft",f&&f->open&&f->input=="/help"&&f->lines.size()==2);
 for(int i=0;i<130;++i)chat.push(std::to_string(i));f=chat.capture();check("open view contains last fourteen lines",f&&f->lines.size()==14&&f->lines.front().text=="116"&&f->lines.back().text=="129");
 chat.update_frontend(0.f,false,"ignored");f=chat.capture();check("closed view contains last eight lines and no draft",f&&!f->open&&f->input.empty()&&f->lines.size()==8&&f->lines.front().text=="122");
 auto old=*f;chat.clear_log();check("clear does not mutate held frame",!chat.capture()&&old.lines.back().text=="129");
 chat.update_frontend(0.f,true,"draft");chat.clear_log();f=chat.capture();check("log reset preserves active editor",f&&f->open&&f->input=="draft"&&f->lines.empty());chat.reset();check("world reset closes editor and clears log",!chat.capture());
 std::atomic<bool> finish=false,good=true;std::thread editor([&]{for(int i=0;i<10000;++i){chat.update_frontend(0.f,true,std::string(48,'A'));chat.update_frontend(0.f,false,"");}finish=true;});std::thread writer([&]{for(int i=0;i<20000;++i)chat.push("message",i%2==0);});
 int reads=0;do{auto x=chat.capture();++reads;if(x){if(x->open?x->input!=std::string(48,'A'):!x->input.empty())good=false;if(x->lines.size()>(x->open?14:8))good=false;for(const auto& l:x->lines)if(l.text!="message"||l.time_left!=10.f)good=false;}}while(!finish);editor.join();writer.join();check("concurrent draft and message publication coherent",good&&reads>0);
 f=chat.capture();check("final published draft closed and log present",f&&!f->open&&f->input.empty()&&f->lines.size()==8);
 std::cout<<"RESULT "<<p<<'/'<<n<<'\n';return p!=n;
}
