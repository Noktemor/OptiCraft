#include "world/logic/Cauldron_Rain.h"
#include <algorithm>
#include <cassert>
#include <map>
#include <optional>
#include <vector>

int main(){
    Cauldron_Rain::Index index;
    const glm::ivec3 open{10,420,6}, glass{16,420,6}, lava{-25,420,6}, gone{8,420,9};
    auto key=[](glm::ivec3 p){return std::array<int,3>{p.x,p.y,p.z};};
    std::map<std::array<int,3>,uint8_t> levels{{key(open),0},{key(glass),0},{key(lava),4}};
    for(auto p:{open,glass,lava,gone})index.track(p,true);
    std::vector<uint8_t> seen;
    bool cover=true,ready=true;unsigned roof_checks=0;
    auto read=[&](glm::ivec3 p)->std::optional<uint8_t>{
        const auto i=levels.find(key(p));return i==levels.end()?std::nullopt:std::optional<uint8_t>(i->second);
    };
    auto expose=[&](glm::ivec3 p){++roof_checks;return ready&&!(cover&&p==glass);};
    auto write=[&](glm::ivec3 p,uint8_t level){
        levels.at(key(p))=level;
        index.track(p,true); // same synchronous block change callback
        if(p==open)seen.push_back(level);
    };
    auto run=[&](uint64_t start,uint64_t end,bool rain,bool elected){
        for(uint64_t t=start;t<end;++t){
            const auto before=roof_checks;
            index.tick(t,rain,read,[&]{return elected;},expose,write);
            assert(roof_checks-before<=1);
        }
    };
    run(0,20,false,true);
    run(20,40,true,false);
    assert(roof_checks==0&&seen.empty());
    ready=false;
    run(40,60,true,true);
    assert(roof_checks>0&&seen.empty());
    ready=true;
    run(60,160,true,true);
    assert((seen==std::vector<uint8_t>{1,2,3}));
    assert(levels.at(key(glass))==0&&levels.at(key(lava))==4);
    cover=false;
    run(160,260,true,true);
    assert(levels.at(key(glass))==3);
    levels[key(gone)]=0;
    run(260,290,true,true);
    assert(levels.at(key(gone))==0); // missing cells were pruned
    index.track(gone,true);
    run(290,370,true,true);
    assert(levels.at(key(gone))==3);
    index.clear();
    levels[key(open)]=0;
    run(370,410,true,true);
    assert(levels.at(key(open))==0);
}
