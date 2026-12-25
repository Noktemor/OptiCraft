#include "core/game/Weather_Cycle.h"
#include "core/game/Weather_State.h"
#include "world/storage/World_File.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
using namespace Weather_Save;
static void ck(bool v,const char*m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&std::filesystem::create_directory(argv[1]),"fresh");
    Weather_Cycle a;a.bind_world(31337);a.set_thunder();
    const auto initial=a.snapshot();ck(initial.kind==2&&initial.directed&&initial.remaining==1200,"active command storm");
    int strikes=0;
    for(int n=0;n<10000;++n){const auto event=a.update(.05f,false);strikes+=bool(event);ck(a.thundering()&&a.get_weather()==Weather::Rain,"frozen active storm");}
    const auto frozen=a.snapshot();
    ck(strikes>10&&frozen.remaining==initial.remaining&&frozen.seconds==initial.seconds,"lightning alive, timers frozen");
    ck(decode(encode(frozen))==frozen,"snapshot exact");
    World_File f(std::filesystem::path(argv[1])/"world.json");World_Settings s;s.seed=31337;s.weather_state=frozen;s.game_rules.set(World_Game_Rules::Rule::Weather,false);
    ck(f.save(s),"actual world weather save");World_Settings r;ck(f.load(r)&&r.weather_state==frozen&&!r.game_rules.enabled(World_Game_Rules::Rule::Weather),"actual exact weather reload");
    Weather_Cycle b;b.bind_world(s.seed);a.bind_world(s.seed);ck(b.restore(frozen)&&a.restore(frozen),"restore exact state");
    for(int n=0;n<2000;++n){
        const auto x=a.update(.05f,false),y=b.update(.05f,false);
        ck(bool(x)==bool(y)&&(!x||(x->sequence==y->sequence&&x->shape_seed==y->shape_seed&&x->directed==y->directed)),"deterministic resumed lightning sequence");
    }
    for(int n=0;n<1200;++n)b.update(.05f,true);
    ck(!b.thundering(),"weather reenabled ends storm");
    b.set_weather(Weather::Cloudy);const auto cloudy=b.snapshot();
    for(int n=0;n<10000;++n)b.update(.05f,false);
    ck(b.snapshot()==cloudy,"cloudy freeze exact");
    b.set_weather(Weather::Clear);ck(b.get_weather()==Weather::Clear&&!b.thundering(),"manual command works under frozen rule");
    ck(!decode("WC1 9 10 0 0 0 0 0")&&!decode("WC1 2 10 0 1 0 0 1")&&!decode("WC1 0 10 0 1 1 0 0")&&!decode("WC1 0 1000 0 0 0 0 0")&&!decode("WC1 0 10 0 0 0 -1 0"),"malformed states rejected");
    std::cout<<"PASS frozen precipitation and "<<strikes<<" continuing lightning requests; exact snapshot/reload, 2000 synchronized ticks and manual override.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
