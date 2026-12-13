// Harness compiles the exact Chunk_Manager::relight_block_light_new_chunks body
// from the selected source tree, with a minimal chunk/registry stand-in.
#include <algorithm>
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
#if __has_include("world/chunks/Resumable_Light_BFS.h")
#include "world/chunks/Resumable_Light_BFS.h"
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
static constexpr int dxyz[6][3]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
static constexpr int k_dx6[6]={1,-1,0,0,0,0};
static constexpr int k_dy6[6]={0,0,1,-1,0,0};
static constexpr int k_dz6[6]={0,0,0,0,1,-1};
struct Chunk {
    std::array<uint8_t,N*N*N> blocks{},lights{};
    int dirtied=0;
    static int index(int x,int y,int z){return (y*N+z)*N+x;}
    uint8_t get_block(int x,int y,int z)const {return blocks[index(x,y,z)];}
    uint8_t get_light(int x,int y,int z)const {return lights[index(x,y,z)];}
    void set_light(int x,int y,int z,uint8_t v) {lights[index(x,y,z)]=v;}
    void mark_light_dirty(){++dirtied;}
    void compact_light() {}
};
struct Block_Registry {
    static Block_Registry& get_instance(){static Block_Registry r;return r;}
    const uint8_t* light_emission_table()const{return emit.data();}
    const bool* sky_transparent_table()const{return transparent.data();}
    Block_Registry(){emit[2]=15;transparent[0]=true;transparent[2]=false;}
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
    std::unordered_map<glm::ivec3,std::unique_ptr<Chunk>,Hash> m_chunks;
    std::unordered_map<glm::ivec3,std::vector<uint16_t>,Hash> m_light_sources;
    std::vector<glm::ivec3> m_chunks_pending_block_light;
#if RESUMABLE_LIGHT
    Resumable_Light_BFS m_block_light_frontier;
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
    run_until_done(complex);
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
    std::cout<<"RESULT "<<ok<<"/"<<total<<'\n';return total==ok?0:1;
}
