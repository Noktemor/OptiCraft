#include "world/chunks/Chunk_Residency_Plan.h"
#include "world/chunks/Orgasm_Deadline_Latency.h"
#include "world/chunks/Orgasm_Gpu_Plan.h"
#include "world/chunks/Orgasm_Region_Deadlines.h"
#include <unordered_map>
#include <deque>
#include <cassert>
#include <iostream>
#include <random>
int main(){
    using Chunk_Residency::Forecast;
    auto left=Forecast::body(300,0,0,.5f,8,16,.6f,1.8f);
    auto right=Forecast::body(300,0,0,31.5f,8,16,.6f,1.8f);
    assert(std::abs(left.contact_time(2,0,0)-.21066667f)<.0001f);
    assert(std::abs(right.contact_time(2,0,0)-.10733333f)<.0001f);
    assert(right.priority(4,0,0)<left.priority(4,0,0));
    assert(right.shifted_body(left));
    assert(std::isinf(right.contact_time(-2,0,0)));
    auto diagonal=Forecast::body(300,0,300,8,8,8,.6f,1.8f);
    assert(std::isinf(diagonal.contact_time(3,0,0)));
    assert(diagonal.priority(3,0,3)<Forecast::background);
    std::mt19937 rnd(230);size_t tested=0;
    for(int i=0;i<1000;++i){
        auto rand=[&](int n){return int(rnd()%n);};
        auto f=Forecast::body(float(rand(1201)-600),float(rand(301)-150),float(rand(1201)-600),
                              float(rand(3200))*.01f,float(rand(3200))*.01f,float(rand(3200))*.01f,.6f,1.8f);
        for(int x=-9;x<=9;++x)for(int z=-9;z<=9;++z)for(int y=-3;y<=3;++y){
            const float t=f.contact_time(x,y,z,true);
            if(std::isfinite(t)){
                assert(!f.outside(x,z));
                assert(f.priority(x,y,z)<Forecast::background);
            }
            const float direct=f.contact_time(x,y,z,false);
            if(std::isfinite(direct)){assert(std::isfinite(t)&&t<=direct+.0001f);}
            ++tested;
        }
    }
    using namespace Chunk_Residency;
    Deadline_Latency lead;
    assert(std::abs(lead.horizon()-.35f)<.0001f);
    using Clock=std::chrono::steady_clock;
    auto start=Clock::now()-std::chrono::seconds(1);
    for(int i=0;i<8;++i)lead.complete({start,Pipeline_Path::DiskSelected},start+std::chrono::milliseconds(600));
    assert(std::abs(lead.p95(Pipeline_Path::DiskSelected)-.6f)<.0001f);
    assert(std::abs(lead.horizon()-.65f)<.0001f);
    for(int i=0;i<64;++i)lead.observe(Pipeline_Path::GenerationSelected,.045f);
    assert(std::abs(lead.p95(Pipeline_Path::GenerationSelected)-.045f)<.0001f&&std::abs(lead.horizon()-.65f)<.0001f);
    for(int i=0;i<64;++i)lead.observe(Pipeline_Path::DiskSelected,3.f);
    assert(lead.horizon()==2.f&&lead.p99(Pipeline_Path::DiskSelected)==3.f);
    lead.clear();assert(std::abs(lead.horizon()-.35f)<.0001f);
    struct Pos{int x,y,z;};
    GpuPlan<Pos> plan;
    Gpu_World_Streaming::Window w{0,0,0,16,4,2};
    plan.reset(w,left,layer(0)|layer(1));
    auto fair=plan.at(plan.size()/2,true);auto n=plan.size();
    plan.refocus(Forecast::body(-300,0,0,31.5f,8,16,.6f,1.8f));
    assert(plan.size()==n);
    auto index=plan.relocate(fair,n/2);auto restored=plan.at(index,true);
    assert(fair.x==restored.x&&fair.y==restored.y&&fair.z==restored.z);
    struct Job{Pos position;uint64_t generation_id;int priority;bool visual_priority=false;};
    struct ColumnJob{int chunk_x,chunk_z,priority;std::vector<Job> chunks;};
    struct Prep{int chunk_x,chunk_z;uint64_t generation_id;int priority;int64_t region_key;uint8_t parts_mask;uint64_t attempt;};
    std::unordered_map<int64_t,std::vector<ColumnJob>> wait{
        {1,{{2,0,300,{{{2,0,0},7,300},{{50,0,0},7,999}}}}},
        {2,{{-2,0,999,{{{-2,0,0},7,999},{{-2,0,0},6,0}}}}}
    };
    std::deque<Prep> prep{{2,0,7,1,1,1,10},{-2,0,7,900,2,1,20}};
    int cancelled=0;
    const auto reverse=Forecast::body(-300,0,0,31.5f,8.f,16.f,.6f,1.8f,.65f);
    reprioritize_regions(wait,prep,7,0,[](Pos p){return std::abs(p.x)<=12;},
        [&](int x,int y,int z){return reverse.priority(x,y,z);},[&](const Job& j){assert(j.position.x==50);++cancelled;});
    assert(cancelled==1&&wait.at(2).front().chunks.size()==1&&prep.front().region_key==2);
    assert(prep.front().priority==reverse.priority(-2,0,0));
    wait.at(1).front().chunks.front().visual_priority=true;
    reprioritize_regions(wait,prep,7,0,[](Pos){return true;},
        [&](int x,int y,int z){return reverse.priority(x,y,z);},[](const Job&){assert(false);});
    assert(wait.at(1).front().priority==visual_priority(reverse.priority(2,0,0),true));
    assert(wait.at(2).front().priority==reverse.priority(-2,0,0));
    boost_region(prep,1,7,10,0);assert(prep.front().region_key==1&&prep.front().priority==0);
    std::cout<<"phase-aware deadline/halo "<<tested<<" cases, latency, refocus, region deadline inheritance PASS\n";
}
