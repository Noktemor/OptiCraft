#ifdef NDEBUG
#undef NDEBUG
#endif
#include "mobs/village/Snow_Refuge_Residents.h"
#include "mobs/village/Villager_Curse.h"
#include <cassert>
#include <iostream>
#include <sstream>
#include <string>

namespace R=Snow_Refuge_Residents;

static std::string save(const R::Ledger& ledger){
    std::ostringstream out;ledger.write(out);return out.str();
}
static R::Ledger reopen(std::string state){
    R::Ledger ledger;
    std::istringstream in(state);
    std::string line;
    while(std::getline(in,line)){
        std::istringstream row(line);
        char marker=0;
        if(row>>marker;marker=='S')ledger.read_row(row);
    }
    return ledger;
}
int main(){
    auto ledger=reopen("VILLAGE_1 21\nR old resident\nG old golem\n");
    const R::Key first{51,76,-300},second{-3,74,99};
    assert(ledger.available(first)&&save(ledger).empty());
    assert(ledger.remember(first)&&!ledger.remember(first));
    Villager_Curse::State cure;
    assert(Villager_Curse::turn(cure)&&Villager_Curse::start(cure,true));
    assert(Villager_Curse::step(cure,Villager_Curse::cure_seconds));
    auto cured=reopen("VILLAGE_1 22\nR cured resident\n"+save(ledger));
    assert(!cured.available(first)&&cured.available(second));
    // Removal of an actor never removes the published one-time marker claim.
    auto dead=reopen("VILLAGE_1 22\n"+save(cured));
    assert(!dead.available(first)&&dead.remember(second));
    assert(save(dead)=="S -3 74 99\nS 51 76 -300\n");
    for(std::string bad:{"S 4 65","S 4 65 5 extra","S 99999999999 65 5","S 4 2000 5","S 10000001 65 5",
                         "S 4 65 5.5","S 4 -1000001 5","S NaN 65 5"}){
        assert(save(reopen(bad+"\n"))=="");
        assert(!reopen(bad+"\nS 51 76 -300\n").available(first));
    }
    R::Ledger full;
    for(int i=0;i<int(R::capacity);++i)assert(full.remember({i,80,4}));
    assert(!full.available({50,80,5})&&!full.remember({50,80,5}));
    auto bounded=reopen(save(full)+"S 50 80 5\n");
    assert(!bounded.available({50,80,5})&&save(bounded)==save(full));
    bounded.clear();
    assert(bounded.available(first)&&save(bounded).empty());
    std::cout<<"Refuge marker ledger: legacy, stable recovery/death, strict bounded inputs pass\n";
}
