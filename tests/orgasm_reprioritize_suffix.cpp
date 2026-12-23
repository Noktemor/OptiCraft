#include "world/chunks/Chunk_Residency_Plan.h"
#include <cassert>
#include <map>
#include <set>
#include <random>
#include <iostream>
int main(){
    using namespace Chunk_Residency;
    std::mt19937 rng(31337);
    for(int it=0;it<300;++it){
        std::vector<Column> q;
        for(int x=-15;x<=15;++x)for(int z=-15;z<=15;++z){
            Mask bits=0;for(int y=-8;y<=8;++y)if(rng()%3==0)bits|=layer(y);
            append(q,x,z,bits,[&](int y){return x*x+z*z+y*y;});
        }
        order(q);
        const size_t cursor=rng()%(q.size()+1);
        std::map<std::pair<int,int>,Mask> expected;
        for(size_t i=cursor;i<q.size();++i)expected[{q[i].chunk_x,q[i].chunk_z}]|=q[i].pending;
        // Simulated deadline awakening from exact visual and deferred cache.
        append(q,-3,4,layer(-2)|layer(4),[](int){return 1;});
        expected[{-3,4}]|=layer(-2)|layer(4);
        auto score=[](int x,int y,int z){return (x-9)*(x-9)+(z+6)*(z+6)+y*y;};
        reprioritize_suffix(q,cursor,score);
        std::map<std::pair<int,int>,Mask> actual;
        int prior=-1;for(auto c:q){assert(c.priority>=prior);prior=c.priority;actual[{c.chunk_x,c.chunk_z}]|=c.pending;}
        assert(actual==expected);
    }
    std::cout<<"300 unsent suffix cases exact; no terrain/storage query or rediscovery PASS\n";
}
