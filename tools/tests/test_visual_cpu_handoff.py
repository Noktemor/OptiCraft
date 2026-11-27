#!/usr/bin/env python3
"""Stage208: compile the actual Chunk_Manager::unload_distant with small world mocks.
Validate GPU-only handoff after shrinking the ordinary render radius.
"""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
source=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
a=source.index('void Chunk_Manager::unload_distant(')
b=source.index('\nvoid Chunk_Manager::update_player_position(',a)
function=source[a:b]
assert 'Gpu_Visual_Cpu_Retirement::eligible' in function
assert 'm_gpu_cpu_handoff_dirty' in function
stub=r'''
#include "world/chunks/Gpu_Visual_Cpu_Retirement.h"
#include "world/chunks/Gpu_World_Distances.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <tuple>
#include <vector>
#include <string>
#define OC_ZONE(x) ((void)0)
namespace glm { struct ivec3 {int x=0,y=0,z=0;}; }
struct Chunk {bool modified=false; bool is_modified()const{return modified;}};
using Chunk_Ptr=std::shared_ptr<Chunk>;
struct Region_File {
    using Key=std::tuple<int,int,int>;
    std::map<Key,bool> saved;
    static std::shared_ptr<Region_File> global;
    static std::shared_ptr<Region_File> get(const std::string&){return global;}
};
std::shared_ptr<Region_File> Region_File::global=std::make_shared<Region_File>();
struct Chunk_IO {
    bool has_saved(const std::shared_ptr<Region_File>& r,const Region_File::Key& k)const{
        return r->saved.count(k)>0;
    }
};
struct World_File {std::string get_region_path(const std::string&)const{return "world";}};
struct Table {
    std::map<std::tuple<int,int,int>,Chunk_Ptr> chunks;
    size_t size()const{return chunks.size();}
    template<class F>void for_each(F&& f)const{
        for(const auto& [key,value]:chunks){auto[x,y,z]=key;f(glm::ivec3{x,y,z},value);}
    }
};
struct Chunk_Manager {
    Table m_chunks;
    std::shared_ptr<Chunk_IO> m_chunk_io=std::make_shared<Chunk_IO>();
    World_File m_world_file;std::string m_generation_folder;
    bool m_vulkan_primary=true,m_promotion_tracking_safe=true,m_promotion_storage_bound=true;
    bool m_unload_backlog=false,m_gpu_cpu_handoff_dirty=false,m_load_backlog=false;
    uint64_t m_column_backlog_generation=27;
    int m_vertical_half=4,m_vertical_normal=4,m_player_chunk_y=0;
    int m_cpu_radius=4;
    bool producerAvailable=true;
    int unloaded=0;
    std::function<bool()> m_gpu_generation_producer=[](){return true;};
    Gpu_World_Streaming::Window gpu_world_window()const{return {0,0,0,48,4,m_cpu_radius};}
    bool gpu_generation_candidate(const glm::ivec3& p)const{
        return Gpu_World_Streaming::candidate(gpu_world_window(),p.x,p.y,p.z);
    }
    void unload_chunk(int x,int y,int z){assert(m_chunks.chunks.erase({x,y,z})==1);++unloaded;}
    void unload_distant(int center_cx,int center_cz,int max_distance);
};
'''.replace('#include <string>','#include <string>\n#include <functional>')
post=r'''
int main(){
    Chunk_Manager mgr;
    for(int x=-24;x<=24;++x)for(int z=-24;z<=24;++z){
        auto c=std::make_shared<Chunk>();
        c->modified=(x==22&&z==0);
        mgr.m_chunks.chunks[{x,0,z}]=c;
    }
    Region_File::global->saved[{23,0,0}]=true;
    const auto initial=mgr.m_chunks.size();
    for(int step=0;step<200 && (step==0 || mgr.m_unload_backlog);++step)
        mgr.unload_distant(0,0,48);
    assert(!mgr.m_unload_backlog);
    assert(mgr.m_load_backlog && mgr.m_column_backlog_generation==0);
    size_t kept=0;
    for(const auto& [key,value]:mgr.m_chunks.chunks){
        const auto[x,y,z]=key;
        assert(std::max(std::abs(x),std::abs(z))<=5 ||
               (x==22 && z==0) || (x==23 && z==0));
        ++kept;
    }
    assert(mgr.m_chunks.chunks.count({22,0,0}));
    assert(mgr.m_chunks.chunks.count({23,0,0}));
    assert(mgr.m_chunks.chunks.count({4,0,0}));
    assert(!mgr.m_chunks.chunks.count({7,0,0}));
    assert(initial==kept+mgr.unloaded);
    Chunk_Manager unsupported;
    unsupported.m_gpu_generation_producer={};
    unsupported.m_chunks.chunks[{20,0,0}]=std::make_shared<Chunk>();
    unsupported.unload_distant(0,0,48);
    assert(unsupported.m_chunks.size()==1); // No GPU producer: no handoff.
    std::cout << "Stage208 CPU-to-GPU visual ring retirement: PASS (" << mgr.unloaded << " chunks)\n";
}
'''
with tempfile.TemporaryDirectory() as t:
    src=Path(t)/'test.cpp'
    src.write_text(stub+'\n'+function+'\n'+post)
    binary=Path(t)/'run'
    subprocess.run(['g++','-std=c++20','-O1','-fsanitize=undefined','-fno-sanitize-recover=all',
                    '-I',str(root/'src'),str(src),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
