"""Compile production load_around and priority with deterministic world/queue substitutes."""
from pathlib import Path
import subprocess,tempfile,os
root=Path(__file__).resolve().parents[1]
source=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
def extract(start):
    a=source.index(start)
    return source[a:source.index('\n}',a)+2]
code=r"""
#include "world/chunks/Orgasm_Gpu_Plan.h"
#include "world/chunks/Orgasm_Surface_Lane.h"
#include "world/chunks/Gpu_World_Distances.h"
#include "world/chunks/GpuRegionStreamingOrder.h"
#include "world/chunks/GpuVisualScanPolicy.h"
#include "world/chunks/Orgasm_Admission.h"
#include "world/chunks/Orgasm_Legacy_Index.h"
#include "world/chunks/Mesh_Work_Budget.h"
#include <filesystem>
#include <memory>
#include <span>
#include <set>
#include <iostream>
#define OC_ZONE(x)
bool exact_visual_enabled(){return false;}
namespace glm { struct ivec3 {int x,y,z;};struct ivec2 {int x,y;}; }
namespace Mesh_Trace { bool on(){return false;} void point(const char*,glm::ivec3){} }
enum class Terrain_Mode {Nether,End,Normal};
struct Gen {Terrain_Mode terrain=Terrain_Mode::Normal; Gen get_dimension(){return *this;} bool hybrid_gpu_level_supported(int) const {return true;}};
bool dimension_chunk_y_may_contain_terrain(Gen* g,int y){return g->terrain==Terrain_Mode::Normal || y<=1;}
struct Region_File {using Key=glm::ivec3;};
struct Files {
    auto open_region(int){return std::make_shared<Region_File>();}
    auto get_legacy_chunk_path(int,int,int,int){assert(false);return std::filesystem::path("unexpected-owner-stat");}
    bool try_has_saved(std::shared_ptr<Region_File>,glm::ivec3 p){return p.x==5&&p.z==0&&p.y==4;}
    bool try_confirm_recovery_snapshot(std::shared_ptr<Region_File>,glm::ivec3){return false;}
};
struct LegacyMock {
    using P=Chunk_Residency::Legacy_Index::Presence;
    P state=P::Absent;
    std::set<std::array<int,3>> keys;
    P presence(std::array<int,3> key) {return keys.contains(key)?P::Present:state;}
};
struct Table {
    std::set<std::tuple<int,int,int>> keys;
    size_t probes=0;
    bool contains(int x,int y,int z){++probes;return keys.contains({x,y,z});}
    size_t size(){return keys.size();}
};
struct Chunk_Manager {
    struct Chunk_Job {glm::ivec3 position; uint64_t generation_id; int priority;bool visual_priority=false;bool surface_sample=false;};
    Table m_chunks,m_requested_chunks;
    Gen generator,*m_world_generator=&generator;
    Files m_world_file,*m_chunk_io=&m_world_file;
    std::shared_ptr<Region_File> m_gpu_persistence_region=std::make_shared<Region_File>();
    LegacyMock m_legacy_index;
    int m_generation_folder=0,m_vertical_half=4,m_load_radius=5,m_player_chunk_y=0;
    glm::ivec2 m_player_chunk{},m_column_backlog_center{},m_gpu_visual_center{};
    int m_column_backlog_radius=-1,m_column_backlog_vertical_half=-1,m_column_backlog_min_cy=0,m_column_backlog_max_cy=0;
    int m_gpu_visual_center_y=0,m_gpu_visual_radius=-1,m_gpu_visual_cpu_radius=-1,m_gpu_generation_cpu_radius=2,m_gpu_visual_vertical_half=0;
    uint64_t m_generation_id=1,m_column_backlog_generation=0,m_gpu_visual_generation=0;
    size_t m_column_load_backlog_cursor=0,m_gpu_visual_fair_cursor=0,m_gpu_visual_cursor=0,cap=1;
    int m_next_gpu_visual_retry=0;
    bool m_load_backlog=true,m_vulkan_primary=false,fail=false;
    Mesh_Work_Budget m_mesh_work_budget;
    Chunk_Residency::Forecast m_stream_forecast{300,0,0};
    std::vector<Chunk_Residency::Column> m_column_load_backlog;
    Chunk_Residency::GpuPlan<glm::ivec3> m_gpu_visual_backlog; std::vector<glm::ivec3> accepted;std::vector<Chunk_Job> admittedJobs;
    std::unique_ptr<Chunk_Residency::Surface_Lane> m_surface_lane;
    bool m_surface_lane_active=false,m_surface_lane_cpu_mode=false;
    uint64_t m_cpu_surface_probe_counter=0; size_t m_surface_preview_cursor=0;std::vector<int> m_surface_parent_refused,m_surface_refined_columns;
    bool prepare_surface_hints(bool cpu){return m_surface_lane_active&&cpu==m_surface_lane_cpu_mode;}
    bool is_chunk_wanted(glm::ivec3 p)const{return std::abs(p.x-m_player_chunk.x)<=m_load_radius&&std::abs(p.z-m_player_chunk.y)<=m_load_radius&&std::abs(p.y-m_player_chunk_y)<=m_vertical_half;}
    bool capture_active()const{return false;}
    bool cpu_generation_excluded(glm::ivec3){return false;}
    bool exact_visual_background(int,int,int){return false;}
    bool deferred_interior(int,int,int){return false;}
    bool try_defer_interior(glm::ivec3){return false;}
    auto max_inflight_chunks(){return cap;}
    Gpu_World_Streaming::Window gpu_world_window_owner(){return {m_player_chunk.x,m_player_chunk_y,m_player_chunk.y,m_load_radius,m_vertical_half,m_gpu_generation_cpu_radius};}
    bool gpu_generation_candidate(glm::ivec3 p){return m_vulkan_primary&&Gpu_World_Streaming::candidate(gpu_world_window_owner(),p.x,p.y,p.z);}
    bool enqueue_chunk_column_load(int x,int z,std::span<const Chunk_Job> batch){
        if(fail)return false;
        for(auto job:batch){
            auto p=job.position;
            assert(job.generation_id==m_generation_id&&x==p.x&&z==p.z);
            if(!m_chunks.keys.emplace(p.x,p.y,p.z).second){assert(m_surface_lane_active&&m_surface_lane_cpu_mode);continue;}
            accepted.push_back(p);admittedJobs.push_back(job);
        }
        return true;
    }
    int chunk_job_priority(int,int,int)const;
    void load_around(int,int);
    void pump(){load_around(m_player_chunk.x,m_player_chunk.y);}
};
"""+extract('int Chunk_Manager::chunk_job_priority(')+extract('void Chunk_Manager::load_around(')+r"""
int main(){
    Chunk_Manager m;
    m.cap=0;m.pump();assert(m.m_column_load_backlog.empty());
    m.cap=1;m.fail=true;m.pump();assert(m.accepted.empty()&&m.m_column_load_backlog_cursor==0);
    m.fail=false;
    for(int i=0;i<27;++i){
        m.pump();auto p=m.accepted.at(i);
        assert(std::max({std::abs(p.x),std::abs(p.y),std::abs(p.z)})<=1);
        if(!i)assert(!p.x&&!p.y&&!p.z);
    }
    m.pump();assert(m.accepted.back().x==2);
    m.m_stream_forecast={-300,0,0};m.m_column_backlog_generation=0;
    m.pump();assert(m.accepted.back().x==-2);
    m.m_player_chunk={-7000,8100};m.m_player_chunk_y=32;m.m_stream_forecast={};
    m.pump();auto p=m.accepted.back();assert(p.x==-7000&&p.y==32&&p.z==8100);
    m.cap=13;
    for(int i=0;i<100&&m.m_load_backlog;++i)m.pump();
    assert(!m.m_load_backlog&&m.accepted.size()==29+121*5);
    Chunk_Manager n;n.m_vulkan_primary=true;n.generator.terrain=Terrain_Mode::End;n.cap=9;
    for(int i=0;i<100&&n.m_load_backlog;++i)n.pump();
    assert(!n.m_load_backlog && n.m_chunks.contains(5,4,0));
    assert(n.accepted.size()==49*6+1 && n.m_gpu_visual_backlog.size()==72*6);
    // Legacy edits beyond finite procedural terrain must not disappear.
    Chunk_Manager legacy;legacy.m_vulkan_primary=true;legacy.generator.terrain=Terrain_Mode::End;legacy.cap=64;
    legacy.m_legacy_index.keys.insert({-5,4,0});
    for(int i=0;i<100&&legacy.m_load_backlog;++i)legacy.pump();
    assert(legacy.m_chunks.contains(-5,4,0)&&legacy.accepted.size()==49*6+2);
    // While the index is pending, retain the unclassified GPU ring mask.
    Chunk_Manager pending;pending.m_vulkan_primary=true;pending.cap=64;pending.m_legacy_index.state=LegacyMock::P::Pending;
    for(int i=0;i<10;++i)pending.pump();
    assert(pending.m_load_backlog);
    assert(!pending.m_chunks.contains(-5,0,0));
    pending.m_legacy_index.state=LegacyMock::P::Absent;
    pending.m_legacy_index.keys.insert({-5,0,0});
    for(int i=0;i<100&&pending.m_load_backlog;++i)pending.pump();
    assert(!pending.m_load_backlog&&pending.m_chunks.contains(-5,0,0));
    // Terminal unknown preserves data via conservative CPU fallback.
    Chunk_Manager unknown;unknown.m_vulkan_primary=true;unknown.cap=64;unknown.m_legacy_index.state=LegacyMock::P::Unknown;
    for(int i=0;i<100&&unknown.m_load_backlog;++i)unknown.pump();
    assert(!unknown.m_load_backlog&&unknown.m_chunks.contains(-5,0,0));

    // Identical workload, but one manager invalidates its plan on each move.
    // Compare admissions (including order) even under a partially drained backlog.
    for(bool precise:{false,true})for(bool hybrid:{false,true})for(bool finite:{false,true}){
        Chunk_Manager sliding,reference;
        sliding.m_vulkan_primary=reference.m_vulkan_primary=hybrid;
        if(finite){
            sliding.generator.terrain=reference.generator.terrain=Terrain_Mode::End;
            for(auto* a:{&sliding,&reference})a->m_legacy_index.keys.insert({-4,6,0});
        }
        sliding.m_load_radius=reference.m_load_radius=7;
        sliding.m_gpu_generation_cpu_radius=reference.m_gpu_generation_cpu_radius=hybrid?2:7;
        unsigned seed=19;
        auto randomStep=[&](){seed=1664525u*seed+1013904223u;return int(seed%5)-2;};
        int x=-9,z=-8;
        for(int step=0;step<240;++step){
            int dx=randomStep(),dz=randomStep();
            if(!dx&&!dz)dx=1;
            x+=dx;z+=dz;
            if(step==110)x+=1700;
            for(auto* a:{&sliding,&reference}){
                a->m_player_chunk={x,z};
                a->m_stream_forecast=precise?
                    Chunk_Residency::Forecast::body(float(150*dx),0,float(150*dz),float(step%32)+.25f,8,31.5f,.6f,1.8f,.65f):
                    Chunk_Residency::Forecast{float(150*dx),0,float(150*dz)};
                a->cap=step%17==0?0:1+(step%31);
                a->fail=step%13==0;
                if(step%37==0)a->m_column_backlog_generation=0;
                if(step==90)++a->m_generation_id;
                if(step%7==0)a->m_player_chunk_y=(step%31)-6;
                if(step%11==0)a->m_vertical_half=2+step%6;
                if(step==170)a->m_load_radius=6;
                a->accepted.clear();
            }
            reference.m_column_backlog_generation=0;
            sliding.pump();reference.pump();
            assert(sliding.accepted.size()==reference.accepted.size());
            for(size_t j=0;j<sliding.accepted.size();++j){
                auto a=sliding.accepted[j],b=reference.accepted[j];
                assert(a.x==b.x&&a.y==b.y&&a.z==b.z);
            }
        }
        for(auto* a:{&sliding,&reference}){
            a->cap=80;a->fail=false;
            for(int j=0;j<100&&a->m_load_backlog;++j)a->pump();
            assert(!a->m_load_backlog);
        }
        assert(sliding.m_chunks.keys==reference.m_chunks.keys);
    }
    Chunk_Manager surfaceCpu;
    surfaceCpu.cap=1;surfaceCpu.m_load_radius=8;
    surfaceCpu.m_surface_lane=std::make_unique<Chunk_Residency::Surface_Lane>([](int,int){return Chunk_Residency::layer(-2);});
    surfaceCpu.m_surface_lane_active=true;surfaceCpu.m_surface_lane_cpu_mode=true;
    auto& lane=*surfaceCpu.m_surface_lane;
    using Key=Chunk_Residency::Surface_Lane::Key;
    surfaceCpu.pump(); // build initial view before priming the lane
    Chunk_Residency::Surface_Lane::Candidate picked;
    for(int i=0;i<100&&!lane.peek(Chunk_Residency::layer(-2),picked);++i){
        lane.pump(4,[](size_t i){return Key{4+int(i),0};},[](Key){return true;});
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    assert(lane.peek(Chunk_Residency::layer(-2),picked));
    surfaceCpu.cap=64;
    for(int i=0;i<20;++i)surfaceCpu.pump();
    bool sawSurface=false,sawFair=false;
    for(auto j:surfaceCpu.admittedJobs){
        if(j.visual_priority){
            assert(j.priority==Chunk_Residency::Forecast::background);
            if(j.position.x>=4&&j.position.y==-2&&j.position.z==0)sawSurface=true;
            else sawFair=true;
        }
    }
    assert(sawSurface&&sawFair);
    // A previously GPU-only column enters the CPU guard after a one-chunk move.
    n.m_player_chunk.x=1;
    do {n.pump();} while(n.m_load_backlog);
    assert(n.m_chunks.contains(4,0,0));
    for(auto [dx,dz]:{std::pair{1,0},std::pair{1,-1},std::pair{-2,3}}){
        Chunk_Manager a;a.m_player_chunk_y=4;a.m_load_radius=40;a.m_vertical_half=12;
        a.m_gpu_generation_cpu_radius=40;
        a.m_requested_chunks.keys.emplace(100,0,0);
        a.pump();assert(a.m_chunks.probes==164025);
        a.m_chunks.probes=0;
        a.m_player_chunk={dx,dz};a.pump();
        auto expected=size_t(81*81-(81-std::abs(dx))*(81-std::abs(dz)))*25;
        assert(a.m_chunks.probes==expected);
        std::cout<<"shift "<<dx<<","<<dz<<": "<<expected<<" / 164025 discovery probes\n";
    }
    for(auto dy:{1,-1,3,-5}){
        Chunk_Manager a;a.m_player_chunk_y=12;a.m_load_radius=40;a.m_vertical_half=12;
        a.m_gpu_generation_cpu_radius=40;a.m_requested_chunks.keys.emplace(100,0,0);
        a.pump();assert(a.m_chunks.probes==164025);
        a.m_chunks.probes=0;a.m_player_chunk_y+=dy;a.pump();
        const auto expected=size_t(81*81)*std::popcount(Chunk_Residency::levels(a.m_player_chunk_y-12,a.m_player_chunk_y+12)&~Chunk_Residency::levels(0,24));
        assert(a.m_chunks.probes==expected);
        std::cout<<"vertical shift "<<dy<<": "<<expected<<" / 164025 discovery probes\n";
    }
    // The old and new vertical masks are disjoint after a large vertical teleport.
    Chunk_Manager v;v.m_load_radius=5;v.m_vertical_half=2;v.m_player_chunk_y=-6;v.m_requested_chunks.keys.emplace(100,100,100);
    v.pump();v.m_chunks.probes=0;v.m_player_chunk_y=30;v.pump();
    assert(v.m_chunks.probes==121*5);
    for(auto c:v.m_column_load_backlog)assert(!(c.pending&~Chunk_Residency::levels(28,32)));
    std::cout<<"1920 steps matched dense replanning (including finite dimension saved/near bands) and final drain, including phase-aware deadlines OK\n";
    // Compare reserved CPU plan storage only. Model the previous job layout with
    // the same 3-int coordinates, STL and alignment as this fixture.
    struct OldColumn {int x,z;uint64_t generation;int priority;std::vector<Chunk_Manager::Chunk_Job> jobs;};
    for(int radius:{5,40,48}){
        Chunk_Manager probe;
        probe.m_player_chunk_y=4;
        probe.m_load_radius=radius;
        probe.m_vertical_half=Config::auto_vertical_render_distance(radius);
        probe.m_gpu_generation_cpu_radius=radius;
        probe.m_requested_chunks.keys.emplace(100,100,100); // cap reached, no drain
        probe.pump();
        size_t side=2*radius+1,height=2*probe.m_vertical_half+1;
        std::vector<OldColumn> old(side*side);
        size_t previous=old.capacity()*sizeof(OldColumn);
        for(auto& col:old){
            col.jobs.reserve(height);
            previous+=col.jobs.capacity()*sizeof(Chunk_Manager::Chunk_Job);
        }
        auto& plan=probe.m_column_load_backlog;
        size_t used=plan.capacity()*sizeof(Chunk_Residency::Column);
        size_t covered=0;
        for(auto& c:plan)covered+=std::popcount(c.pending);
        assert(covered==side*side*height && used<previous);
        std::cout<<"r="<<radius<<" cells="<<covered<<" old_model="<<previous<<" new="<<used<<" bytes\n";
    }
    std::cout<<"load_around: rejection/retry, 27 near, reversal, teleport, saved edit and GPU guard OK\n";
}
"""
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'route.cpp';p.write_text(code)
    subprocess.run([os.environ.get('CXX','g++'),'-std=c++20','-O2','-I'+str(root/'src'),str(p),'-o',d+'/route'],check=True)
    subprocess.run([d+'/route'],cwd=d,check=True)
