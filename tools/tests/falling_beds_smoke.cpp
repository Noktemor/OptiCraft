#include "physics/Falling_Blocks.h"
#include "physics/Tnt_Queue.h"
#include "world/blocks/Bed_Mechanics.h"
#include <array>
#include <cassert>
#include <map>
#include <optional>
#include <iostream>
using P=glm::ivec3;
using Key=std::array<int,3>;
Key k(P p){return {p.x,p.y,p.z};}

int main(){
    using B=Block_Types;
    for(uint8_t dir=0;dir<4;++dir){
        const P foot{30,78,-17};
        const P head=Bed_Mechanics::companion(foot,dir);
        assert(head==foot+Bed_Mechanics::forward(dir));
        assert(Bed_Mechanics::companion(head,static_cast<uint8_t>(dir|8u))==foot);
        assert(Bed_Mechanics::paired(dir,static_cast<uint8_t>(dir|8u)));
        assert(!Bed_Mechanics::paired(dir,dir));
    }
    Falling_Blocks gravity;
    std::map<Key,Falling_Blocks::Cell> cells;
    cells[k({0,0,0})]={B::Stone,0};
    cells[k({0,8,0})]={B::Sand,7};
    cells[k({0,11,0})]={B::Gravel,3};
    cells[k({-1,0,0})]={B::Stone,0};
    cells[k({-1,6,0})]={B::Red_Sand,2};
    cells[k({1,0,0})]={B::Stone,0};
    cells[k({1,9,0})]={B::Echo_Sand,1};
    auto read=[&](P p)->std::optional<Falling_Blocks::Cell>{
        if(p.y<-64||p.y>128)return {};
        const auto it=cells.find(k(p));
        if(it==cells.end())return Falling_Blocks::Cell{};
        return it->second;
    };
    auto move=[&](P from,P to,Falling_Blocks::Cell a,Falling_Blocks::Cell b){
        cells[k(to)]=a;
        cells[k(from)]=b;
        return true;
    };
    gravity.notify({0,8,0});gravity.notify({0,11,0});
    gravity.notify({-1,6,0});gravity.notify({1,9,0});
    for(int tick=0;tick<30;++tick)gravity.tick({0,9,0},read,move);
    assert(cells.at(k({0,1,0})).type==B::Sand);
    assert(cells.at(k({0,2,0})).type==B::Gravel);
    assert(cells.at(k({-1,1,0})).type==B::Red_Sand);
    assert(cells.at(k({1,1,0})).type==B::Echo_Sand);
    assert(cells.at(k({0,1,0})).meta==7);
    assert(Falling_Blocks::replaceable(B::Water));
    assert(!Falling_Blocks::replaceable(B::Stone));

    // A primed TNT charge moves with its fuse and explodes where it lands.
    Tnt_Queue queue;
    P charge{4,5,0};
    assert(queue.arm(charge,0,6));
    assert(!queue.arm(charge,0,6));
    bool exploded=false;
    for(unsigned tick=1;tick<=6;++tick){
        const auto n=queue.step(tick,
            [&](P p){return p==charge?Tnt_Queue::State::Ready:Tnt_Queue::State::Gone;},
            [&](P p){assert(p==P(4,1,0));exploded=true;},
            [&](P p){if(p.y<=1)return p;charge=p-P(0,1,0);return charge;});
        assert(n==(tick==6?1u:0u));
    }
    assert(exploded&&queue.size()==0);
    std::cout<<"Falling blocks, two-cell beds, primed TNT: PASS\n";
}
