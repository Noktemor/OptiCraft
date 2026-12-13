#include "core/game/Game_Frame_Exchange.h"
#include "core/game/Game_Ui_Frame.h"
#include <atomic>
#include <iostream>
#include <thread>
#include <vector>
#include <string_view>
int main(){
    int passed=0,total=0;
    auto check=[&](std::string_view name,bool ok){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
    std::vector<Hud_Chat_Line> log;
    for(int i=0;i<30;++i)log.push_back({std::to_string(i),i%2==0,i%3==0?0.f:0.75f});
    Game_Chat_Frame chat;chat.capture(log,"draft",false);
    check("closed chat owns last eight unexpired lines",chat.lines.size()==8&&chat.lines.front().text=="19"&&chat.lines.back().text=="29");
    check("closed chat does not copy draft",chat.input.empty()&&!chat.open);
    check("error and expiry retained",chat.lines.back().time_left==.75f&&!chat.lines.back().is_error);
    chat.capture(log,"draft",true);
    check("open chat last 14 including expired",chat.lines.size()==14&&chat.lines.front().text=="16"&&chat.lines.back().text=="29");
    check("draft retained",chat.input=="draft"&&chat.open);
    log.clear();check("source destruction leaves snapshot intact",chat.lines.size()==14);
    chat.capture(log,"",false);check("empty chat clears state",chat.lines.empty()&&!chat.open);
    Game_Panel_Frame p;p.kind=Game_Panel_Frame::Kind::Container;p.generation=9;p.anvil_token=12;
    Game_Panel_Display displayed;
    check("unshown panel rejected",!displayed.accepts(false,9,800,600));
    displayed.presented(p,800,600);
    check("shown container accepted",displayed.accepts(false,9,800,600));
    check("stale session rejected",!displayed.accepts(false,10,800,600));
    check("resized window rejected",!displayed.accepts(false,9,801,600));
    check("inventory click cannot target container",!displayed.accepts(true,9,800,600));
    displayed.clear();check("closed panel rejected",!displayed.accepts(false,9,800,600));
    p.kind=Game_Panel_Frame::Kind::Inventory;displayed.presented(p,800,600);
    check("inventory accepted",displayed.accepts(true,9,800,600));
    Game_Frame_Exchange exchange;
    auto publish=[&](std::uint64_t n){
        Game_Frame_View f;f.simulation_tick=n;f.chunks_loaded=n;
        auto ui=std::make_shared<Game_Ui_Frame>();auto& panel=ui->panel.emplace();panel.generation=n;panel.anvil_token=n;
        panel.title=std::to_string(n);panel.slots.emplace_back().name=panel.title;panel.carried.emplace().count=int(n);
        ui->chat.open=true;ui->chat.input=panel.title;ui->debug.emplace().chunks_loaded=n;
        f.ui=std::move(ui);exchange.publish(std::move(f));
    };
    publish(1);auto old=exchange.acquire();publish(2);
    check("old panel title and carried retained",old->ui->panel->title=="1"&&old->ui->panel->carried->count==1);
    check("new snapshot published",exchange.acquire()->ui->panel->title=="2");
    exchange.invalidate();check("world invalidation clears current",!exchange.acquire()&&old->ui->panel->anvil_token==1);
    Game_Frame_View empty;exchange.publish(std::move(empty));check("ordinary HUD can omit UI allocation",!exchange.acquire()->ui);
    std::atomic<bool> done=false,bad=false;std::atomic<unsigned> reads=0;
    std::vector<std::thread> readers;
    for(int i=0;i<4;++i)readers.emplace_back([&]{do{auto f=exchange.acquire();if(f&&f->ui){const auto n=f->simulation_tick;const auto& u=*f->ui;const auto& panel=*u.panel;
        if(panel.generation!=n||panel.anvil_token!=n||panel.title!=u.chat.input||panel.title!=panel.slots[0].name||panel.carried->count!=int(n)||u.debug->chunks_loaded!=n||f->chunks_loaded!=n)bad=true;
        ++reads;}}while(!done.load());});
    for(unsigned n=1;n<=20000;++n)publish(n);done=true;for(auto& t:readers)t.join();
    check("concurrent readers saw coherent UI and world revision",!bad&&reads>0);
    std::cout<<"READS "<<reads<<"\nRESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
