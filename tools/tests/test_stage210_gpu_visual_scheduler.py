#!/usr/bin/env python3
"""Stage 210: compile the exact production GPU worklist builder with a
minimal manager and verify GPU candidate coverage and stable independent cursors.
This is a CPU policy test, not a physical Vulkan benchmark.
"""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
source=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
start=source.index('        const bool gpu_window_changed =')
end=source.index('        m_column_load_backlog = std::move(columns);',start)
builder=source[start:end]
assert 'is_chunk_loaded(' not in builder # Include CPU-resident chunks for later handoff.
assert 'pump_gpu_visual_streaming();' in source
assert source.index('pump_gpu_visual_streaming();',source.index('void Chunk_Manager::update_player_position')) < source.index('void Chunk_Manager::register_arrived_chunk')
assert 'if (inflight >= cap)' in source
assert 'Unmodified far sections are handled by pump_gpu_visual_streaming()' in source

program=r'''
#include "world/chunks/Gpu_World_Distances.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>
namespace glm {
struct ivec2 {int x=0,y=0;bool operator==(const ivec2&)const=default;};
struct ivec3 {int x=0,y=0,z=0;bool operator==(const ivec3&)const=default;};
}
struct Mock {
    glm::ivec2 m_gpu_visual_center{INT32_MIN,INT32_MIN};
    int m_gpu_visual_center_y=INT32_MIN;
    int m_gpu_visual_radius=-1,m_gpu_visual_cpu_radius=-1,m_gpu_visual_vertical_half=-1;
    uint64_t m_gpu_visual_generation=0,m_generation_id=1,m_column_backlog_generation=1;
    std::chrono::steady_clock::time_point m_next_gpu_visual_retry{};
    size_t m_gpu_visual_cursor=0;
    std::vector<glm::ivec3> m_gpu_visual_backlog;
    int m_player_chunk_y=4,m_load_radius=16,m_vertical_half=4,m_gpu_generation_cpu_radius=6;
    void* m_world_generator=nullptr;
    Gpu_World_Streaming::Window gpu_world_window(int x,int z)const{
        return {x,m_player_chunk_y,z,m_load_radius,m_vertical_half,m_gpu_generation_cpu_radius};
    }
    int chunk_job_priority(int x,int y,int z)const{
        return (x*x+z*z)*4+(y-m_player_chunk_y)*(y-m_player_chunk_y);
    }
    bool dimension_chunk_y_may_contain_terrain(void*,int)const{return true;}
    void build(int player_cx,int player_cz){
        int min_cy=std::max(Config::world_min_chunk_y,m_player_chunk_y-m_vertical_half);
        int max_cy=std::min(Config::world_max_chunk_y,m_player_chunk_y+m_vertical_half);
        const auto gpu_world_window=[&]{return this->gpu_world_window(player_cx,player_cz);};
        std::vector<int> columns;
__BUILDER__
    }
};
int main(){
    Mock m;
    m.build(0,0);
    auto window=m.gpu_world_window(0,0);
    assert(m.m_gpu_visual_backlog.size()==Gpu_World_Streaming::requestedGpuSlots(window));
    assert(!m.m_gpu_visual_backlog.empty());
    int prev=-1;
    bool outer=false;
    for(const auto& p:m.m_gpu_visual_backlog){
        assert(Gpu_World_Streaming::candidate(window,p.x,p.y,p.z));
        const int priority=m.chunk_job_priority(p.x,p.y,p.z);
        assert(priority>=prev);prev=priority;
        if(p.x==16&&p.z==0&&p.y==4)outer=true;
    }
    assert(outer);
    m.m_gpu_visual_cursor=53;
    m.m_column_backlog_generation=0; // claim cancellation must NOT rewind GPU scan
    m.build(0,0);assert(m.m_gpu_visual_cursor==53);
    m.m_gpu_generation_cpu_radius=8;
    m.build(0,0);assert(m.m_gpu_visual_cursor==0);
    window=m.gpu_world_window(0,0);
    assert(m.m_gpu_visual_backlog.size()==Gpu_World_Streaming::requestedGpuSlots(window));
    m.m_load_radius=48;m.m_gpu_generation_cpu_radius=16;
    m.build(-21,19);
    window=m.gpu_world_window(-21,19);
    assert(m.m_gpu_visual_backlog.size()==Gpu_World_Streaming::requestedGpuSlots(window));
    assert(m.m_gpu_visual_backlog.size()>3000);
    std::cout<<"Stage210 GPU backlog: all far slots, late CPU retirement, prioritized view, independent cursor PASS\n";
}
'''.replace('__BUILDER__',builder)
# The production reset block ends before assignment of the CPU backlog.
with tempfile.TemporaryDirectory() as d:
    path=Path(d)
    (path/'test.cpp').write_text(program)
    subprocess.run(['g++','-std=c++20','-O2','-Wall','-Wextra','-pedantic','-pthread',
                    '-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root/'src'),
                    str(path/'test.cpp'),'-o',str(path/'test')],check=True)
    subprocess.run([str(path/'test')],check=True,timeout=30)
