// Compile the real legacy local relight function via light_box.inc and compare
// full voxel fields with Cooperative_Local_Block_Light from the project source.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "world/lighting/Cooperative_Local_Block_Light.h"
#define OC_ZONE(...) ((void)0)
namespace glm {
struct ivec3 {
    int x=0,y=0,z=0;
    constexpr ivec3()=default;
    constexpr ivec3(int x_,int y_,int z_):x(x_),y(y_),z(z_){}
    bool operator==(const ivec3&) const =default;
};
}
struct Chunk_Key_Hash{
    size_t operator()(glm::ivec3 p)const noexcept {
        return uint32_t(p.x)*0x9e3779b1u ^ uint32_t(p.y)*0x85ebca6bu ^ uint32_t(p.z)*0xc2b2ae35u;
    }
};
namespace Config {constexpr int chunk_size=32,chunk_height=32,world_min_y=0,world_max_y=31,max_light_level=15;}
using Block_ID=uint8_t;
static int floor_div_chunk(int a,int size) {return (a>=0?a/size:((a+1)/size)-1);}
struct Chunk {
    std::array<uint8_t,32768> block{},light{};
    int dirtied=0;
    static size_t index(int x,int y,int z){return (size_t(y)*32+z)*32+x;}
    uint8_t get_block(int x,int y,int z)const{return block[index(x,y,z)];}
    uint8_t get_light(int x,int y,int z)const{return light[index(x,y,z)];}
    void set_light(int x,int y,int z,uint8_t v){light[index(x,y,z)]=v;}
    void compact_light(){}
    void mark_light_dirty(){++dirtied;}
};
struct Block_Registry {
    std::array<bool,256> transparent{};
    std::array<uint8_t,256> emission{};
    static Block_Registry& get_instance(){static Block_Registry r;return r;}
    const bool* sky_transparent_table()const{return transparent.data();}
    const uint8_t* light_emission_table()const{return emission.data();}
    Block_Registry(){transparent[0]=true;emission[2]=15;emission[3]=11;}
};
struct Chunk_Manager {
    std::unordered_map<glm::ivec3,std::unique_ptr<Chunk>,Chunk_Key_Hash> m_chunks;
    std::unordered_map<glm::ivec3,std::vector<uint16_t>,Chunk_Key_Hash> m_light_sources;
    Chunk_Manager()=default;
    Chunk_Manager(const Chunk_Manager& other){
        for(const auto& [key,c]:other.m_chunks)m_chunks[key]=std::make_unique<Chunk>(*c);
        m_light_sources=other.m_light_sources;
    }
    Chunk* get_chunk(int x,int y,int z){const auto it=m_chunks.find({x,y,z});return it==m_chunks.end()?nullptr:it->second.get();}
    void relight_block_light_box(int,int,int,int,int,int);
    void set_block(int wx,int wy,int wz,uint8_t block){
        auto* c=get_chunk(floor_div_chunk(wx,32),floor_div_chunk(wy,32),floor_div_chunk(wz,32));
        if(!c)return;
        const int lx=wx-floor_div_chunk(wx,32)*32;
        const int ly=wy-floor_div_chunk(wy,32)*32;
        const int lz=wz-floor_div_chunk(wz,32)*32;
        const uint8_t old=c->get_block(lx,ly,lz);
        const uint16_t index=uint16_t(Chunk::index(lx,ly,lz));
        auto& sources=m_light_sources[{floor_div_chunk(wx,32),floor_div_chunk(wy,32),floor_div_chunk(wz,32)}];
        if(Block_Registry::get_instance().emission[old]>0){sources.erase(std::remove(sources.begin(),sources.end(),index),sources.end());}
        c->block[index]=block;
        if(Block_Registry::get_instance().emission[block]>0)sources.push_back(index);
    }
    Cooperative_Local_Block_Light::Sample sample(int x,int y,int z){
        if(y<0||y>31)return {};
        const int cx=floor_div_chunk(x,32),cy=floor_div_chunk(y,32),cz=floor_div_chunk(z,32);
        Chunk* c=get_chunk(cx,cy,cz);if(!c)return {};
        const uint8_t block=c->get_block(x-cx*32,y-cy*32,z-cz*32);
        return {true,Block_Registry::get_instance().transparent[block],
            Block_Registry::get_instance().emission[block],c->get_light(x-cx*32,y-cy*32,z-cz*32)};
    }
    void write_light(int x,int y,int z,uint8_t level){
        const int cx=floor_div_chunk(x,32),cy=floor_div_chunk(y,32),cz=floor_div_chunk(z,32);
        Chunk* c=get_chunk(cx,cy,cz);if(c)c->set_light(x-cx*32,y-cy*32,z-cz*32,level);
    }
};
struct Voxel_Cursor {int cx,cy,cz,lx,ly,lz;Chunk* chunk;};
static Voxel_Cursor cursor_at(Chunk_Manager& mgr,int x,int y,int z){
    const int cx=floor_div_chunk(x,32),cy=floor_div_chunk(y,32),cz=floor_div_chunk(z,32);
    return {cx,cy,cz,x-cx*32,y-cy*32,z-cz*32,mgr.get_chunk(cx,cy,cz)};
}
static Voxel_Cursor step_cursor(const Voxel_Cursor& from,int dx,int dy,int dz,Chunk_Manager& mgr){
    auto c=from;c.lx+=dx;c.ly+=dy;c.lz+=dz;bool cross=false;
    if(c.lx<0){c.lx+=32;--c.cx;cross=true;}else if(c.lx>=32){c.lx-=32;++c.cx;cross=true;}
    if(c.ly<0){c.ly+=32;--c.cy;cross=true;}else if(c.ly>=32){c.ly-=32;++c.cy;cross=true;}
    if(c.lz<0){c.lz+=32;--c.cz;cross=true;}else if(c.lz>=32){c.lz-=32;++c.cz;cross=true;}
    c.chunk=cross?mgr.get_chunk(c.cx,c.cy,c.cz):from.chunk;return c;
}
static constexpr int k_dx6[]={1,-1,0,0,0,0},k_dy6[]={0,0,1,-1,0,0},k_dz6[]={0,0,0,0,1,-1};
struct Light_Dirty_Set {
    std::unordered_set<glm::ivec3,Chunk_Key_Hash> chunks;
    void note(int cx,int cy,int cz,int lx,int ly,int lz){
        chunks.insert({cx,cy,cz});
        if(lx==0)chunks.insert({cx-1,cy,cz});if(lx==31)chunks.insert({cx+1,cy,cz});
        if(ly==0)chunks.insert({cx,cy-1,cz});if(ly==31)chunks.insert({cx,cy+1,cz});
        if(lz==0)chunks.insert({cx,cy,cz-1});if(lz==31)chunks.insert({cx,cy,cz+1});
    }
};
template<class F>static void for_each_chunk_in_box(Chunk_Manager& mgr,int x0,int y0,int z0,int x1,int y1,int z1,F&& f){
    for(int cy=floor_div_chunk(y0,32);cy<=floor_div_chunk(y1,32);++cy)
        for(int cz=floor_div_chunk(z0,32);cz<=floor_div_chunk(z1,32);++cz)
            for(int cx=floor_div_chunk(x0,32);cx<=floor_div_chunk(x1,32);++cx){
                const int bx=cx*32,by=cy*32,bz=cz*32;
                f(mgr.get_chunk(cx,cy,cz),cx,cy,cz,
                    std::max(x0,bx)-bx,std::min(x1,bx+31)-bx,
                    std::max(y0,by)-by,std::min(y1,by+31)-by,
                    std::max(z0,bz)-bz,std::min(z1,bz+31)-bz);
            }
}
template<class T>struct Flat_Queue {
    std::vector<T> data;size_t head=0;
    void push(T v){data.push_back(v);}
    const T& front()const{return data[head];}
    void pop(){++head;}
    bool empty()const{return head>=data.size();}
};
struct Light_BFS_Node { Voxel_Cursor at;uint8_t level;};
static bool seed_light_source(Chunk_Manager& mgr,const glm::ivec3& pos,Flat_Queue<Light_BFS_Node>& queue,Voxel_Cursor* out_cursor=nullptr){
    auto c=cursor_at(mgr,pos.x,pos.y,pos.z);if(!c.chunk)return false;
    auto level=Block_Registry::get_instance().emission[c.chunk->get_block(c.lx,c.ly,c.lz)];
    if(level==0)return false;
    if(c.chunk->get_light(c.lx,c.ly,c.lz)<level)c.chunk->set_light(c.lx,c.ly,c.lz,level);
    queue.push({c,level});if(out_cursor)*out_cursor=c;return true;
}
template<class OnSet>static void run_block_light_bfs(Chunk_Manager& mgr,Flat_Queue<Light_BFS_Node>& queue,OnSet&& on_set){
    const bool* transparent=Block_Registry::get_instance().sky_transparent_table();
    while(!queue.empty()){
        auto node=queue.front();queue.pop();if(node.level<=1)continue;
        for(int d=0;d<6;++d){
            auto nc=step_cursor(node.at,k_dx6[d],k_dy6[d],k_dz6[d],mgr);
            if(!nc.chunk)continue;
            if(!transparent[nc.chunk->get_block(nc.lx,nc.ly,nc.lz)])continue;
            auto nl=uint8_t(node.level-1);
            if(nl<=nc.chunk->get_light(nc.lx,nc.ly,nc.lz))continue;
            nc.chunk->set_light(nc.lx,nc.ly,nc.lz,nl);on_set(nc);queue.push({nc,nl});
        }
    }
}
static uint16_t light_source_index(int lx,int ly,int lz){return uint16_t(Chunk::index(lx,ly,lz));}
static glm::ivec3 light_source_world(int cx,int cy,int cz,uint16_t idx){
    return {cx*32+int(idx%32),cy*32+int(idx/1024),cz*32+int((idx/32)%32)};
}
#include "light_box.inc"
static int tests=0,passed=0;
static void check(bool ok,const char* name){++tests;if(ok)++passed;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
static Chunk_Manager make_world(){
    Chunk_Manager world;
    uint32_t random=1234567;
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        auto c=std::make_unique<Chunk>();
        for(int i=0;i<32768;++i){random^=random<<13;random^=random>>17;random^=random<<5;
            if((random%17)==0)c->block[i]=1;}
        world.m_chunks[{cx,0,cz}]=std::move(c);
    }
    for(auto [x,z]:{std::pair{3,4},std::pair{38,16},std::pair{-12,2},std::pair{-4,-16},std::pair{26,-20}}){
        world.set_block(x,16,z,2);
    }
    world.relight_block_light_box(-32,0,-32,63,31,63);
    return world;
}
static uint64_t hash_field(const Chunk_Manager& w){
    uint64_t h=1469598103934665603ull;
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        auto it=w.m_chunks.find({cx,0,cz});if(it==w.m_chunks.end())continue;
        for(uint8_t v:it->second->light)h=(h^v)*1099511628211ull;
    }
    return h;
}
static std::pair<size_t,double> run_work(Cooperative_Local_Block_Light& solver,Chunk_Manager& w,size_t step=1024){
    size_t steps=0;
    auto t0=std::chrono::steady_clock::now();
    while(!solver.empty() && steps<100000){
        const size_t visited=solver.advance(step,std::chrono::steady_clock::now()+std::chrono::seconds(5),
            [&](int x,int y,int z){return w.sample(x,y,z);},
            [&](int x,int y,int z,uint8_t light){w.write_light(x,y,z,light);});
        if(visited>step){std::cerr<<"unbounded advance";break;}
        ++steps;
    }
    double elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
    return {steps,elapsed};
}
static Cooperative_Local_Block_Light::Box box(int x,int y,int z,int r=15){
    return {x-r,std::max(0,y-r),z-r,x+r,std::min(31,y+r),z+r};
}
static Cooperative_Local_Block_Light::Key key(int x,int y,int z){
    return {floor_div_chunk(x,32),floor_div_chunk(y,32),floor_div_chunk(z,32)};
}
int main(){
    auto base=make_world();
    for(auto [x,y,z,t]:{std::tuple{4,16,5,2},std::tuple{3,16,4,0},std::tuple{17,15,17,1},std::tuple{-2,15,-2,0}}){
        auto old=Chunk_Manager(base),newer=Chunk_Manager(base);
        old.set_block(x,y,z,uint8_t(t));newer.set_block(x,y,z,uint8_t(t));
        const auto old_begin=std::chrono::steady_clock::now();
        old.relight_block_light_box(x-15,std::max(0,y-15),z-15,x+15,std::min(31,y+15),z+15);
        const double old_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-old_begin).count();
        Cooperative_Local_Block_Light solver;solver.enqueue(key(x,y,z),box(x,y,z));
        const auto first_begin=std::chrono::steady_clock::now();
        const size_t first_ops=solver.advance(1024,std::chrono::steady_clock::now()+std::chrono::seconds(3),
            [&](int x0,int y0,int z0){return newer.sample(x0,y0,z0);},
            [&](int x0,int y0,int z0,uint8_t l){newer.write_light(x0,y0,z0,l);});
        const double first_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-first_begin).count();
        auto [steps,ms]=run_work(solver,newer,1024);
        ++steps;
        const bool match=hash_field(old)==hash_field(newer);
        std::cout<<"CASE edit_at="<<x<<","<<y<<","<<z<<" stages="<<steps<<" baseline_ms="<<old_ms<<" first_step_ms="<<first_ms<<" after_remaining_ms="<<ms<<" first_ops="<<first_ops<<" old_hash="<<hash_field(old)<<" new_hash="<<hash_field(newer)<<'\n';
        check(match,"local light field matches exact legacy method");
        check(steps>1,"local relight continues across bounded calls");
    }
    {
        auto old=Chunk_Manager(base),newer=Chunk_Manager(base);
        const std::vector<glm::ivec3> positions={{0,15,0},{1,16,1},{4,15,2},{-5,18,6}};
        Cooperative_Local_Block_Light solver;
        for(const auto& p:positions){
            old.set_block(p.x,p.y,p.z,2);newer.set_block(p.x,p.y,p.z,2);
            solver.enqueue(key(p.x,p.y,p.z),box(p.x,p.y,p.z));
        }
        old.relight_block_light_box(-20,0,-15,19,31,21);
        auto [steps,ms]=run_work(solver,newer);
        std::cout<<"CASE batch steps="<<steps<<" total_ms="<<ms<<'\n';
        check(hash_field(old)==hash_field(newer),"coalesced edits agree with encompassing legacy rebuild");
        check(solver.empty(),"all grouped jobs eventually complete");
    }
    {
        auto old=Chunk_Manager(base),newer=Chunk_Manager(base);
        Cooperative_Local_Block_Light solver;
        old.set_block(4,16,5,2);newer.set_block(4,16,5,2);
        solver.enqueue(key(4,16,5),box(4,16,5));
        solver.advance(64,std::chrono::steady_clock::now()+std::chrono::seconds(2),
            [&](int x,int y,int z){return newer.sample(x,y,z);},
            [&](int x,int y,int z,uint8_t light){newer.write_light(x,y,z,light);});
        old.set_block(4,16,5,0);newer.set_block(4,16,5,0);
        solver.enqueue(key(4,16,5),box(4,16,5));
        old.relight_block_light_box(-11,1,-10,19,31,20);
        run_work(solver,newer);
        check(hash_field(old)==hash_field(newer),"edit mid-scan invalidates stale scratch work");
    }
    {
        auto newer=Chunk_Manager(base);Cooperative_Local_Block_Light solver;
        solver.enqueue(key(7,16,7),box(7,16,7));
        solver.advance(64,std::chrono::steady_clock::now()+std::chrono::seconds(2),
            [&](int x,int y,int z){return newer.sample(x,y,z);},
            [&](int x,int y,int z,uint8_t light){newer.write_light(x,y,z,light);});
        newer.m_chunks.erase({-1,0,-1});
        solver.residency_changed();
        run_work(solver,newer);
        check(solver.empty(),"residency changes safely restart work without cached chunk pointers");
    }
    {
        auto newer=Chunk_Manager(base);Cooperative_Local_Block_Light solver;
        solver.enqueue(key(7,16,7),box(7,16,7));
        size_t max_done=0;
        for(int i=0;i<10000 && !solver.empty();++i){
            size_t n=solver.advance(256,std::chrono::steady_clock::now()+std::chrono::seconds(2),
                [&](int x,int y,int z){return newer.sample(x,y,z);},
                [&](int x,int y,int z,uint8_t l){newer.write_light(x,y,z,l);});
            max_done=std::max(max_done,n);
        }
        check(max_done<=256,"strict operation budget per cooperative step");
        check(solver.empty(),"bounded budget eventually completes");
        solver.enqueue(key(4,16,3),box(4,16,3));solver.clear();
        check(solver.empty(),"world reset cancels pending light transactions");
    }
    {
        auto newer=Chunk_Manager(base);Cooperative_Local_Block_Light solver;
        solver.enqueue(key(7,16,7),box(7,16,7));
        int first_x=0,first_y=0,first_z=0,next_x=0,next_y=0,next_z=0;
        int sampled=0;
        solver.advance(64,std::chrono::steady_clock::now()+std::chrono::seconds(2),
            [&](int x,int y,int z){if(!sampled){first_x=x;first_y=y;first_z=z;}++sampled;return newer.sample(x,y,z);},
            [&](int x,int y,int z,uint8_t l){newer.write_light(x,y,z,l);});
        solver.residency_changed({1000,0,1000,1031,31,1031});
        solver.advance(1,std::chrono::steady_clock::now()+std::chrono::seconds(2),
            [&](int x,int y,int z){next_x=x;next_y=y;next_z=z;return newer.sample(x,y,z);},
            [&](int x,int y,int z,uint8_t l){newer.write_light(x,y,z,l);});
        check(next_x!=first_x||next_y!=first_y||next_z!=first_z,
              "distant chunk streaming does not restart active calculation");
        solver.residency_changed({0,0,0,31,31,31});
        solver.advance(1,std::chrono::steady_clock::now()+std::chrono::seconds(2),
            [&](int x,int y,int z){next_x=x;next_y=y;next_z=z;return newer.sample(x,y,z);},
            [&](int x,int y,int z,uint8_t l){newer.write_light(x,y,z,l);});
        check(next_x==first_x&&next_y==first_y&&next_z==first_z,
              "overlapping chunk streaming invalidates active scratch light");
    }
    {
        Cooperative_Local_Block_Light solver;solver.enqueue({0,0,0},{0,0,0,31,31,31});
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        int last=-1;auto probe=[&](int x,int,int){last=x;return Cooperative_Local_Block_Light::Sample{};};
        auto publish=[](int,int,int,uint8_t){};
        solver.advance(64,deadline,probe,publish);
        solver.residency_changed({32,0,0,63,31,31}); // shell only
        solver.advance(1,deadline,probe,publish);
        check(last==0,"adjacent shell residency change restarts snapshot");
    }
    std::cout<<"RESULT "<<passed<<"/"<<tests<<'\n';
    return passed==tests?0:1;
}
