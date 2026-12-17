// Compare the real legacy skylight relighter against the resumable snapshot
// implementation, including full-15 downward propagation and out-of-box light.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "world/lighting/Cooperative_Local_Sky_Light.h"
#define OC_ZONE(...) ((void)0)
namespace glm {
struct ivec3 {int x=0,y=0,z=0;constexpr ivec3()=default;constexpr ivec3(int a,int b,int c):x(a),y(b),z(c){};bool operator==(const ivec3&) const=default;};
}
struct Chunk_Key_Hash {size_t operator()(glm::ivec3 p)const noexcept{return uint32_t(p.x)*0x9e3779b1u ^uint32_t(p.y)*0x85ebca6bu^uint32_t(p.z)*0xc2b2ae35u;}};
namespace Config {constexpr int chunk_size=32,chunk_height=32,world_min_y=0,world_max_y=31,max_light_level=15;}
using Block_ID=uint8_t;
static int floor_div_chunk(int a,int n){return a>=0?a/n:((a+1)/n)-1;}
struct Chunk {
    std::array<uint8_t,32768> block{},sky{};
    int dirtied=0;
    static size_t index(int x,int y,int z){return (size_t(y)*32+z)*32+x;}
    uint8_t get_block(int x,int y,int z)const{return block[index(x,y,z)];}
    uint8_t get_sky_light(int x,int y,int z)const{return sky[index(x,y,z)];}
    void set_sky_light(int x,int y,int z,uint8_t v){sky[index(x,y,z)]=v;}
    void compact_light(){};void mark_light_dirty(){++dirtied;}
};
struct Block_Registry {
    std::array<bool,256> sky_transparent{};
    static Block_Registry& get_instance(){static Block_Registry r;return r;}
    const bool* sky_transparent_table()const{return sky_transparent.data();}
    Block_Registry(){sky_transparent[0]=true;}
};
struct World_Generator {
    struct Dimension {bool has_sky_light=true;};
    Dimension dimension;
    const Dimension& get_dimension()const{return dimension;}
};
struct Chunk_Manager {
    std::unordered_map<glm::ivec3,std::unique_ptr<Chunk>,Chunk_Key_Hash> m_chunks;
    World_Generator generator;
    World_Generator* m_world_generator=&generator;
    Chunk_Manager()=default;
    Chunk_Manager(const Chunk_Manager& other){for(const auto& [p,c]:other.m_chunks)m_chunks[p]=std::make_unique<Chunk>(*c);}
    Chunk* get_chunk(int cx,int cy,int cz){auto it=m_chunks.find({cx,cy,cz});return it==m_chunks.end()?nullptr:it->second.get();}
    void relight_sky_light_box(int,int,int,int,int,int);
    void set_block(int x,int y,int z,uint8_t id){
        auto cx=floor_div_chunk(x,32),cy=floor_div_chunk(y,32),cz=floor_div_chunk(z,32);
        if(auto* c=get_chunk(cx,cy,cz))c->block[Chunk::index(x-cx*32,y-cy*32,z-cz*32)]=id;
    }
    int sunlight_height_at(int x,int z){
        const int cx=floor_div_chunk(x,32),cz=floor_div_chunk(z,32),lx=x-cx*32,lz=z-cz*32;
        for(int y=31;y>=0;--y){auto* c=get_chunk(cx,0,cz);if(c && !Block_Registry::get_instance().sky_transparent[c->get_block(lx,y,lz)])return y;}
        return -1;
    }
    Cooperative_Local_Sky_Light::Sample sample(int x,int y,int z){
        if(y<0||y>31)return {};
        const int cx=floor_div_chunk(x,32),cy=floor_div_chunk(y,32),cz=floor_div_chunk(z,32);
        auto* c=get_chunk(cx,cy,cz);if(!c)return {};
        const int lx=x-cx*32,ly=y-cy*32,lz=z-cz*32;
        return {true,Block_Registry::get_instance().sky_transparent[c->get_block(lx,ly,lz)],c->get_sky_light(lx,ly,lz)};
    }
    void write_sky(int x,int y,int z,uint8_t light){
        const int cx=floor_div_chunk(x,32),cy=floor_div_chunk(y,32),cz=floor_div_chunk(z,32);
        if(auto* c=get_chunk(cx,cy,cz))c->set_sky_light(x-cx*32,y-cy*32,z-cz*32,light);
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
template<class T>struct Flat_Queue {std::vector<T> data;size_t head=0;void push(T v){data.push_back(v);}const T&front()const{return data[head];}void pop(){++head;}bool empty()const{return head>=data.size();}};
struct Light_BFS_Node {Voxel_Cursor at;uint8_t level;};
#include "legacy_sky_box.inc"
static int checked=0,passed=0;
static void check(bool cond,const char* desc){++checked;if(cond)++passed;std::cout<<(cond?"PASS ":"FAIL ")<<desc<<'\n';}
static uint64_t hash_field(const Chunk_Manager& mgr){
    uint64_t h=1469598103934665603ull;
    for(int cz=-1;cz<=1;++cz)for(int cx=-1;cx<=1;++cx){
        auto it=mgr.m_chunks.find({cx,0,cz});if(it==mgr.m_chunks.end())continue;
        for(uint8_t v:it->second->sky)h=(h^v)*1099511628211ull;
    }
    return h;
}
static Chunk_Manager make_world(){
    Chunk_Manager world;
    std::mt19937 rng(20261207);
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        auto c=std::make_unique<Chunk>();
        for(int x=0;x<32;++x)for(int z=0;z<32;++z){
            int height=8+int(rng()%6);
            for(int y=0;y<=height;++y){
                // Shallow caves, to exercise lateral skylight.
                if(y>=3&&y<=5&&(rng()%8)!=0)continue;
                c->block[Chunk::index(x,y,z)]=1;
            }
        }
        world.m_chunks[{cx,0,cz}]=std::move(c);
    }
    world.relight_sky_light_box(-32,0,-32,63,31,63);
    return world;
}
using Clock=std::chrono::steady_clock;
static std::pair<size_t,double> run(Cooperative_Local_Sky_Light& solver,Chunk_Manager& world,size_t budget=4096){
    size_t calls=0;
    auto start=Clock::now();
    while(!solver.empty()&&calls<100000){
        auto count=solver.advance(budget,Clock::now()+std::chrono::seconds(5),
            [&](int x,int y,int z){return world.sample(x,y,z);},
            [&](int x,int z){return world.sunlight_height_at(x,z);},
            [&](int x,int y,int z,uint8_t l){world.write_sky(x,y,z,l);});
        if(count>budget){std::cerr<<"Budget exceeded\n";break;}
        ++calls;
    }
    return {calls,std::chrono::duration<double,std::milli>(Clock::now()-start).count()};
}
static Cooperative_Local_Sky_Light::Box box(int x,int y,int z,int r=15){return {x-r,std::max(0,y-r),z-r,x+r,std::min(31,y+r),z+r};}
static Cooperative_Local_Sky_Light::Key key(int x,int y,int z){return {floor_div_chunk(x,32),0,floor_div_chunk(z,32)};}
static void compare_case(const Chunk_Manager& seed,int x,int y,int z,uint8_t type,const char* scenario){
    Chunk_Manager legacy(seed),modern(seed);
    legacy.set_block(x,y,z,type);modern.set_block(x,y,z,type);
    const auto b=box(x,y,z);
    auto start=Clock::now();legacy.relight_sky_light_box(b.x0,b.y0,b.z0,b.x1,b.y1,b.z1);
    double old_ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    Cooperative_Local_Sky_Light q;q.enqueue(key(x,y,z),b);
    auto start_first=Clock::now();
    const auto first=q.advance(512,Clock::now()+std::chrono::seconds(10),
        [&](int wx,int wy,int wz){return modern.sample(wx,wy,wz);},
        [&](int wx,int wz){return modern.sunlight_height_at(wx,wz);},
        [&](int wx,int wy,int wz,uint8_t value){modern.write_sky(wx,wy,wz,value);});
    const double first_ms=std::chrono::duration<double,std::milli>(Clock::now()-start_first).count();
    const auto [calls,other_ms]=run(q,modern);
    const auto a=hash_field(legacy),bhash=hash_field(modern);
    std::cout<<"CASE "<<scenario<<" legacy_ms="<<old_ms<<" first_ms="<<first_ms<<" remaining_ms="<<other_ms<<" calls="<<calls<<" old_hash="<<a<<" new_hash="<<bhash<<'\n';
    check(a==bhash,scenario);
    check(first<=512,"operation budget respected");
    check(q.empty(),"cooperative job finishes");
}
int main(){
    Chunk_Manager seed=make_world();
    compare_case(seed,4,14,5,1,"opaque roof placed");
    compare_case(seed,4,8,5,0,"opaque roof removed");
    compare_case(seed,-1,15,0,1,"negative coordinate border");
    compare_case(seed,31,15,4,1,"positive chunk border");
    compare_case(seed,12,7,14,0,"cave opening");
    compare_case(seed,12,7,14,1,"cave closure");
    {
        Chunk_Manager world(seed);Cooperative_Local_Sky_Light q;
        q.enqueue(key(4,15,6),box(4,15,6));
        q.advance(64,Clock::now()+std::chrono::seconds(10),
            [&](int x,int y,int z){return world.sample(x,y,z);},
            [&](int x,int z){return world.sunlight_height_at(x,z);},
            [&](int x,int y,int z,uint8_t l){world.write_sky(x,y,z,l);});
        world.set_block(4,15,6,1);q.enqueue(key(4,15,6),box(4,15,6));
        run(q,world);
        Chunk_Manager legacy(seed);legacy.set_block(4,15,6,1);
        auto b=box(4,15,6);legacy.relight_sky_light_box(b.x0,b.y0,b.z0,b.x1,b.y1,b.z1);
        check(hash_field(legacy)==hash_field(world),"mid-calculation edit discards scratch field");
        q.enqueue(key(4,15,6),b);q.clear();check(q.empty(),"world switch clears pending work");
    }
    {
        Chunk_Manager world(seed);Cooperative_Local_Sky_Light q;
        auto b=box(-2,15,2);q.enqueue(key(-2,15,2),b);
        q.advance(32,Clock::now()+std::chrono::seconds(10),
            [&](int x,int y,int z){return world.sample(x,y,z);},
            [&](int x,int z){return world.sunlight_height_at(x,z);},
            [&](int x,int y,int z,uint8_t l){world.write_sky(x,y,z,l);});
        world.m_chunks.erase({-1,0,0});q.residency_changed({-32,0,0,-1,31,31});
        run(q,world);
        check(q.empty(),"eviction safely restarts queued work");
    }
    {
        // Skylight level 15 must travel down without loss, even beyond the
        // local work box; a block-light BFS would incorrectly attenuate it.
        std::array<uint8_t,96> field{},adjacent{};
        Cooperative_Local_Sky_Light queue;
        queue.enqueue({0,0,0},{0,40,0,0,60,0});
        auto probe=[&](int x,int y,int z)->Cooperative_Local_Sky_Light::Sample {
            if((x!=0&&x!=1)||z!=0||y<0||y>=96)return {};
            return {true,true,x==0?field[size_t(y)]:adjacent[size_t(y)]};
        };
        int steps=0;
        while(!queue.empty()&&steps<10000){
            queue.advance(24,Clock::now()+std::chrono::seconds(10),probe,
                [](int,int){return -1;},
                [&](int x,int y,int,uint8_t l){(x==0?field:adjacent)[size_t(y)]=l;});
            ++steps;
        }
        check(queue.empty(),"full-strength sunlight completes through deep vertical column");
        check(field[0]==15&&field[39]==15&&field[60]==15,
              "level 15 propagates downward without decay past local box");
        check(steps>3,"deep vertical sunlight spread remains cooperative");
    }
    {
        Chunk_Manager world(seed);Cooperative_Local_Sky_Light queue;
        const auto bounds=box(3,16,4);
        queue.enqueue(key(3,16,4),bounds);
        size_t publications=0;
        for(int i=0;i<10000 && !queue.empty() && publications==0;++i){
            queue.advance(128,Clock::now()+std::chrono::seconds(10),
                [&](int x,int y,int z){return world.sample(x,y,z);},
                [&](int x,int z){return world.sunlight_height_at(x,z);},
                [&](int x,int y,int z,uint8_t l){world.write_sky(x,y,z,l);++publications;});
        }
        // Regardless of the phase reached, a nearby edit invalidates the work.
        world.set_block(3,16,4,1);
        queue.enqueue(key(3,16,4),bounds);
        run(queue,world);
        Chunk_Manager old(seed);old.set_block(3,16,4,1);
        old.relight_sky_light_box(bounds.x0,bounds.y0,bounds.z0,bounds.x1,bounds.y1,bounds.z1);
        check(hash_field(world)==hash_field(old),"late edit after partial work retains final light parity");
    }
    std::cout<<"RESULT "<<passed<<"/"<<checked<<'\n';
    return checked==passed?0:1;
}
