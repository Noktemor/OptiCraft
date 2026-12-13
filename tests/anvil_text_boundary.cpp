#include "input/Anvil_Name_Input.h"
#include <atomic>
#include <iostream>
#include <stdexcept>
#include <thread>
using I=Simulation_Ui_Action_Inbox;using K=I::Kind;
int main(){
 int n=0,pass=0;auto check=[&](const char* label,bool ok){++n;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
 I inbox;Anvil_Name_Input edit;std::string result;int commits=0;bool valid=true;
 auto ticket=inbox.ticket();auto initial=[](){return std::string("Sword");};
 auto commit=[&](const std::string& s){result=s;++commits;};
 auto send=[&](K k,char32_t c=0){I::Action a;a.kind=k;a.codepoint=c;return inbox.post(ticket,a)==I::Post_Result::Accepted;};
 auto drain=[&](){while(auto a=inbox.take_one())edit.apply(*a,inbox.ticket().generation,valid,initial,commit);};
 send(K::Anvil_Character,U'X');drain();check("typing without active editor ignored",!edit.editing(ticket.generation)&&edit.draft().empty());
 send(K::Anvil_Begin);send(K::Anvil_Character,U'Я');drain();check("FIFO begin and Cyrillic character",edit.editing(ticket.generation)&&edit.draft()=="SwordЯ");
 send(K::Anvil_Begin);drain();check("repeat begin preserves draft",edit.draft()=="SwordЯ");
 send(K::Anvil_Backspace);drain();check("UTF8 backspace removes whole character",edit.draft()=="Sword");
 send(K::Anvil_Character,U'😀');drain();check("unsupported codepoint rejected",edit.draft()=="Sword");
 for(int i=0;i<30;++i)send(K::Anvil_Character,U'ё');drain();check("24 codepoint limit not byte limit",Utf8::length(edit.draft())==24&&edit.draft().size()>24);
 send(K::Anvil_Cancel);drain();check("cancel does not commit",!edit.editing(ticket.generation)&&commits==0);
 send(K::Anvil_Begin);send(K::Anvil_Backspace);send(K::Anvil_Commit);send(K::Anvil_Commit);drain();check("commit exactly once",commits==1&&result=="Swor"&&!edit.editing(ticket.generation));
 send(K::Anvil_Begin);drain();send(K::Anvil_Commit);auto pending=inbox.take_one();inbox.reset_session();edit.apply(*pending,inbox.ticket().generation,valid,initial,commit);check("in-flight stale commit rejected",commits==1&&!edit.editing(inbox.ticket().generation));
 check("stale producer ticket rejected",!send(K::Anvil_Begin));ticket=inbox.ticket();send(K::Anvil_Begin);drain();check("new session starts with fresh draft",edit.draft()=="Sword"&&edit.editing(ticket.generation));
 valid=false;send(K::Anvil_Commit);drain();check("invalid target cancels without commit",commits==1&&!edit.editing(ticket.generation));valid=true;
 send(K::Anvil_Begin);drain();send(K::Anvil_Commit);auto a=inbox.take_one();try{edit.apply(*a,ticket.generation,true,initial,[](const std::string&){throw std::runtime_error("injected");});}catch(const std::runtime_error&){}check("failed commit retains draft",edit.editing(ticket.generation)&&edit.draft()=="Sword");edit.cancel();
 bool filled=true;for(size_t i=0;i<I::k_capacity;++i)filled&=send(K::Anvil_Character,U'a');check("bounded queue reports overflow",filled&&!send(K::Anvil_Commit));inbox.reset_session();ticket=inbox.ticket();check("reset empties queued characters",inbox.pending()==0);
 constexpr int rounds=5000;std::atomic<bool> done=false;std::thread producer([&]{for(int i=0;i<rounds;++i){for(auto k:{K::Anvil_Begin,K::Anvil_Character,K::Anvil_Commit})while(!send(k,U'Б'))std::this_thread::yield();}done=true;});int received=0;bool consistent=true;while(!done||inbox.pending()){if(auto x=inbox.take_one())edit.apply(*x,ticket.generation,true,initial,[&](const std::string& s){++received;consistent&=s=="SwordБ";});else std::this_thread::yield();}producer.join();check("15000 concurrent actions preserve FIFO and text",received==rounds&&consistent&&!edit.editing(ticket.generation));
 std::cout<<"RESULT "<<pass<<'/'<<n<<'\n';return pass!=n;
}
