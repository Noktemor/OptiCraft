#include "entities/player/Player.h"
#include "core/game/Difficulty_Rules.h"
#include <iostream>
#include <stdexcept>
namespace D=Difficulty_Rules;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main()try{
    int rows=0;
    for(int difficulty:{D::easy,D::normal,D::hard}){
        for(int hp=1;hp<=20;++hp){
            Player p;p.set_hunger_enabled(true);
            ck(p.restore_vitals({hp,0,0,0,0,0,3.95f}),"seed");
            p.update_hunger(.10f,difficulty);
            const int want=hp>D::starvation_floor(difficulty)?hp-1:hp;
            ck(p.get_health()==want,"first starvation tick");
            for(int n=0;n<21;++n)p.update_hunger(4.f,difficulty);
            ck(p.get_health()==std::min(hp,D::starvation_floor(difficulty)),"long starvation floor");
            ck(p.is_alive()==(p.get_health()>0),"death gate");
            ++rows;
        }
    }
    Player p;p.set_hunger_enabled(true);ck(p.restore_vitals({10,0,0,0,0,0,3.95f}),"switch seed");
    p.update_hunger(.10f,D::easy);ck(p.get_health()==10,"easy floor");
    p.update_hunger(4.f,D::normal);ck(p.get_health()==9,"normal switch");
    ck(p.restore_vitals({1,0,0,0,0,0,3.95f}),"hard seed");
    p.update_hunger(.10f,D::hard);ck(!p.is_alive(),"hard death");
    Player q;q.set_hunger_enabled(true);ck(q.restore_vitals({1,0,0,0,0,0,3.95f}),"peace seed");
    q.update_hunger(1.f,D::peaceful);ck(q.get_health()==2&&q.get_food_level()==2,"peace recovery");
    std::cout<<"PASS "<<rows<<" real player starting-health rows; Easy 10 HP, Normal 1 HP, Hard death; mode transitions, Peaceful recovery.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
