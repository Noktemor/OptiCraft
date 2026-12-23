#include "world/chunks/Orgasm_Gpu_Plan.h"
#include <iostream>
using namespace Chunk_Residency;
using Order=GpuRegionStreamingOrder;
struct Pos {int x,y,z; bool operator==(const Pos&)const=default;};

// Independent dense stage-219 reference, including the original eligibility test.
void compare(Gpu_World_Streaming::Window w,Forecast f,bool sparse,bool capture=false){
    struct Stack {int x,z;std::vector<std::pair<int,int>> ys;};
    std::vector<Stack> ref;
    Mask mask=0;
    for(int y=Config::world_min_chunk_y;y<=Config::world_max_chunk_y;++y)
        if(std::abs(y-w.y)<=w.vertical_half && (!sparse||y%3))mask|=layer(y);
    for(int x=w.x-w.render_radius;x<=w.x+w.render_radius;++x)
    for(int z=w.z-w.render_radius;z<=w.z+w.render_radius;++z){
        Stack c{x,z,{}};
        for(Mask b=mask;b;b&=b-1){
            int y=first(b);
            if(Gpu_World_Streaming::candidate(w,x,y,z))
                c.ys.emplace_back(capture ? 0 : f.priority(x-w.x,y-w.y,z-w.z),y);
        }
        if(c.ys.empty())continue;
        std::sort(c.ys.begin(),c.ys.end());
        ref.push_back(std::move(c));
    }
    std::sort(ref.begin(),ref.end(),[&](const Stack& a,const Stack& b){
        int p=a.ys.front().first,q=b.ys.front().first;
        if(Order::ring(a.x,a.z,w.x,w.z)<=8 && Order::ring(b.x,b.z,w.x,w.z)<=8)
            return std::tie(p,a.x,a.z)<std::tie(q,b.x,b.z);
        return Order::key(a.x,a.z,p,w.x,w.z)<Order::key(b.x,b.z,q,w.x,w.z);
    });
    GpuPlan<Pos> plan;
    plan.reset(w,f,mask,capture);
    auto bytes=plan.reserved_bytes();
    size_t i=0;
    for(auto& c:ref)for(auto [priority,y]:c.ys){
        Pos pos{c.x,y,c.z};
        assert(i<plan.size() && plan.at(i,i%4==3)==pos);
        if(i%503==0)assert(plan.relocate(pos,plan.size())==i);
        ++i;
    }
    assert(i==plan.size() && bytes==plan.reserved_bytes());
    assert(plan.relocate({w.x,w.y,w.z},123)==123);
    if(i){
        auto old=plan.at(i/2,true);
        ++w.x;
        plan.reset(w,f,mask,capture);
        auto j=plan.relocate(old,i);
        if(Gpu_World_Streaming::candidate(w,old.x,old.y,old.z))
            assert(j<i && plan.at(j,true)==old);
        else assert(j==i);
    }
    std::cout<<i<<" positions, "<<bytes<<" bytes\n";
    plan.reset(w,f,0);assert(plan.empty());
    plan.release();assert(plan.reserved_bytes()==sizeof(plan));
}
int main(){
    compare({-17,4,-7,40,12,6},{300,0,0},false);
    compare({-9,4,7,48,12,2},{-1000,500,970},true);
    compare({3,Config::world_max_chunk_y,1,27,12,10},{0,300,0},false);
    compare({3,Config::world_min_chunk_y,1,11,4,2},{},true);
    compare({-5,0,0,7,4,2},{300,0,0},false);
    compare({-5,0,0,7,4,2},{300,0,0},false,true);
    compare({0,0,0,6,4,5},{},false);
    compare({-17,4,-7,40,12,6},Forecast::body(300,0,0,31.5f,4.f,16.f,.6f,1.8f,.65f),false);
    compare({-9,4,7,48,12,2},Forecast::body(-1000,500,970,.25f,31.f,2.f,.6f,1.5f,1.1f),true);
}
