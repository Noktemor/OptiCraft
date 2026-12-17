#include "utils/configs/Config_World.h"
#include <array>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <chrono>
#include <limits>
#include <vector>
#include <iostream>
#include <iomanip>
#include <cstdint>
#if __has_include("world/chunks/Resident_Sky_Edit_Queue.h")
#include "world/chunks/Resident_Sky_Edit_Queue.h"
#include "world/lighting/Cooperative_Local_Sky_Light.h"
#define INDEXED_SKY 1
#endif
static int floor_div_chunk(int v,int n){return v/n-(v%n<0);}
static uint64_t sunlight_column_key(int x,int z){return (uint64_t(uint32_t(x))<<32)|uint32_t(z);}
static uint64_t sunlight_world_column_key(int x,int z){return sunlight_column_key(x,z);}
struct Generator{struct Dim{bool has_sky_light=true;};Dim d;const Dim& get_dimension()const{return d;}};
class Chunk_Manager {
public:
#ifdef INDEXED_SKY
    using Pending_Sky_Edit=Resident_Sky_Edit_Queue::Edit;
    Resident_Sky_Edit_Queue m_pending_sky_edits;
#else
    struct Pending_Sky_Edit {int world_x,world_z,min_y,max_y;};
    std::unordered_map<uint64_t,Pending_Sky_Edit> m_pending_sky_edits;
#endif
    struct Height {std::array<int16_t,Config::chunk_size*Config::chunk_size> top{};bool top_valid=true;};
    std::unordered_map<uint64_t,Height> m_sunlight_heightmap;
    struct Pos {int x=0,y=0;} m_player_chunk;
    Generator gen;Generator* m_world_generator=&gen;
    std::unordered_set<uint64_t> loaded;
    size_t probes=0;
    struct Box{int x0,y0,z0,x1,y1,z1;};std::vector<Box> boxes;
    struct Sky_Record {
        std::vector<Box>* output;
        void enqueue(Cooperative_Local_Sky_Light::Key,Cooperative_Local_Sky_Light::Box b){
            output->push_back({b.x0,b.y0,b.z0,b.x1,b.y1,b.z1});
        }
    } m_local_sky_light{&boxes};
    void load(int cx,int cz){loaded.insert(sunlight_column_key(cx,cz));
#ifdef INDEXED_SKY
        m_pending_sky_edits.set_column_resident(cx,cz,true);
#endif
    }
    void unload(int cx,int cz){loaded.erase(sunlight_column_key(cx,cz));
#ifdef INDEXED_SKY
        m_pending_sky_edits.set_column_resident(cx,cz,false);
#endif
    }
    bool get_chunk(int cx,int cy,int cz){++probes;return cy==0&&loaded.contains(sunlight_column_key(cx,cz));}
    void refresh_sunlight_height_column(int cx,int cz){m_sunlight_heightmap.try_emplace(sunlight_column_key(cx,cz));}
    // Recording adapter: actual per-cell height reduction is covered by initial_sky_integration.
    void refresh_sunlight_height_cell(int cx,int cz,int,int){refresh_sunlight_height_column(cx,cz); }
    void relight_sky_light_box(int x0,int y0,int z0,int x1,int y1,int z1){boxes.push_back({x0,y0,z0,x1,y1,z1});}
    void queue_sunlight_edit(int,int,int);
    void process_pending_sky_edits(size_t);
};
#include "sky_body.inc"
int pass=0,total=0;
void check(bool b,const char* n){++total;pass+=b;std::cout<<(b?"PASS ":"FAIL ")<<n<<'\n';}
int main(){
    Chunk_Manager w;constexpr int r=Config::max_light_level;
    w.load(-1,-1);w.load(4,4);w.load(0,0);
    w.queue_sunlight_edit(-1,50,-1);w.queue_sunlight_edit(-1,20,-1);w.queue_sunlight_edit(-1,35,-1);
    w.queue_sunlight_edit(128,10,128);w.queue_sunlight_edit(1,20,1);
    w.process_pending_sky_edits(0);check(w.boxes.empty(),"zero budget");
    w.process_pending_sky_edits(1);check(w.boxes.size()==1&&w.boxes.back().x0==1-r,"nearest resident column first");
    w.unload(-1,-1);w.process_pending_sky_edits(1);check(w.boxes.size()==2&&w.boxes.back().x0==128-r,"skip sleeping nearest");
    w.process_pending_sky_edits(1);check(w.boxes.size()==2&&!w.m_pending_sky_edits.empty(),"sleeping edit retained");
    w.load(-1,-1);w.process_pending_sky_edits(1);check(w.boxes.size()==3&&w.boxes.back().x0==-1-r&&w.boxes.back().z0==-1-r,"negative column restored");
    check(w.boxes.back().y0==20-r&&w.boxes.back().y1==50+r,"merge all edit heights");
    check(w.m_pending_sky_edits.empty(),"queue drains exactly once");
    w.gen.d.has_sky_light=false;w.queue_sunlight_edit(-1,10,-1);check(w.m_pending_sky_edits.empty(),"no sky dimension");w.gen.d.has_sky_light=true;
    w.queue_sunlight_edit(-1,10,-1);w.unload(-1,-1);w.m_pending_sky_edits.clear();w.load(-1,-1);w.process_pending_sky_edits(1);check(w.boxes.size()==3&&w.m_pending_sky_edits.empty(),"clear removes active and sleeping work");
    Chunk_Manager perf;constexpr int n=50000;
    for(int i=0;i<n;++i){int cx=10+i%500,cz=10+i/500;perf.load(cx,cz);perf.queue_sunlight_edit(cx*32,20,cz*32);perf.unload(cx,cz);}
    perf.load(0,0);std::vector<double> times;size_t max_probes=0;
    for(int i=0;i<21;++i){perf.queue_sunlight_edit(1,20,1);perf.probes=0;auto t=std::chrono::steady_clock::now();perf.process_pending_sky_edits(1);double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();if(i)times.push_back(ms);max_probes=std::max(max_probes,perf.probes);}
    std::sort(times.begin(),times.end());std::cout<<std::fixed<<std::setprecision(6)<<"BENCH sleeping="<<n<<" active=1 median_ms="<<times[10]<<" p95_ms="<<times[18]<<" max_chunk_probes="<<max_probes<<'\n';
    check(max_probes<100,"selection independent of sleeping edits");
    check(perf.boxes.size()==21,"all active jobs processed");
    perf.load(10,10);perf.process_pending_sky_edits(1);check(perf.boxes.size()==22&&perf.boxes.back().x0==320-r,"old distant edit restored");
    std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass==total?0:1;
}
