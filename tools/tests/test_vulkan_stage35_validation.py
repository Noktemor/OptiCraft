#!/usr/bin/env python3
"""Production handoff/validation/pump bodies with mock backends and concurrent epoch reset.
Not a full Chunk_Manager or native Vulkan execution test.
"""
from pathlib import Path
import subprocess
import tempfile
root = Path(__file__).resolve().parents[2]
manager = (root / 'src/world/chunks/Chunk_Manager.cpp').read_text()
header = (root / 'src/world/chunks/Chunk_Manager.h').read_text()

def extract(text, start, end):
    a = text.index(start)
    return text[a:text.index(end, a)]

methods = extract(manager, 'void Chunk_Manager::publish_gpu_batch(', '\nvoid Chunk_Manager::disk_reader_loop()')
types = extract(header, '    struct Gpu_Column_Input {', '    struct Region_Prep_Job {')
pre = r'''
#include "world/generation/Gpu_Material_Result.h"
#include "world/generation/Gpu_Worldgen_Data.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include "world/generation/Gpu_Overlay_Reference.h"
#include <cstdlib>
#include <string_view>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <deque>
#include <iostream>
#include <latch>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#define OC_ZONE(x) ((void)0)
#define LOG_WARN(x) ((void)0)
#define LOG_INFO(x) ((void)0)
#define OPTICRAFT_VULKAN_GAME_MIRROR 1
namespace Config { constexpr int chunk_size=32,chunk_height=32,world_min_y=-256,world_max_y=1024; }
struct Block_Registry { static Block_Registry& get_instance(){static Block_Registry r;return r;} std::array<bool,65536> table{}; const bool* sky_transparent_table() const{return table.data();} std::array<uint8_t,65536> emission{};const uint8_t* light_emission_table()const{return emission.data();} };
struct Generation_Overlay { std::vector<uint32_t>& words; Generation_Overlay(int,int,int,std::vector<uint32_t>& out):words(out){out.clear();} };
struct MockChunk {int get_chunk_x() const{return 0;}int get_chunk_y() const{return 0;}int get_chunk_z() const{return 0;}};
struct World_Generator {
    struct Prepared_Column { bool adopted=false; };
    mutable int calls=0;
    mutable Gpu_Material_Result::Encoding encoding=Gpu_Material_Result::Encoding::Legacy32;
    bool reject=false, overlay_enabled=false;
    struct Dimension {bool has_sky_light=true,ground=true;} dim;
    std::array<int,1024> heights{};
    const Dimension& get_dimension()const{return dim;}
    const int* prepared_terrain_heights(const std::shared_ptr<Prepared_Column>&)const{return heights.data();}
    std::array<uint32_t,16384> base{};
    const uint32_t* resolved_gpu_base(const std::shared_ptr<Prepared_Column>&,size_t)const{return overlay_enabled?base.data():nullptr;}
    std::latch *entered=nullptr,*resume=nullptr;
    bool adopt_gpu_materials(const std::shared_ptr<Prepared_Column>& p,const std::vector<size_t>& indices,
        std::vector<uint32_t>&& words,Gpu_Material_Result::Encoding e) const {
        ++calls;encoding=e;assert(indices==std::vector<size_t>{0});assert(!words.empty());
        if(entered){entered->count_down();resume->wait();}
        if(reject)return false;
        p->adopted=true;return true;
    }
    bool adopt_gpu_base(const std::shared_ptr<Prepared_Column>& p,const std::vector<size_t>& indices,
        std::vector<uint32_t>&& words) const {
        return adopt_gpu_materials(p,indices,std::move(words),Gpu_Material_Result::Encoding::Packed16);
    }
};
void collect_generation_overlay(const World_Generator&,Generation_Overlay& o){o.words={5,0x80000077u,0x00010009u};}
struct Gpu_Worldgen {
    int polls=0;bool ready=true,ok=true;
    bool start(const World_Generator&,int,int,const std::array<Gpu_Material_Column,1024>&,const std::vector<int>&){return true;}
    bool poll(std::vector<uint32_t>& out,double& ms){++polls;if(!ready)return false;out={1,2};ms=1;return true;}
    bool enabled()const{return ok;} void abandon(){ok=false;}
};
namespace OptiCraft::Vulkan {
struct VulkanFrameRuntime{};
struct VulkanMaterialWorldgen:Gpu_Worldgen {
    explicit VulkanMaterialWorldgen(VulkanFrameRuntime&){}
    bool fail_overlay=false, corrupt=false;
    uint64_t base_ticket()const noexcept{return 42;}
    OverlayReference overlay_reference() const noexcept{return {{},123};}
    std::vector<uint32_t> overlay_out;
    bool start_overlay(const Gpu_Overlay_Work& w){
        if(fail_overlay)return false;
        overlay_out=w.base;overlay_out.resize(16384+8192+w.packet.tasks.size());
        size_t t=0;for(auto a:w.packet.tasks){
            overlay_out[16384+8192+t++]=Generation_Overlay_Packet::apply(std::span<const uint32_t>(w.packet.commands).subspan(a.begin,a.end-a.begin),overlay_out[a.group*2],overlay_out[a.group*2+1],overlay_out[16384+a.group]);
        }
        if(!w.sky_input.empty()){assert(Generation_Sky::valid_input(w.sky_input.size()));overlay_out.resize(overlay_out.size()+w.light_words(),1);}
        if(corrupt)overlay_out[999]^=1;
        return true;
    }
    bool poll(std::vector<uint32_t>& out,double& ms){if(overlay_out.empty())return Gpu_Worldgen::poll(out,ms);out=std::move(overlay_out);ms=1;return true;}
    bool start(const World_Generator&,int,int,const std::array<Gpu_Material_Column,1024>&,const std::vector<int>&,const Gpu_Base_Region&){return true;}
};
}
class Chunk_Manager {
public:
    struct Chunk_Build_Job { struct {int priority=0;} job;std::unique_ptr<MockChunk> chunk;std::shared_ptr<World_Generator::Prepared_Column> prepared;size_t prepared_index=0;std::vector<uint32_t> overlay_result;uint64_t overlay_edits=0;OptiCraft::Vulkan::OverlayReference overlay_reference;std::vector<uint32_t> overlay_sky;};
'''
post = r'''
    using Generation_Job=std::variant<int,Chunk_Build_Job>;
    struct Queue {std::vector<Generation_Job> jobs;void push(Generation_Job j,int){jobs.push_back(std::move(j));}} m_pending_jobs;
    std::atomic<size_t> m_pending_job_count{0},m_gpu_inflight{0};
    std::atomic<bool> m_gpu_disabled{false},m_vk_worldgen_ready{true};
    std::mutex m_job_mutex,m_gpu_queue_mutex;
    std::deque<Gpu_Batch> m_gpu_pending;
    std::optional<Gpu_Batch> m_gpu_active;
    std::deque<Gpu_Validation_Job> m_gpu_validation_pending;
    uint64_t m_gpu_validation_epoch=0,m_generation_id=1,m_gpu_completed_batches=0;
    bool m_stop_workers=false,m_gpu_force=false,m_vulkan_primary=true;
    int m_gpu_slow_batches=0;double m_gpu_total_ms=0;
    const World_Generator* m_world_generator=nullptr;
    std::unique_ptr<Gpu_Worldgen> m_gpu_worldgen;
    OptiCraft::Vulkan::VulkanFrameRuntime runtime;
    OptiCraft::Vulkan::VulkanFrameRuntime* m_vk_worldgen_runtime=&runtime;
    std::unique_ptr<OptiCraft::Vulkan::VulkanMaterialWorldgen> m_vk_worldgen;
    void wake_workers(){} // production wait predicate checked below
    void publish_gpu_batch(Gpu_Batch&&);void publish_gpu_batch_locked(Gpu_Batch&&);
    bool queue_gpu_validation(Gpu_Batch&&,std::vector<uint32_t>&&,Gpu_Material_Result::Encoding);
    void validate_gpu_batch(Gpu_Validation_Job&&,const World_Generator*);
    void clear_gpu_worldgen();void pump_gpu_worldgen();
    Gpu_Batch make(bool vk,bool base){
        Gpu_Batch b;b.generation_id=m_generation_id;b.gpu_base_voxels=base;b.dispatched_vulkan=vk;
        b.prepared=std::make_shared<World_Generator::Prepared_Column>();b.gpu_indices={0};
        b.builds.push_back({{},std::make_unique<MockChunk>(),b.prepared,0,{},0,{},{}});
        b.started=std::chrono::steady_clock::now();return b;
    }
    Gpu_Validation_Job pop(){auto j=std::move(m_gpu_validation_pending.front());m_gpu_validation_pending.pop_front();return j;}
};
'''
main = r'''
int main(){
    using E=Gpu_Material_Result::Encoding;
    World_Generator g;Chunk_Manager m;m.m_world_generator=&g;
    m.m_vk_worldgen=std::make_unique<OptiCraft::Vulkan::VulkanMaterialWorldgen>(m.runtime);
    m.m_gpu_worldgen=std::make_unique<Gpu_Worldgen>();
    // Both backend objects exist, but the active GL submission must be polled.
    m.m_gpu_active=m.make(false,false);m.m_gpu_inflight=1;
    auto p=m.m_gpu_active->prepared;m.pump_gpu_worldgen();
    assert(m.m_gpu_worldgen->polls==1&&m.m_vk_worldgen->polls==0);
    assert(!m.m_gpu_active&&m.m_gpu_validation_pending.size()==1&&m.m_gpu_inflight==1);
    assert(g.calls==0&&m.m_pending_jobs.jobs.empty()&&!p->adopted);
    // Second GPU submission can finish before the first CPU validation completes.
    m.m_gpu_active=m.make(true,true);m.m_gpu_inflight=2;
    auto p2=m.m_gpu_active->prepared;m.pump_gpu_worldgen();
    assert(m.m_gpu_validation_pending.size()==2&&m.m_gpu_inflight==2);
    auto first=m.pop();auto second=m.pop();
    m.validate_gpu_batch(std::move(first),&g);
    assert(g.encoding==E::Legacy32&&p->adopted&&m.m_gpu_inflight==1&&m.m_pending_job_count==1);
    g.reject=true;m.validate_gpu_batch(std::move(second),&g);
    assert(g.encoding==E::Packed16&&!p2->adopted&&m.m_gpu_disabled&&m.m_gpu_inflight==0&&m.m_pending_job_count==2);
    // In-flight validation across reset may neither publish nor disable/debit the new epoch.
    m.m_gpu_disabled=false;m.m_gpu_inflight=1;
    assert(m.queue_gpu_validation(m.make(true,true),{1},E::Packed16));
    auto old=m.pop();std::latch entered(1),resume(1);g.entered=&entered;g.resume=&resume;
    std::thread t([&]{m.validate_gpu_batch(std::move(old),&g);});entered.wait();
    m.clear_gpu_worldgen();m.m_gpu_inflight=1;
    resume.count_down();t.join();
    assert(m.m_gpu_inflight==1&&!m.m_gpu_disabled&&m.m_pending_job_count==2);
    g.entered=nullptr;g.resume=nullptr;g.reject=false;
    // A stale enqueue must not consume the caller's batch.
    auto stale=m.make(false,false);stale.generation_id=0;
    assert(!m.queue_gpu_validation(std::move(stale),{1},E::Legacy32)&&stale.builds.size()==1);
    // Shutdown after dequeue drops results while still retiring the credit.
    assert(m.queue_gpu_validation(m.make(false,false),{1},E::Legacy32));auto shutdown=m.pop();
    m.m_stop_workers=true;m.validate_gpu_batch(std::move(shutdown),&g);
    assert(m.m_gpu_inflight==0&&m.m_pending_job_count==2);
    m.m_stop_workers=false;m.m_gpu_inflight=1;
    assert(m.queue_gpu_validation(m.make(false,false),{1},E::Legacy32));m.clear_gpu_worldgen();
    assert(m.m_gpu_inflight==0&&m.m_gpu_validation_pending.empty());
    // Overlay follows accepted base and uses the same admission credit.
    g.overlay_enabled=true;m.m_vk_worldgen=std::make_unique<OptiCraft::Vulkan::VulkanMaterialWorldgen>(m.runtime);
    auto exercise=[&](bool corrupt,bool fail,bool sky){
        m.m_gpu_inflight=1;m.m_gpu_disabled=false;m.m_vk_worldgen->corrupt=corrupt;m.m_vk_worldgen->fail_overlay=fail;
        g.base[0]=sky?0xffffu:0u;
        Block_Registry::get_instance().emission[5]=(!corrupt&&!fail&&!sky)?14:0;
        const auto n=m.m_pending_job_count.load();
        auto batch=m.make(true,true);batch.gpu_base_ticket=42;
        std::vector<uint32_t> original(16384);original[3]=0xffffu;original[16383]=0xffff0000u;
        assert(m.queue_gpu_validation(std::move(batch),std::move(original),E::Packed16));
        m.validate_gpu_batch(m.pop(),&g);
        if(!sky){
            assert(m.m_gpu_pending.size()==1&&m.m_gpu_inflight==1&&m.m_pending_job_count==n);
            const auto& reuse=m.m_gpu_pending.front().overlay->reuse;
            assert(reuse.ticket==42&&reuse.level==0&&reuse.repair_count==2&&reuse.repairs[0]==3&&reuse.repairs[1]==16383);
            m.pump_gpu_worldgen();
            if(!fail){assert(m.m_gpu_active&&m.m_gpu_inflight==1);m.pump_gpu_worldgen();assert(m.m_gpu_validation_pending.size()==1);m.validate_gpu_batch(m.pop(),&g);}
        }
        assert(m.m_gpu_inflight==0&&m.m_pending_job_count==n+1&&!m.m_gpu_disabled);
        auto& b=std::get<Chunk_Manager::Chunk_Build_Job>(m.m_pending_jobs.jobs.back());
        if(!corrupt&&!fail&&!sky){assert(b.overlay_reference.ticket==123&&b.overlay_edits==3&&b.overlay_result[0]==(5u|(9u<<16))&&b.overlay_result[16384]==119&&b.overlay_sky.size()==1024+2*8192&&b.overlay_sky[0]==1);}
        else assert(b.overlay_result.empty()&&b.overlay_sky.empty()&&!b.overlay_reference.ticket);
    };
    exercise(false,false,false);exercise(true,false,false);exercise(false,true,false);exercise(false,false,true);
    std::cout<<"Stage39 overlay handoff: verified adoption, corruption, submission failure and sky fallback PASS\n";
    std::cout<<"Stage35 production handoff: backend selection, two credits, parity fallback, concurrent epoch reset, shutdown PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    f=Path(d)/'validation.cpp';f.write_text(pre+types+post+methods+main)
    exe=Path(d)/'validation'
    subprocess.run(['g++','-DOPTICRAFT_WORLDGEN_PARITY_AUDIT=1','-std=c++20','-Wall','-Wextra','-Werror','-pthread','-fsanitize=undefined','-I',str(root/'src'),str(f),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
pump=extract(manager,'void Chunk_Manager::pump_gpu_worldgen()','\nvoid Chunk_Manager::disk_reader_loop()')
worker=extract(manager,'void Chunk_Manager::worker_loop(bool mesh_dedicated)','// Cache eviction or a concurrent cache reset')
assert 'adopt_gpu_' not in pump and 'queue_gpu_validation(std::move(*m_gpu_active)' in pump
assert 'if (mesh_dedicated) return m_pending_mesh_count.load() > 0;' in worker
assert 'if (!m_gpu_validation_pending.empty()) return true;' in worker
assert 'validate_gpu_batch(std::move(*gpu_validation), generator)' in worker
assert 'm_gpu_inflight.fetch_sub(m_gpu_validation_pending.size())' in manager
print('Worker scheduling source contracts PASS')
