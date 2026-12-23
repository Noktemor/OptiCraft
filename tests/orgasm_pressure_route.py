"""Compile production CPU and GPU admission loops with bounded synthetic queues."""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
route=root/'tests/chunk_residency_route.py'
ns={'__file__':str(route)}
exec(route.read_text().split('with tempfile.TemporaryDirectory()')[0],ns)
cpp=ns['code'].split('int main(){')[0]
cpp='#include <chrono>\n'+cpp.replace('int m_next_gpu_visual_retry=0;',r'''
    std::chrono::steady_clock::time_point m_next_gpu_visual_retry{};
    bool m_gpu_generation_producer=true,m_stop_workers=false,reject=false;
    uint64_t m_gpu_visual_probe_counter=0;
    size_t offers=0;
    std::vector<glm::ivec3> offered;
    void offer_gpu_generation(glm::ivec3 p,Gpu_World_Streaming::Budget& b){
        ++b.checks;
        if(!reject){++b.admissions;++offers;offered.push_back(p);}
    }
    void pump_gpu_visual_streaming();
''').replace('struct Files {','struct Files { bool saved=false;size_t checks=0;').replace(
    'return p.x==5&&p.z==0&&p.y==4;', '++checks;return saved;').replace(
    'auto max_inflight_chunks(){return cap;}',
    'auto max_inflight_chunks(){return m_mesh_work_budget.generation_capacity(cap);}')
