// Harness compiles the exact Chunk_Manager::relight_block_light_new_chunks body
// from the selected source tree, with a minimal chunk/registry stand-in.
#include <algorithm>
#include <deque>
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#define OC_ZONE(...) ((void)0)
#include <utility>
#include <vector>
#include <cmath>
#include "world/lighting/Light_Block_Wave.h"
#if __has_include("world/chunks/Resumable_Light_BFS.h")
#include "world/chunks/Resumable_Light_BFS.h"
#if __has_include("world/lighting/Light_Row_Frontier.h")
#include "world/lighting/Light_Row_Frontier.h"
#define ROW_LIGHT 1
#endif
#define RESUMABLE_LIGHT 1
#endif
namespace glm {
struct ivec3 {
    int x=0,y=0,z=0;
    constexpr ivec3()=default;
    constexpr explicit ivec3(int v):x(v),y(v),z(v){}
    constexpr ivec3(int a,int b,int c):x(a),y(b),z(c){}
    bool operator==(const ivec3&)const=default;
};
}
struct Hash {size_t operator()(glm::ivec3 p)const noexcept {return (uint64_t(uint32_t(p.x))*0x9e3779b1u) ^ (uint64_t(uint32_t(p.y))*0xc2b2ae35u) ^ uint32_t(p.z);}};
using Block_ID = uint8_t;
static constexpr int N=32;
namespace Config {constexpr int chunk_size=32,chunk_height=32;}
static constexpr int dxyz[6][3]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
static constexpr int k_dx6[6]={1,-1,0,0,0,0};
static constexpr int k_dy6[6]={0,0,1,-1,0,0};
static constexpr int k_dz6[6]={0,0,0,0,1,-1};
struct Chunk {
    std::array<uint8_t,N*N*N> blocks{},lights{};
    int dirtied=0;
    bool worker_local_ready=false;
    bool take_worker_local_light_ready(){return std::exchange(worker_local_ready,false);}
    static int index(int x,int y,int z){return (y*N+z)*N+x;}
    uint8_t get_block(int x,int y,int z)const {return blocks[index(x,y,z)];}
    uint8_t get_light(int x,int y,int z)const {return lights[index(x,y,z)];}
    void set_light(int x,int y,int z,uint8_t v) {lights[index(x,y,z)]=v;if(constant_hint!=v)constant_hint=-1;}
    int constant_block_level()const {return constant_hint;}
    int constant_hint=-1;
    void read_light_row(int y,int z,Block_ID* ids,uint8_t* levels)const {
        std::copy_n(blocks.data()+index(0,y,z),32,ids);
        std::copy_n(lights.data()+index(0,y,z),32,levels);
    }
    void mark_light_dirty(){++dirtied;}
    void compact_light() {}
};
struct Block_Registry {
    static Block_Registry& get_instance(){static Block_Registry r;return r;}
    const uint8_t* light_emission_table()const{return emit.data();}
    const bool* sky_transparent_table()const{return transparent.data();}
    Block_Registry(){emit[2]=15;emit[3]=9;transparent[0]=true;transparent[2]=false;}
    std::array<uint8_t,256> emit{};
    std::array<bool,256> transparent{};
};
struct Light_Dirty_Set {
    std::unordered_set<glm::ivec3,Hash> chunks;
    void note(int cx,int cy,int cz,int lx,int ly,int lz){
        chunks.insert({cx,cy,cz});
        if(lx==0)chunks.insert({cx-1,cy,cz}); if(lx==31)chunks.insert({cx+1,cy,cz});
        if(ly==0)chunks.insert({cx,cy-1,cz}); if(ly==31)chunks.insert({cx,cy+1,cz});
        if(lz==0)chunks.insert({cx,cy,cz-1}); if(lz==31)chunks.insert({cx,cy,cz+1});
    }
};
struct Voxel_Cursor{int cx,cy,cz,lx,ly,lz;Chunk* chunk;};
static uint16_t light_source_index(int lx,int ly,int lz){return static_cast<uint16_t>((ly*32+lz)*32+lx);}
static glm::ivec3 light_source_local(uint16_t i){return {i%32,i/1024,(i/32)%32};}
static glm::ivec3 light_source_world(int cx,int cy,int cz,uint16_t i){auto p=light_source_local(i);return {cx*32+p.x,cy*32+p.y,cz*32+p.z};}
namespace Generation_Light_Propagation {
    bool can_cross(uint8_t a,uint8_t b){return a>1 && unsigned(a)>unsigned(b)+1;}
    template<class F>void for_each_face_pair(unsigned face,F&& visit){
        const size_t axis=face/2u,side=(face&1u)?31u:0u;
        for(size_t a=0;a<32;++a)for(size_t b=0;b<32;++b){
            const size_t x=axis==0?side:a,y=axis==1?side:(axis==0?a:b),z=axis==2?side:b;
            const size_t i=y*1024+z*32+x,stride=axis==0?1u:axis==1?1024u:32u;
            visit(i,(face&1u)?i-31*stride:i+31*stride);
        }
    }
}
struct Chunk_Manager {
    void note_light_checkpoint(glm::ivec3) noexcept {}
    std::unordered_map<glm::ivec3,std::unique_ptr<Chunk>,Hash> m_chunks;
    std::unordered_map<glm::ivec3,std::vector<uint16_t>,Hash> m_light_sources;
    std::deque<glm::ivec3> m_chunks_pending_block_light;
    struct {bool pending=false;bool empty()const{return !pending;}} m_local_block_light;
#if RESUMABLE_LIGHT
#if ROW_LIGHT
    Light_Row_Frontier m_block_light_frontier;
#else
    Resumable_Light_BFS m_block_light_frontier;
#endif
    struct Block_Light_Seed_Progress {
        glm::ivec3 chunk{0};size_t source_cursor=0;unsigned face=0;size_t face_cursor=0;bool sources_done=false;
    };
    std::optional<Block_Light_Seed_Progress> m_block_light_seed_progress;
#endif
    size_t block_reads=0;
    Chunk* get_chunk(int cx,int cy,int cz){auto i=m_chunks.find({cx,cy,cz});return i==m_chunks.end()?nullptr:i->second.get();}
    void load(glm::ivec3 pos){m_chunks[pos]=std::make_unique<Chunk>();m_chunks_pending_block_light.push_back(pos);}
    void relight_block_light_new_chunks(size_t max_chunks=8);
};
static Voxel_Cursor step_cursor(const Voxel_Cursor& c,int dx,int dy,int dz,Chunk_Manager& mgr){
    auto to=c;to.lx+=dx;to.ly+=dy;to.lz+=dz;bool cross=false;
    if(to.lx<0){to.lx+=32;--to.cx;cross=true;}else if(to.lx>=32){to.lx-=32;++to.cx;cross=true;}
    if(to.ly<0){to.ly+=32;--to.cy;cross=true;}else if(to.ly>=32){to.ly-=32;++to.cy;cross=true;}
    if(to.lz<0){to.lz+=32;--to.cz;cross=true;}else if(to.lz>=32){to.lz-=32;++to.cz;cross=true;}
    to.chunk=cross?mgr.get_chunk(to.cx,to.cy,to.cz):c.chunk;return to;
}
struct Light_BFS_Node{Voxel_Cursor at;uint8_t level;};
template<class T>struct Flat_Queue{
    std::vector<T> data;size_t head=0;
    bool empty()const{return head>=data.size();}
    void push(T t){data.push_back(std::move(t));}
    T front()const{return data[head];}
    void pop(){++head;}
};
template<class Callback>static void run_block_light_bfs(Chunk_Manager& mgr,Flat_Queue<Light_BFS_Node>& queue,Callback on_set){
    const bool* transparent=Block_Registry::get_instance().sky_transparent_table();
    while(!queue.empty()){
        auto node=queue.front();queue.pop();if(node.level<=1)continue;
        for(int d=0;d<6;++d){
            auto nc=step_cursor(node.at,k_dx6[d],k_dy6[d],k_dz6[d],mgr);
            if(!nc.chunk)continue;
            if(!transparent[nc.chunk->get_block(nc.lx,nc.ly,nc.lz)])continue;
            uint8_t next=node.level-1;
            if(next<=nc.chunk->get_light(nc.lx,nc.ly,nc.lz))continue;
            nc.chunk->set_light(nc.lx,nc.ly,nc.lz,next);on_set(nc);queue.push({nc,next});
        }
    }
}
#include "light_body.inc"

