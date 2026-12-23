#include "world/chunks/Orgasm_Window.h"
#include <cassert>
#include <iostream>
#include <set>
using namespace Chunk_Residency;

int main(){
    assert(motion(300*300,-1,0.016f)==Motion::snap);
    assert(motion(1000*1000,1,0.016f)==Motion::smooth);
    assert(motion(3000*3000,1,0.016f)==Motion::reset);
    assert(motion(100,1,1)==Motion::reset);
    static_assert(ArrivalBudget::allow(0,5.0));
    static_assert(ArrivalBudget::allow(23,1.249));
    static_assert(!ArrivalBudget::allow(24,0.0));
    static_assert(!ArrivalBudget::allow(1,1.25));
    for(int r=0;r<=5;++r)for(int dx=-12;dx<=12;++dx)for(int dz=-12;dz<=12;++dz){
        Square old{-10,-9,r}, next{-10+dx,-9+dz,r};
        std::set<std::pair<int,int>> seen;
        next.entering(old,[&](int x,int z){
            assert(next.contains(x,z)&&!old.contains(x,z));
            assert(seen.emplace(x,z).second);
        });
        for(int x=next.x-r;x<=next.x+r;++x)for(int z=next.z-r;z<=next.z+r;++z)
            assert(seen.contains({x,z})==!old.contains(x,z));
    }
    Forecast east(300,0,0),west(-300,0,0),fast(1000,0,0),up(0,300,0),diag(212,0,212),idle;
    assert(east.priority(4,0,0)<Forecast::background);
    assert(east.priority(5,0,0)>=Forecast::background);
    assert(fast.priority(10,0,0)<Forecast::background);
    assert(east.priority(4,0,0)<east.priority(-2,0,0));
    assert(west.priority(-4,0,0)<west.priority(2,0,0));
    assert(up.priority(0,4,0)<up.priority(0,0,2));
    assert(diag.priority(3,0,3)<diag.priority(3,0,-3));
    assert(east.changed_direction(west)&&idle.changed_direction(east));
    assert(!east.changed_direction(fast)&&east.changed_direction(idle));
    assert(idle.priority(4,0,0)==idle.priority(-4,0,0));
    assert(first(layer(-8))==-8 && first(layer(32))==32);
    std::vector<Column> plan;
    for(auto f:{idle,east,west,up,diag,fast}){
        for(int cy:{-8,4,32}){
            plan.clear();
            std::set<std::tuple<int,int,int>> expected;
            for(int x=-6;x<=6;++x)for(int z=-6;z<=6;++z){
                Mask bits=0;
                for(int y=std::max(-8,cy-12);y<=std::min(32,cy+12);++y){
                    if((x+y+z)%7==2)continue;
                    bits|=layer(y);expected.emplace(x,y,z);
                }
                append(plan,x,z,bits,[&](int y){return f.priority(x,y-cy,z);});
            }
            order(plan);
            int previous=-1;
            for(auto& c:plan){
                auto score=[&](int y){return f.priority(c.chunk_x,y-cy,c.chunk_z);};
                while(c.pending){
                    const Mask before=c.pending;
                    auto reject=c.preview(2,score,[](int,int){});
                    assert(c.pending==before);
                    auto selected=c.preview(2,score,[&](int y,int p){
                        const int lane=p<64?0:p<Forecast::background?1:2;
                        assert(lane>=previous);previous=lane;
                        assert(expected.erase({c.chunk_x,y,c.chunk_z})==1);
                    });
                    assert(selected==reject && selected && std::popcount(selected)<=2);
                    c.commit(selected);
                }
            }
            assert(expected.empty());
        }
    }
    plan.clear();
    for(int x=-48;x<=48;++x)for(int z=-48;z<=48;++z)
        append(plan,x,z,(Mask{1}<<25)-1,[&](int y){return east.priority(x,y-4,z);});
    std::cout<<"18 windows OK, 48/12 cold plan: "<<plan.size()<<" records, "
             <<plan.size()*sizeof(Column)<<" bytes used (excludes vector spare capacity)\n";
}
