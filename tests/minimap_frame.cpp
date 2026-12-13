#include "core/game/Game_Frame_Exchange.h"
#include <atomic>
#include <iostream>
#include <thread>
#include <type_traits>
struct MinimapTestAccess {
    static void fill(Minimap& m,uint32_t color) {
        Minimap::Tile t; t.ready=true;t.pixels.fill(color);t.accurate_pixels.fill(color+1);t.heights.fill(64);t.light.fill(7);
        for(int x=-4;x<=4;++x)for(int z=-4;z<=4;++z)m.surface_[{x,z}]=t;
    }
    static void marker(Minimap& m,Minimap::Marker a){m.waypoints_.push_back(std::move(a));}
};
int main(){int n=0,p=0;auto check=[&](const char* label,bool ok){++n;p+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
    Minimap m;const glm::vec3 pos(0,64,0),front(0,0,-1);std::vector<Minimap::Marker> entities{{{4,64,4},0xff0000,"Mob",Minimap::Kind::Hostile}};
    MinimapTestAccess::fill(m,0x123456);MinimapTestAccess::marker(m,{{8,64,0},0xffffff,"Home"});
    auto f=m.capture_presentation(pos,front,entities,true,true);auto old=m.view(pos,front,entities);
    check("map pixels match production view",f&&f->map&&f->map->pixels==old.pixels);
    check("radar and waypoint markers match",f->map->markers.size()==2&&f->map->markers[0].name=="Mob"&&f->map->markers[1].name=="Home");
    check("world labels retain owned values",f->labels.size()==1&&f->labels[0].name=="Home");
    check("no panel on normal gameplay",!f->panel);
    m.world_labels=false;check("labels disabled",m.capture_presentation(pos,front,entities,true,true)->labels.empty());
    m.fair_play=true;check("fair play hides radar",m.capture_presentation(pos,front,entities,true,true)->map->markers.size()==1);
    check("required item blocks map",!m.capture_presentation(pos,front,entities,false,true));
    check("hidden gameplay skips composition",!m.capture_presentation(pos,front,entities,true,false));
    m.enabled=false;check("disabled minimap skips allocation",!m.capture_presentation(pos,front,entities,true,true));
    m.panel=Minimap::Panel::Waypoints;m.selection=3;auto panel=m.capture_presentation(pos,front,entities,false,false);
    check("waypoint panel survives disabled map",panel&&panel->panel&&!panel->map&&panel->panel->selection==3&&panel->panel->title=="WAYPOINTS - All"&&panel->panel->lines[0]=="[+] Home / Default / global / 8m");
    m.panel=Minimap::Panel::Settings;auto settings=m.capture_presentation(pos,front,entities,false,false);
    check("settings panel matches prior text",settings->panel->settings&&settings->panel->lines==m.settings_lines());
    m.reset();check("retained values survive reset",f->map->markers[1].name=="Home"&&panel->panel->lines[0].find("Home")!=std::string::npos);
    Game_Frame_Exchange exchange;std::atomic<bool> stop=false,failed=false;std::atomic<int> ready=0,reads=0;std::vector<std::thread> readers;
    for(int j=0;j<4;++j)readers.emplace_back([&]{++ready;while(!stop.load()){auto s=exchange.acquire();if(!s)continue;auto& v=*s->minimap;if(!v.panel||v.panel->selection!=int(s->simulation_tick)||v.panel->title!="WAYPOINTS - "+std::to_string(s->simulation_tick))failed=true;++reads;}});
    while(ready!=4)std::this_thread::yield();for(unsigned i=1;i<=20000;++i){Game_Frame_View frame;frame.simulation_tick=i;m.panel=Minimap::Panel::Waypoints;m.selection=i;m.active_group=std::to_string(i);frame.minimap=m.capture_presentation(pos,front,entities,false,false);exchange.publish(std::move(frame));}stop=true;for(auto& t:readers)t.join();
    check("20000 publications / four readers",!failed&&reads>0);auto retained=exchange.acquire();exchange.invalidate();check("retained presentation after exchange invalidation",!exchange.acquire()&&retained->minimap->panel->selection==20000);
    std::cout<<"RESULT "<<p<<'/'<<n<<'\n';return p!=n;
}