int total=0,ok=0;
void check(bool v,const char* name){++total;ok+=v;std::cout<<(v?"PASS ":"FAIL ")<<name<<'\n';}
static Chunk_Manager setup(bool many_emitters){
    Chunk_Manager w;w.load({0,0,0});w.load({1,0,0});
    auto* left=w.get_chunk(0,0,0);
    if(many_emitters){
        for(int i=0;i<25000;++i){left->blocks[i]=2;w.m_light_sources[{0,0,0}].push_back(i);}
    } else {
        left->blocks[Chunk::index(30,16,16)]=2;
        w.m_light_sources[{0,0,0}].push_back(light_source_index(30,16,16));
    }
    return w;
}
void run_until_done(Chunk_Manager& w,size_t max_calls=10000){
    for(size_t i=0;i<max_calls;++i){
        w.relight_block_light_new_chunks(2);
#ifdef RESUMABLE_LIGHT
        if(w.m_block_light_frontier.empty() && !w.m_block_light_seed_progress && w.m_chunks_pending_block_light.empty())return;
#else
        if(w.m_chunks_pending_block_light.empty())return;
#endif
    }
    check(false,"eventual completion within limit");
}
// Independent scalar multi-source reference, not the extracted arrival routine.
void scalar_reference(Chunk_Manager& w){
    Flat_Queue<Light_BFS_Node> q;
    auto& reg=Block_Registry::get_instance();
    for(auto& [p,c]:w.m_chunks){
        c->lights.fill(0);
        for(int i=0;i<32768;++i){const uint8_t l=reg.emit[c->blocks[i]];if(!l)continue;
            auto v=light_source_local(uint16_t(i));c->lights[i]=l;q.push({{p.x,p.y,p.z,v.x,v.y,v.z,c.get()},l});}
    }
    run_block_light_bfs(w,q,[](auto){});
}
int main(){
    auto small=setup(false);run_until_done(small);
    check(small.get_chunk(0,0,0)->get_light(30,16,16)==15,"emitter obtains level 15");
    check(small.get_chunk(1,0,0)->get_light(0,16,16)==13,"cross-chunk propagation level");
    check(small.get_chunk(1,0,0)->get_light(1,16,16)==12,"propagation beyond seam");
    check(small.get_chunk(1,0,0)->dirtied>0,"neighbour remesh invalidated");
    auto big=setup(true);
    auto begin=std::chrono::steady_clock::now();big.relight_block_light_new_chunks(1);
    double first_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
    auto& left=*big.get_chunk(0,0,0);
    size_t lit=0;for(size_t i=0;i<25000;++i)if(left.lights[i]==15)++lit;
    std::cout<<"BENCH first_frame_ms="<<first_ms<<" emitters_processed="<<lit<<" /25000\n";
    check(lit<=4096,"bounded initial emitter scan");
    run_until_done(big);
    size_t lit_final=0;for(size_t i=0;i<25000;++i)if(left.lights[i]==15)++lit_final;
    check(lit_final==25000,"all light sources eventually processed");
    check(big.get_chunk(1,0,0)!=nullptr,"neighbour retained");
#ifdef RESUMABLE_LIGHT
    // Deferred nodes must never store Chunk* pointers across frame boundaries.
    Resumable_Light_BFS q;
    q.push({0,0,0,42,15});
    auto another=std::make_unique<Chunk>();
    auto* stale=another.get();another.reset();
    size_t nodes=q.drain(20,std::chrono::steady_clock::now()+std::chrono::milliseconds(10),
        [&](const auto& node,auto&&){check(node.voxel==42 && node.level==15,"queued node stores values, not dangling pointers");});
    check(nodes==1 && q.empty(),"queue drained and compacted");
    q.push({1,2,3,0,4});q.clear();check(q.empty(),"pending nodes reset on world change");
#else
    check(false,"queued node stores values, not dangling pointers");
    check(false,"queue drained and compacted");
    check(false,"pending nodes reset on world change");
#endif
    Chunk_Manager complex;
    for(int x=-1;x<=1;++x)for(int z=-1;z<=1;++z)complex.load({x,0,z});
    uint32_t random=0x12345678u;
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk* c=complex.get_chunk(cx,0,cz);
        for(int i=0;i<32768;++i){
            random ^=random<<13;random ^=random>>17;random ^=random<<5;
            if((random%11)==0)c->blocks[i]=1;
        }
        for(int k=0;k<24;++k){
            random ^=random<<13;random ^=random>>17;random ^=random<<5;
            uint16_t index=static_cast<uint16_t>(random%32768);
            c->blocks[index]=2;complex.m_light_sources[{cx,0,cz}].push_back(index);
        }
    }
    auto complex_start=std::chrono::steady_clock::now();
    run_until_done(complex);
    std::cout<<"BENCH complex_ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-complex_start).count()<<'\n';
    uint64_t hash=1469598103934665603ull;
    size_t reached=0;
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        for(const auto value:complex.get_chunk(cx,0,cz)->lights){
            hash=(hash^value)*1099511628211ull;
            reached+=(value!=0);
        }
    }
    std::cout<<"LIGHT_FIELD_HASH "<<hash<<" lit_voxels="<<reached<<'\n';
    check(reached>15000,"complex nine-chunk lighting converged");
    // Re-run the exact production seam reconciliation with precomputed local
    // fixed points and no per-emitter seed pass, including negative chunk keys.
    Chunk_Manager cached;
    const auto& reg=Block_Registry::get_instance();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        cached.load({cx,0,cz});auto* c=cached.get_chunk(cx,0,cz);c->blocks=complex.get_chunk(cx,0,cz)->blocks;
        cached.m_light_sources[{cx,0,cz}]=complex.m_light_sources[{cx,0,cz}];
        Light_Block_Wave wave(N,N,N);
        for(size_t i=0;i<c->blocks.size();++i){const auto id=c->blocks[i];
            if(reg.transparent[id])wave.transparent(i%N,i/(N*N),i/N%N);
            if(reg.emit[id])wave.seed_index(i,reg.emit[id]);}
        while(!wave.done())wave.advance(4096,c->lights.data());
        c->worker_local_ready=true;
    }
    auto cached_start=std::chrono::steady_clock::now();
    run_until_done(cached);
    std::cout<<"BENCH cached_ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-cached_start).count()<<'\n';
    bool matches=true,consumed=true;
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){auto* c=cached.get_chunk(cx,0,cz);
        matches&=c->lights==complex.get_chunk(cx,0,cz)->lights;consumed&=!c->worker_local_ready;}
    check(matches,"prepared local fields plus production seam BFS match all nine legacy fields");
    check(consumed,"one-shot preparation flags consumed");