cpp+=ns['extract']('void Chunk_Manager::pump_gpu_visual_streaming()')
cpp+=r"""
constexpr uint64_t MiB=1ull<<20;
void memory(Chunk_Manager& a,size_t mb){a.m_mesh_work_budget.observe_memory(16384*MiB,mb*MiB);}
int main(){
    using namespace Chunk_Residency;
    for(unsigned level=0;level<4;++level){
        for(size_t cap=1;cap<=112;++cap){
            auto lim=Admission::limits(level,cap,{300,0,0});
            for(size_t left=0;left<=cap;++left){
                auto slots=lim.slots(Forecast::background,left);
                assert(slots<=left);
                if(level==3){assert(!slots&&!lim.slots(0,left));continue;}
                assert(lim.slots(0,left)==left && lim.slots(900,left)==left);
                if(left==cap)assert(slots>0);
                if(slots)assert(left-slots>=lim.reserve);
            }
        }
        for(int mode=0;mode<4;++mode){
            Chunk_Manager v;
            v.cap=108;v.m_vulkan_primary=true;v.m_load_radius=12;
            v.pump();
            assert(!v.m_gpu_visual_backlog.empty());
            memory(v,std::array<int,4>{4096,800,256,32}[level]);
            assert(v.m_mesh_work_budget.pressure()==level);
            v.m_chunk_io->checks=0;v.m_chunk_io->saved=mode==1;
            v.reject=mode==2;
            if(mode==3)for(int x=-12;x<=12;++x)for(int z=-12;z<=12;++z)
                for(int y=-4;y<=4;++y)v.m_chunks.keys.emplace(x,y,z);
            auto cursor=v.m_gpu_visual_cursor;
            v.pump_gpu_visual_streaming();
            auto expected=level==3 ? 0u : 8u>>level;
            if(mode==0)assert(v.offers==expected);
            if(mode==1)assert(!v.offers && v.m_chunk_io->checks==3*expected);
            if(mode==2)assert(!v.offers && v.m_gpu_visual_cursor==cursor);
            if(mode==3)assert(!v.m_chunk_io->checks && v.m_gpu_visual_probe_counter==16*expected);
            if(level==3)assert(v.m_gpu_visual_cursor==cursor&&!v.m_gpu_visual_probe_counter);
        }
    }
    // Surface hints run inside the ordinary GPU budget and only replace
    // non-fair probes. Saved records still use the exact same storage gate.
    Chunk_Manager surface;
    surface.cap=108;surface.m_vulkan_primary=true;surface.m_load_radius=12;
    surface.pump();
    surface.m_surface_lane=std::make_unique<Surface_Lane>([](int,int){return layer(3)|layer(4);});
    surface.m_surface_lane_active=true;
    auto& lane=*surface.m_surface_lane;
    using Key=Surface_Lane::Key;
    Surface_Lane::Candidate hint;
    for(int i=0;i<100&&!lane.peek(layer(3)|layer(4),hint);++i){
        lane.pump(2,[](size_t i){return Key{4+int(i),0};},[](Key){return true;});
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    assert(lane.peek(layer(3)|layer(4),hint)&&hint.x==4&&hint.y==4);
    surface.pump_gpu_visual_streaming();
    assert(surface.offers==8&&surface.offered[0].x==4&&surface.offered[0].y==4);
    assert(surface.offered[1].x==4&&surface.offered[1].y==3);
    assert(surface.m_gpu_visual_fair_cursor>0);
    surface.m_chunk_io->saved=true;surface.offers=0;surface.m_next_gpu_visual_retry={};
    surface.pump_gpu_visual_streaming();assert(surface.offers==0);
    Chunk_Manager deferred;
    deferred.m_vulkan_primary=true;deferred.m_load_radius=12;deferred.pump();
    deferred.m_legacy_index.state=LegacyMock::P::Pending;
    const auto startcursor=deferred.m_gpu_visual_cursor;
    deferred.pump_gpu_visual_streaming();
    assert(!deferred.offers&&deferred.m_gpu_visual_cursor==startcursor);
    deferred.m_legacy_index.state=LegacyMock::P::Absent;
    deferred.m_next_gpu_visual_retry={};
    deferred.pump_gpu_visual_streaming();
    assert(deferred.offers>0);
    Chunk_Manager a;
    a.cap=108;
    memory(a,256);
    assert(a.max_inflight_chunks()==27);
    // Forward corridor already resident. The rest competes for 27 slots.
    for(int x=-5;x<=5;++x)for(int z=-5;z<=5;++z)for(int y=-4;y<=4;++y)
        if(a.chunk_job_priority(x,y,z)<Forecast::background)a.m_chunks.keys.emplace(x,y,z);
    a.pump();
    assert(a.accepted.size()==14 && a.m_load_backlog);
    for(auto p:a.accepted){
        a.m_chunks.keys.erase({p.x,p.y,p.z});
        a.m_requested_chunks.keys.emplace(p.x,p.y,p.z);
    }
    a.accepted.clear();a.pump();assert(a.accepted.empty());
    a.m_stream_forecast={-300,0,0};a.m_column_backlog_generation=0;
    a.pump();assert(a.accepted.size()==13);
    for(auto p:a.accepted)assert(p.x<0&&a.chunk_job_priority(p.x,p.y,p.z)<Forecast::background);
    memory(a,32);a.accepted.clear();a.pump();
    assert(a.accepted.empty() && a.m_requested_chunks.size()==14 && a.m_load_backlog);
    // Existing work completes, even during the emergency.
    a.m_chunks.keys.merge(a.m_requested_chunks.keys);
    for(unsigned p:{2u,1u,0u}){memory(a,4096);assert(a.m_mesh_work_budget.pressure()==p);}
    for(int i=0;i<100 && a.m_load_backlog;++i)a.pump();
    assert(!a.m_load_backlog && a.m_chunks.size()==121*9);
    Mesh_Work_Budget slow;
    for(int i=0;i<4;++i)slow.observe_owner_ms(21);
    assert(slow.pressure()==2 && slow.generation_capacity(108)==27);
    for(int i=0;i<16;++i)slow.observe_owner_ms(3);
    assert(slow.pressure()==0);
    std::cout<<"CPU 14 background + 13 on reversal; GPU 8/4/2/0; full recovery 1089/1089 OK\n";
}
"""
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/'pressure.cpp'
    src.write_text(cpp)
    exe=src.with_suffix('')
    subprocess.run([os.getenv('CXX','g++'),'-std=c++20','-O2','-I',root/'src',src,'-o',exe],check=True)
    subprocess.run([exe],cwd=d,timeout=20,check=True)
