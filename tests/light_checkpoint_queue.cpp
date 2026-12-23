// Exercise the actual owner scheduling bodies with a fake, nonblocking IO sink.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <list>
#include <iostream>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include "utils/configs/Config_World.h"
#include "world/lighting/Light_Local_Readiness.h"
namespace glm {struct ivec3{int x=0,y=0,z=0;bool operator==(const ivec3&)const=default;};}
struct Chunk_Key_Hash {size_t operator()(glm::ivec3 p)const noexcept {return uint32_t(p.x)*0x9e3779b1u ^ uint32_t(p.y)*0x85ebca6bu ^ uint32_t(p.z)*0xc2b2ae35u;}};
namespace Light_Save_Certificate {
inline constexpr uint8_t block_saved=1,sky_saved=2,pending=0xff;
struct Receipt{std::atomic<uint8_t> channels{pending};};
using Receipt_Ptr=std::shared_ptr<Receipt>;
struct Halo{};struct Snapshot{std::shared_ptr<Halo> halo;};using Snapshot_Ptr=std::shared_ptr<const Snapshot>;
}
namespace Mesh_Trace {inline bool on(){return false;}template<class P>void point(const char*,const P&,int64_t=0,int64_t=0,int64_t=0){}}
struct Chunk {glm::ivec3 p{};bool has_halo=false,modified=false;uint64_t instance=1,blocks=1,dirty=1;uint64_t get_instance_id()const{return instance;}uint64_t get_blocks_version()const{return blocks;}uint64_t get_dirty_epoch()const{return dirty;}int get_chunk_x()const{return p.x;}int get_chunk_y()const{return p.y;}int get_chunk_z()const{return p.z;}bool needs_work_snapshot()const{return modified;}};
struct World_Generator {struct Dimension{bool has_sky_light=true;} dim;const Dimension& get_dimension()const{return dim;}};
struct Fake_Region{};
struct Fake_World_File{std::shared_ptr<Fake_Region> open_region(int){return std::make_shared<Fake_Region>();}};
struct Fake_IO {
    Light_Save_Certificate::Snapshot_Ptr snapshot;
    Light_Save_Certificate::Receipt_Ptr receipt;
    bool accept=true;unsigned submissions=0;
    bool enqueue_light_checkpoint(std::shared_ptr<Fake_Region>,Light_Save_Certificate::Snapshot_Ptr s,Light_Save_Certificate::Receipt_Ptr r){if(!accept||snapshot)return false;snapshot=std::move(s);receipt=std::move(r);++submissions;return true;}
    void complete(uint8_t mask){receipt->channels.store(mask,std::memory_order_release);snapshot.reset();receipt.reset();}
};
struct Chunk_Manager {
    World_Generator gen;World_Generator* m_world_generator=&gen;Fake_World_File m_world_file;std::shared_ptr<Fake_Region> m_gpu_persistence_region=std::make_shared<Fake_Region>();Fake_IO io;Fake_IO* m_chunk_io=&io;int m_generation_folder=0;bool capture=false;
    std::unordered_map<glm::ivec3,Chunk,Chunk_Key_Hash> chunks;
    Chunk* get_chunk(int x,int y,int z){auto it=chunks.find({x,y,z});return it==chunks.end()?nullptr:&it->second;}
    bool capture_active()const{return capture;}
};
struct Light_System {
    Chunk_Manager& owner;
    using Checkpoint_Clock=std::chrono::steady_clock;
    mutable std::weak_ptr<const Light_Save_Certificate::Halo> m_save_halo;
    struct Checkpoint_Request {
        glm::ivec3 key;
        Checkpoint_Clock::time_point ready;
        uint8_t attempts=0;
    };
    struct Checkpoint_In_Flight {
        glm::ivec3 key;
        uint8_t required;
        Light_Save_Certificate::Receipt_Ptr receipt;
        uint8_t attempts=0;
        uint64_t instance=0,blocks=0,dirty=0;
    };
    std::optional<Checkpoint_In_Flight> m_light_checkpoint_inflight;
    std::list<Checkpoint_Request> m_light_checkpoint_queue;
    std::unordered_map<glm::ivec3,std::list<Checkpoint_Request>::iterator,Chunk_Key_Hash> m_light_checkpoint_pending;
    void queue_light_checkpoint(glm::ivec3 position,Checkpoint_Clock::time_point ready,uint8_t attempts=0) noexcept;
    void note_light_checkpoint(glm::ivec3) noexcept;
    bool checkpoint_before_unload(const Chunk&,bool queued=false) noexcept;
    void advance_light_checkpoints(Checkpoint_Clock::time_point);
    Light_Local_Readiness::Pair local{};
    Light_Local_Readiness::Pair checkpoint_readiness(glm::ivec3)const noexcept{return local;}
    mutable unsigned probes=0;
    Light_Save_Certificate::Snapshot_Ptr capture_save_light(const Chunk& c,bool)const{++probes;if(!c.has_halo)return {};auto s=std::make_shared<Light_Save_Certificate::Snapshot>();s->halo=std::make_shared<Light_Save_Certificate::Halo>();m_save_halo=s->halo;return s;}
    void tick(){advance_light_checkpoints(Checkpoint_Clock::now());}
    void expire(){for(auto& r:m_light_checkpoint_queue)r.ready={};}
};
#include "checkpoint_queue.inc"
int main(){
    using namespace Light_Save_Certificate;using Clock=Light_System::Checkpoint_Clock;
    unsigned n=0,fail=0;auto check=[&](bool ok,const char* msg){++n;fail+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';};
    Chunk_Manager m;Light_System l{m};const glm::ivec3 a{0,1,0},b{1,1,0},c{2,1,0};m.chunks[a]={a,false};m.chunks[b]={b,true};m.chunks[c]={c,true};
    l.note_light_checkpoint(a);l.note_light_checkpoint(a);l.note_light_checkpoint(b);
    check(l.m_light_checkpoint_queue.size()==2,"duplicate requests coalesce");
    l.note_light_checkpoint({0,Config::world_min_chunk_y,0});l.note_light_checkpoint({0,Config::world_max_chunk_y,0});
    check(l.m_light_checkpoint_queue.size()==4,"clipped world edges are eligible");
    l.note_light_checkpoint({0,Config::world_min_chunk_y-1,0});l.note_light_checkpoint({0,Config::world_max_chunk_y+1,0});
    check(l.m_light_checkpoint_queue.size()==4,"out-of-world coordinates rejected");
    l.tick();check(m.io.submissions==1&&l.m_light_checkpoint_inflight->key==b&&l.m_light_checkpoint_pending.contains(a),"missing halo deferred, ready neighbour not starved");
    l.note_light_checkpoint(c);l.tick();check(m.io.submissions==1,"only one outstanding checkpoint");
    m.io.complete(block_saved);l.tick();check(l.m_light_checkpoint_pending.contains(b),"partial receipt requeues missing sky");
    check(m.io.submissions==2&&l.m_light_checkpoint_inflight->key==c,"partial retry does not starve other requests");
    l.note_light_checkpoint(c);m.io.complete(block_saved|sky_saved);l.tick();check(m.io.submissions==3&&l.m_light_checkpoint_inflight->key==c,"edit while in flight stays queued");
    m.io.complete(block_saved|sky_saved);l.tick();check(!l.m_light_checkpoint_pending.contains(c)&&!l.m_light_checkpoint_inflight,"complete receipt retires clean target");
    m.chunks[a].has_halo=true;l.expire();m.io.accept=false;
    const auto probes_before_rejection=l.probes;
    l.tick();
    check(l.probes==probes_before_rejection+1,"a rejected write still consumes the single capture budget");
    check(l.m_light_checkpoint_pending.contains(a)&&l.m_light_checkpoint_pending.contains(b),"enqueue backpressure retains requests");
    m.io.accept=true;l.expire();m.capture=true;l.tick();check(!l.m_light_checkpoint_inflight,"capture pauses new checkpoint submission");m.capture=false;
    l.advance_light_checkpoints(Clock::now()-std::chrono::seconds(1));check(!l.m_light_checkpoint_inflight,"expired tick budget defers capture");
    l.tick();check(l.m_light_checkpoint_inflight.has_value(),"deferred request retried");
    const auto k=l.m_light_checkpoint_inflight->key;m.chunks.erase(k);m.io.complete(0);l.tick();check(!l.m_light_checkpoint_pending.contains(k),"evicted target does not retry forever");
    if(l.m_light_checkpoint_inflight){m.io.complete(block_saved|sky_saved);l.tick();}
    {
        Chunk_Manager test;Light_System q{test};test.chunks[b]={b,true};
        q.note_light_checkpoint(b);
        for(int i=0;i<25;++i){q.expire();q.tick();if(test.io.snapshot)test.io.complete(block_saved);}
        check(test.io.submissions==4&&q.m_light_checkpoint_queue.empty(),"permanently incomplete sky stops recapturing");
        q.note_light_checkpoint(b);q.tick();check(test.io.submissions==5,"new edit rearms exhausted target");
        test.io.complete(0);q.tick();q.note_light_checkpoint(b);q.tick();
        check(test.io.submissions==6&&q.m_light_checkpoint_inflight->attempts==0,"fresh edit cancels old backoff");
        test.io.complete(block_saved|sky_saved);q.tick();test.chunks[a]={a,false};
        q.note_light_checkpoint(a);const auto before=q.probes;
        for(int i=0;i<30;++i){q.expire();q.tick();}
        check(q.probes-before==4&&q.m_light_checkpoint_queue.empty(),"unavailable capture retires after bounded probes");
    }
    {
        Chunk_Manager test;Light_System q{test};test.chunks[b]={b,true};
        q.note_light_checkpoint(b);q.tick();
        check(q.m_light_checkpoint_inflight&&q.m_light_checkpoint_inflight->blocks==1,"receipt bound to submitted block revision");
        // Simulate a changed revision even if its dirty note was evicted
        // by the optional queue capacity before the writer replied.
        ++test.chunks[b].blocks;++test.chunks[b].dirty;
        test.io.complete(block_saved|sky_saved);q.tick();
        check(test.io.submissions==2&&q.m_light_checkpoint_inflight&&q.m_light_checkpoint_inflight->blocks==2,
            "durable old receipt re-arms current block/light revision");
        ++test.chunks[b].instance;
        test.io.complete(block_saved|sky_saved);q.tick();
        check(test.io.submissions==3&&q.m_light_checkpoint_inflight&&q.m_light_checkpoint_inflight->instance==2,
            "same coordinate new instance cannot consume old ready receipt");
        test.io.complete(block_saved|sky_saved);q.tick();
        check(!q.m_light_checkpoint_inflight&&q.m_light_checkpoint_queue.empty(),"matching current receipt retires target");
    }
    {
        using S=Light_Local_Readiness::State;
        Chunk_Manager test;Light_System q{test};test.chunks[b]={b,true};
        q.local={S::Pending,S::Pending};q.note_light_checkpoint(b);q.tick();
        check(!test.io.submissions&&q.m_light_checkpoint_pending.contains(b),"known pending both channels deferred without capture");
        q.local={S::Pending,S::Ready};q.expire();q.tick();
        check(test.io.submissions==1&&q.m_light_checkpoint_inflight,"ready sky proceeds despite pending block");
        test.io.complete(block_saved|sky_saved);q.tick();
        q.local={S::Unknown,S::Unknown};q.note_light_checkpoint(b);q.tick();
        check(test.io.submissions==2,"unknown locality retains exact writer proof");
        test.io.complete(block_saved|sky_saved);q.tick();
    }
    // Capacity remains bounded under exploration.
    for(int i=0;i<3000;++i)l.note_light_checkpoint({100+i,1,100});
    check(l.m_light_checkpoint_queue.size()==2048&&l.m_light_checkpoint_pending.size()==2048,"queue bounded under exploration");
    check(l.m_light_checkpoint_pending.contains({3099,1,100}),"fresh edit admitted at capacity");
    std::cout<<"RESULT "<<n-fail<<'/'<<n<<" passed\n";return fail!=0;
}