#if ROW_LIGHT
    {
        Light_Row_Frontier f;
        const Light_Row_Frontier::Key low{-2,3,-4,1023,5},high{-2,3,-4,0,15};
        f.push_row(low,1);f.push_row(high,0x80000003u);f.push_row(high,3);
        check(f.pending_rows()==2,"adjacent duplicate row entries merged");
        uint32_t seen=0;bool valid=true;
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        auto visit=[&](const auto& k,uint32_t bits,auto&&){valid&=k==high;seen|=bits;};
        check(f.drain(1,deadline,visit)==1&&seen==1,"strict one-lane budget and highest-level priority");
        check(f.drain(2,deadline,visit)==2&&seen==0x80000003u&&valid,"split mask retains all lanes and signed chunk key");
        check(f.drain(1,deadline,[&](const auto& k,uint32_t bits,auto&& enqueue){valid&=k==low&&bits==1;enqueue(high,4);})==1&&!f.empty(),"callback can enqueue higher-level row safely");
        check(f.drain(1,deadline,[&](const auto& k,uint32_t bits,auto&&){valid&=k==high&&bits==4;})==1&&valid&&f.empty(),"all buckets finish after callback enqueue");
        f.push_row(high,~0u);check(f.drain(32,std::chrono::steady_clock::now(),visit)==0,"expired deadline does no frontier work");f.clear();check(f.empty(),"world reset clears every row bucket");
    }
    {
        auto w=setup(false);w.m_local_block_light.pending=true;w.relight_block_light_new_chunks();
        check(w.get_chunk(0,0,0)->get_light(30,16,16)==0,"arrival waits for destructive local publication");
        w.m_local_block_light.pending=false;run_until_done(w);
        check(w.get_chunk(1,0,0)->get_light(0,16,16)==13,"arrival resumes after destructive publication");
    }
    {
        Chunk_Manager w,reference;
        const glm::ivec3 origin{-2,-1,-3};
        for(int i=0;i<7;++i){glm::ivec3 p=origin;if(i){p.x+=dxyz[i-1][0];p.y+=dxyz[i-1][1];p.z+=dxyz[i-1][2];}w.load(p);reference.load(p);}
        for(auto& [p,c]:w.m_chunks){
            for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
                const int i=Chunk::index(x,y,z);
                if((x*7+y*11+z*17)%23==0)c->blocks[i]=1;
                // Dense and sparse emitters on every face, two emission levels.
                const bool face=x==0||x==31||y==0||y==31||z==0||z==31;
                if(face&&((x+y+z)%11==0||(p==origin&&y==31&&z==16))){c->blocks[i]=uint8_t(2+(i%2));w.m_light_sources[p].push_back(uint16_t(i));}
            }
            reference.get_chunk(p.x,p.y,p.z)->blocks=c->blocks;
        }
        run_until_done(w);scalar_reference(reference);bool same=true;
        for(auto& [p,c]:w.m_chunks)same&=c->lights==reference.get_chunk(p.x,p.y,p.z)->lights;
        check(same,"all six faces, vertical neighbours and mixed emission match independent scalar oracle");
    }
    {
        Chunk_Manager w;w.load({0,0,0});w.load({0,1,0});
        w.get_chunk(0,0,0)->constant_hint=0;w.get_chunk(0,1,0)->constant_hint=0;
        run_until_done(w);check(w.get_chunk(0,0,0)->dirtied==0&&w.get_chunk(0,1,0)->dirtied==0,"equal constant channels skip face with no dirty mesh");
    }
#endif
    std::cout<<"RESULT "<<ok<<"/"<<total<<'\n';return total==ok?0:1;
}
