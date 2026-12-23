#include "world/chunks/Orgasm_Disk_Queue.h"
#include <cassert>
#include <iostream>
#include <random>
using namespace Chunk_Residency;
struct Pos {int x,y,z;};
struct Job {Pos position;std::uint64_t generation_id;int priority;bool visual_priority=false;};
int main(){
    DiskQueue<Job> q;
    Gpu_World_Streaming::Window w{0,0,0,12,4,6};
    int cancelled=0;
    auto cancel=[&](const Job&){++cancelled;};
    for(int x:{-2,2,10,13})q.push_back({{x,0,0},3,999});
    q.push_back({{2,0,0},2,-1});
    q.update(w,{300,0,0},3,cancel);
    assert(q.front().position.x==2 && cancelled==1 && q.size()==3);
    q.update(w,{-300,0,0},3,cancel);
    assert(q.front().position.x==-2 && q.batch_limit(64)==8);
    q.push_back({{0,0,0},3,0});
    assert(q.front().position.x==0);
    q.pop_front();
    w.x=1000;
    q.update(w,{},3,cancel);
    assert(q.empty() && cancelled==4 && q.batch_limit(64)==64);
    w.x=0;
    q.push_back({{6,0,0},3,9000,true});q.push_back({{2,0,0},3,2000,false});q.push_back({{0,0,0},3,0,false});
    q.update(w,Forecast{},3,cancel);
    assert(q.front().position.x==0);q.pop_front();
    assert(q.front().position.x==6&&q.front().priority==Forecast::background);q.pop_front();
    assert(q.front().position.x==2);q.pop_front();
    std::mt19937 rng(221);
    w.x=-17;
    for(int n=0;n<1000;++n){
        Forecast f{float(int(rng()%601)-300),float(int(rng()%601)-300),float(int(rng()%601)-300)};
        if(n%2)f=Forecast::body(f.velocity[0],f.velocity[1],f.velocity[2],float(n%32)+.25f,8.f,31.5f,.6f,1.8f,.65f);

        std::vector<std::tuple<int,int,int,int>> ref;
        int drops=0;
        for(int j=0;j<108;++j){
            int x=int(rng()%31)-15,y=int(rng()%13)-6,z=int(rng()%31)-15;
            q.push_back({{x+w.x,y,z},3,int(rng()%100)});
            if(std::abs(x)>12||std::abs(z)>12||std::abs(y)>4){++drops;continue;}
            ref.emplace_back(f.priority(x,y,z),x+w.x,z,y);
        }
        cancelled=0;
        q.update(w,f,3,cancel);
        assert(cancelled==drops&&q.size()==ref.size());
        std::sort(ref.begin(),ref.end());
        for(auto expected:ref){
            auto [p,generation,priority,visual]=q.front();
            assert(std::tie(priority,p.x,p.z,p.y)==expected);
            q.pop_front();
        }
        assert(q.empty());
    }
    int priority[]={10,0,10,10,9};
    int channels[]={1,0,2,2,0};
    auto a=disk_publish_order<64>(5,[&](auto i){return priority[i];},[&](auto i){return channels[i];});
    assert(a[0]==1&&a[1]==4&&a[2]==2&&a[3]==3&&a[4]==0);
    std::cout<<"108000 jobs, reversal, teleport, epoch and light ties OK\n";
}
