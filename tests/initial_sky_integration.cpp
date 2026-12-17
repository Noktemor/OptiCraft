// Limited stand: compile production Light_System function bodies with a small
// world interface, real height-map packing, seed codec and light grid.
#include "world/lighting/Local_Block_Light_Cache.h"
#include "world/lighting/Resolved_Light_Proof.h"
#include "world/lighting/Resolved_Sky_Proof.h"
#include "world/lighting/Light_Live_Sky_Proof.h"
#include "world/lighting/Light_Optical_Digest.h"
#include "world/chunks/Chunk_Height_Map.h"
#include "world/lighting/Light_Roof_History.h"
#include "world/generation/Generation_Sky.h"
#include <iostream>
#include <limits>
#include <map>
#include <tuple>
#include <utility>
#include <unordered_map>
#include <string>
#define OC_ZONE(...) ((void)0)
struct Dimension_Info {int terrain=0;bool ground=true,has_sky_light=true,single_biome=false,rivers=true,sky_islands=true;};
struct World_Generator {
    Dimension_Info dim;uint32_t seed=1327;uint32_t algo=6;mutable size_t calls=0;std::string preset="Classic";
    const Dimension_Info& get_dimension()const{return dim;}uint32_t get_seed()const{return seed;}
    uint32_t get_generation_algorithm()const{return algo;}int get_dimension_id()const{return 0;}int get_biome()const{return 2;}
    const std::string& get_generation_folder()const{return preset;}
    int get_height(int x,int z)const{++calls;return 64+int((uint32_t(x)*3u+uint32_t(z)*5u)%23u);}
};
struct Block_Registry {std::array<bool,4> table{true,false,false,true};std::array<uint8_t,4> emission{0,0,0,15};static Block_Registry& get_instance(){static Block_Registry r;return r;}
    const uint8_t* light_emission_table()const{return emission.data();}const bool* sky_transparent_table()const{return table.data();}size_t id_capacity()const{return table.size();}bool is_known(uint16_t id)const{return id<table.size();}};
using Block_ID=uint16_t;
struct Blocks {std::vector<uint16_t> ids{0,1};std::array<uint16_t,32768> flat{};mutable size_t unpack_calls=0;const auto& palette()const{return ids;}
    template<class P>bool any_used_block(P p)const{return std::any_of(ids.begin(),ids.end(),p);}
    void unpack(uint16_t* dst)const{++unpack_calls;std::copy(flat.begin(),flat.end(),dst);}
    uint16_t get(int x,int y,int z)const{return flat[(y*32+z)*32+x];}};
struct Light_Saved_Roofs {
    struct Layer {Resolved_Sky_Proof::Position position;Resolved_Sky_Proof::Digest optics;Chunk_Height_Map tops;};
    std::vector<Layer> layers;
};
struct Chunk {
    std::shared_ptr<const Light_Saved_Roofs> worker_roofs;
    auto take_worker_roofs(){return std::move(worker_roofs);}
    bool has_resolved_sky_candidate()const{return bool(sky_candidate);}
    int x=0,y=0,z=0;Blocks blocks;Chunk_Height_Map map;Chunk_Light_Grid light;
    Initial_Sky_Cache::Snapshot seed;mutable size_t top_queries=0;bool ready=false;
    std::optional<Resolved_Light_Proof::Digest> optical;
    std::unique_ptr<Resolved_Light_Proof::Candidate> candidate;
    std::unique_ptr<Resolved_Sky_Proof::Candidate> sky_candidate;
    std::optional<Resolved_Sky_Proof::Live_Proof> direct_proof;
    void set_resolved_sky_direct_proof(Resolved_Sky_Proof::Live_Proof s){direct_proof=s;}
    const auto& resolved_sky_direct_proof()const{return direct_proof;}
    void clear_resolved_sky_direct_proof(){direct_proof.reset();}
    void set_sky_light(int x,int y,int z,uint8_t v){direct_proof.reset();light.set_sky(x,y,z,v);}
    auto take_resolved_sky_candidate(){return std::move(sky_candidate);}
    void assign_resolved_sky_light(std::span<const uint8_t,32768> l){auto next=light;next.assign_resolved_sky_levels(l);light=std::move(next);direct_proof.reset();}
    const auto& optical_digest()const{return optical;}
    void set_optical_digest(Resolved_Light_Proof::Digest d){optical=d;}
    auto take_resolved_light_candidate(){return std::move(candidate);}
    void set_resolved_light_candidate(std::unique_ptr<Resolved_Light_Proof::Candidate> v){candidate=std::move(v);}
    const Blocks& get_blocks()const{return blocks;}int get_chunk_x()const{return x;}int get_chunk_y()const{return y;}int get_chunk_z()const{return z;}
    const Chunk_Light_Grid& get_light_grid()const{return light;}auto take_initial_sky_cache(){return std::exchange(seed,{});}
    void set_worker_light_cache(Initial_Sky_Cache::Snapshot s){seed=std::move(s);}
    void assign_worker_local_block_light(std::span<const uint8_t,32768> l){light.assign_local_block_levels(l);ready=true;}
    void assign_resolved_block_light(std::span<const uint8_t,32768> l){auto next=light;next.assign_local_block_levels(l);light=std::move(next);ready=true;}
    bool restore_initial_sky_cache(std::span<const uint8_t> b,const Initial_Sky_Cache::Context& c,std::span<const bool> t){return Initial_Sky_Cache::restore(b,c,blocks.palette(),t,light);}
    bool set_all_sky_light(uint8_t v,std::array<bool,6>& faces){return light.fill_sky(v,&faces);}
    int get_column_top_opaque(int lx,int lz)const{++top_queries;return map[size_t(lz)*32+lx];}
    const Chunk_Height_Map& opaque_tops()const noexcept{return map;}
    void unpack_opaque_tops(std::array<int8_t,Chunk_Height_Map::count>& a)const{map.unpack(a); }
    void set_initial_direct_sky(std::span<const uint32_t> c,int base){light.set_initial_direct_sky(c,base);}
    void compact_light(){light.compact();}
};
struct Chunk_Manager{World_Generator* m_world_generator=nullptr;std::map<std::tuple<int,int,int>,Chunk> chunks;
    Chunk* get_chunk(int x,int y,int z){auto it=chunks.find({x,y,z});return it==chunks.end()?nullptr:&it->second;}};
struct Light_System {
    Chunk_Manager& owner;struct Sunlight_Height_Column{std::array<int16_t,1024> top{},generated{};bool generated_valid=false;bool top_valid=false;Light_Roof_History evicted_roofs;};
    std::unordered_map<uint64_t,Sunlight_Height_Column> m_sunlight_heightmap;
    static Initial_Sky_Cache::Snapshot make_initial_sky_cache(const Chunk&,const World_Generator&);
    static void initialize_worker_light(Chunk&,const World_Generator&,bool,const int* prepared=nullptr,bool capture_cache=false,bool skip_local=false);
    static void init_chunk_sky_light(Chunk&,const World_Generator&,bool,const int* prepared=nullptr);
    using Pos=Resolved_Sky_Proof::Position;
    using Digest=Resolved_Sky_Proof::Digest;
    std::map<Pos,Digest> saved;
    bool sample_saved_optics(std::span<const Pos> keys,std::span<Digest> out){
        for(size_t i=0;i<keys.size();++i){
            auto it=saved.find(keys[i]);out[i]=it==saved.end()?Resolved_Light_Proof::no_record:it->second;
        }
        return true;
    }
    std::optional<Digest> current_sky_proof(const Chunk&,bool,const Resolved_Sky_Proof::Stamp* expected=nullptr);
    void install_saved_roofs(Chunk&);
    bool adopt_resolved_arrival(Chunk&);
    bool adopt_resolved_sky_arrival(Chunk&);
    std::optional<Resolved_Sky_Proof::Digest> live_sky_dependency(const Chunk&,Resolved_Sky_Proof::Position,bool column_only=false);
    bool keep_resolved_sky_for_direct_pass(Chunk&);
    void refresh_sunlight_height_column(int,int);void refresh_sunlight_height_cell(int,int,int,int);
    void remember_evicted_roof(int,int,int);void discard_evicted_roof(int,int,int);
    size_t queued=0;void queue_sunlight_rebuild(int,int){++queued;}

};
#include "initial_sky_integration.inc"
static bool equal(const Chunk_Light_Grid& a,const Chunk_Light_Grid& b){std::vector<uint8_t> x,y;a.encode_light_payload(x);b.encode_light_payload(y);return x==y;}
int main(){int passed=0,total=0;auto check=[&](bool ok,const char* s){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<s<<'\n';};
    World_Generator gen;Chunk generated;generated.x=-2;generated.y=2;generated.z=3;
    generated.map.set(7,28);Light_System::init_chunk_sky_light(generated,gen,false);
    check(gen.calls==1024,"cold path computes terrain heights");auto seed=Light_System::make_initial_sky_cache(generated,gen);
    check(bool(seed),"generated direct seed cache created");
    Chunk loaded;loaded.x=generated.x;loaded.y=generated.y;loaded.z=generated.z;loaded.map=generated.map;loaded.seed=seed;
    gen.calls=0;Light_System::init_chunk_sky_light(loaded,gen,false);
    check(gen.calls==0&&loaded.top_queries==0&&!loaded.seed&&equal(generated.light,loaded.light),"warm path skips all 1024 height and local-top queries");
    Chunk stale;stale.x=generated.x;stale.y=generated.y;stale.z=generated.z;stale.map=generated.map;stale.seed=seed;
    ++gen.seed;gen.calls=0;Light_System::init_chunk_sky_light(stale,gen,false);check(gen.calls==1024,"changed seed recomputes");--gen.seed;
    Chunk no_sky;no_sky.seed=seed;gen.dim.has_sky_light=false;gen.calls=0;Light_System::init_chunk_sky_light(no_sky,gen,false);
    check(!no_sky.seed&&gen.calls==0&&no_sky.light.get_sky(0,0,0)==0,"no-sky dimension never imports seed");gen.dim.has_sky_light=true;
    {
        Chunk target;target.x=8;target.y=3;target.z=-9;
        target.sky_candidate=std::make_unique<Resolved_Sky_Proof::Candidate>();
        gen.calls=0;Light_System::initialize_worker_light(target,gen,false);
        check(gen.calls==0&&target.top_queries==0&&target.sky_candidate,"resolved sky skips direct seed even without an initial cache");
        Chunk_Manager scene;scene.m_world_generator=&gen;Light_System live{scene,{}};
        auto batch=std::make_shared<Light_Saved_Roofs>();
        Chunk_Height_Map tops;tops.fill(17);
        for(int cy:{9,10,11,12}){
            batch->layers.push_back({{8,cy,-9},{21,22},tops});
            live.saved[{8,cy,-9}]={21,22};
        }
        live.saved[{8,10,-9}]={30,31};
        scene.chunks[{8,11,-9}].map.fill(-1);
        auto& column=live.m_sunlight_heightmap[sunlight_column_key(8,-9)];
        Chunk_Height_Map edited;edited.fill(3);
        column.evicted_roofs.remember(12,edited,Resolved_Sky_Proof::Digest{31,32});
        column.top_valid=true;
        target.worker_roofs=batch;live.install_saved_roofs(target);
        const auto& roofs=column.evicted_roofs;
        check(!target.worker_roofs&&!column.top_valid&&roofs.find(9)&&(*roofs.find(9))[0]==17,"missing roof installed once after owner validation");
        check(!roofs.find(10)&&!roofs.find(11),"changed index and live upper chunk reject old worker roof");
        check(roofs.find(12)&&(*roofs.find(12))[0]==3,"newer unloaded roof wins over disk");
        live.refresh_sunlight_height_column(8,-9);
        check(column.top[0]==12*32+3,"cold roof participates in the actual sky height reduction");
    }
    Chunk_Manager manager;manager.m_world_generator=&gen;Light_System system{manager,{}};
    auto& surface=manager.chunks[{-2,2,3}];surface.map.fill(20);auto& roof=manager.chunks[{-2,3,3}];roof.map.fill(-1);roof.map.set(4,12);
    system.refresh_sunlight_height_column(-2,3);const auto k=sunlight_column_key(-2,3);auto old=system.m_sunlight_heightmap.at(k).top;
    check(old[4]==108&&old[5]==84,"bulk heightmap uses upper opaque cells");
    roof.map.set(4,-1);roof.map.set(5,10);surface.top_queries=roof.top_queries=0;
    system.refresh_sunlight_height_cell(-2,3,4,0);
    auto& top=system.m_sunlight_heightmap.at(k).top;
    check(top[4]==84&&top[5]==old[5]&&surface.top_queries==1&&roof.top_queries==1,"single-column removal leaves other queued edit untouched");
    system.refresh_sunlight_height_cell(-2,3,5,0);check(top[5]==106,"next column independently refreshed");
    auto before=top;system.refresh_sunlight_height_column(-2,3);check(top==before,"incremental and full height reduction agree");
    // A roof in an evicted upper layer still shadows a resident surface.
    system.remember_evicted_roof(-2,3,3);manager.chunks.erase({-2,3,3});
    system.refresh_sunlight_height_column(-2,3);
    check(top[5]==106&&top[4]==84,"evicted roof survives full height reduction");
    surface.map.set(5,3);system.refresh_sunlight_height_cell(-2,3,5,0);
    check(top[5]==106,"single-cell edit below evicted roof cannot remove its shadow");
    // A resident replacement is authoritative, even if an older summary remains.
    auto& replacement=manager.chunks[{-2,3,3}];replacement.map.fill(-1);
    system.refresh_sunlight_height_cell(-2,3,5,0);
    check(top[5]==67,"resident replacement overrides evicted summary");
    system.remember_evicted_roof(-2,3,3);manager.chunks.erase({-2,3,3});
    system.refresh_sunlight_height_column(-2,3);check(top[5]==67,"re-eviction replaces old roof rather than retaining maximum");
    // Removed procedural surface is also remembered, rather than reintroducing generator height.
    surface.map.fill(-1);system.remember_evicted_roof(-2,2,3);manager.chunks.erase({-2,2,3});
    system.refresh_sunlight_height_column(-2,3);
    check(top[5]==Config::world_min_y-1,"known empty evicted surface overrides procedural fallback");
    system.discard_evicted_roof(-2,2,3);system.refresh_sunlight_height_column(-2,3);
    check(system.queued==1&&top[5]==system.m_sunlight_heightmap.at(k).generated[5],"foreign authority drops old summary and schedules rebuild");
    system.discard_evicted_roof(-2,2,3);check(system.queued==1,"unknown summary does not schedule redundant rebuild");
    auto& first=manager.chunks[{8,4,-8}];first.map.fill(6);gen.calls=0;system.remember_evicted_roof(8,4,-8);
    check(gen.calls==0&&!system.m_sunlight_heightmap.at(sunlight_column_key(8,-8)).top_valid,"first eviction does not compute terrain or lighting");
    manager.chunks.erase({8,4,-8});system.refresh_sunlight_height_cell(8,-8,0,0);
    check(system.m_sunlight_heightmap.at(sunlight_column_key(8,-8)).top[0]==134,"lazy first lookup reconstructs retained roof");
    // No-ground sky still respects observed roofs, but has no terrain fallback.
    gen.dim.ground=false;system.refresh_sunlight_height_column(-2,3);
    check(top[5]==Config::world_min_y-1,"no-ground dimension has no procedural roof fallback");gen.dim.ground=true;
    // Compare complete and one-cell reductions with an independent scalar
    // maximum across resident/evicted/unknown layers. Negative Y included.
    uint32_t random=0x387fabb1u;auto next_random=[&](){random=random*1664525u+1013904223u;return random;};
    for(int trial=0;trial<32;++trial){
        const int cx=200+trial,cz=-100-trial;const auto col_key=sunlight_column_key(cx,cz);
        std::array<std::array<int8_t,1024>,6> truth{};std::array<bool,6> known{};
        for(int j=0;j<6;++j){const int cy=j-2;known[j]=next_random()%3!=0;if(!known[j])continue;
            auto& c=manager.chunks[{cx,cy,cz}];
            for(auto& v:truth[j])v=int8_t((next_random()>>16)%33)-1;
            c.map.assign(truth[j]);
            if(next_random()&1u){system.remember_evicted_roof(cx,cy,cz);manager.chunks.erase({cx,cy,cz});}
        }
        system.refresh_sunlight_height_column(cx,cz);auto& col=system.m_sunlight_heightmap.at(col_key);
        bool ok=true;for(size_t i=0;i<1024;++i){
            int want=Config::world_min_y-1;
            const int gy=floor_div_chunk(col.generated[i],32),gj=gy+2;
            if(gj<0||gj>=6||!known[gj])want=col.generated[i];
            for(int j=0;j<6;++j)if(known[j]&&truth[j][i]>=0)want=std::max(want,(j-2)*32+truth[j][i]);
            ok&=col.top[i]==want;
            if(i%31==0){system.refresh_sunlight_height_cell(cx,cz,int(i%32),int(i/32));ok&=col.top[i]==want;}
        }
        check(ok,"random mixed-residency roof reduction matches scalar reference");
    }
    Chunk emitting;emitting.x=-2;emitting.y=2;emitting.z=3;emitting.blocks.ids={0,3};emitting.blocks.flat[0]=3;
    gen.calls=0;Light_System::initialize_worker_light(emitting,gen,false,nullptr,true);
    check(gen.calls==1024&&emitting.blocks.unpack_calls==1&&emitting.ready&&emitting.seed&&emitting.light.get_block(1,0,0)==14,"cold worker captures exact local contribution");
    Chunk warm;warm.x=emitting.x;warm.y=emitting.y;warm.z=emitting.z;warm.blocks=emitting.blocks;warm.blocks.unpack_calls=0;warm.seed=emitting.seed;warm.optical=emitting.optical;
    gen.calls=0;Light_System::initialize_worker_light(warm,gen,false);
    check(gen.calls==0&&warm.blocks.unpack_calls==0&&warm.ready&&!warm.seed&&equal(warm.light,emitting.light),"warm worker avoids terrain and local wave, releases snapshot");
    Chunk changed_light;changed_light.x=emitting.x;changed_light.y=emitting.y;changed_light.z=emitting.z;changed_light.blocks=emitting.blocks;changed_light.blocks.unpack_calls=0;changed_light.seed=emitting.seed;
    Block_Registry::get_instance().emission[3]=8;gen.calls=0;Light_System::initialize_worker_light(changed_light,gen,false);
    check(gen.calls==0&&changed_light.blocks.unpack_calls==1&&changed_light.light.get_block(1,0,0)==7,"changed emission recomputes local only");
    Block_Registry::get_instance().emission[3]=15;
    Chunk dark;dark.blocks=emitting.blocks;dark.blocks.unpack_calls=0;gen.dim.has_sky_light=false;gen.calls=0;
    Light_System::initialize_worker_light(dark,gen,false,nullptr,true);
    check(dark.ready&&dark.seed&&gen.calls==0&&dark.light.get_sky(0,0,0)==0&&dark.light.get_block(1,0,0)==14,"no-sky dimension stores local field");
    Chunk dark_warm;dark_warm.blocks=dark.blocks;dark_warm.blocks.unpack_calls=0;dark_warm.seed=dark.seed;dark_warm.optical=dark.optical;
    Light_System::initialize_worker_light(dark_warm,gen,false);
    check(dark_warm.ready&&dark_warm.blocks.unpack_calls==0&&equal(dark_warm.light,dark.light),"no-sky warm cache");
    gen.dim.has_sky_light=true;
    namespace P=Resolved_Light_Proof;
    Chunk incoming;incoming.x=-9;incoming.y=1;incoming.z=-4;incoming.light.set_sky(0,0,0,11);
    P::Stamp stamp;stamp.center={incoming.x,incoming.y,incoming.z};
    std::array<P::D::Position,P::D::count> halo;
    P::D::neighbours(stamp.center,halo);
    for(size_t i=0;i<P::count;++i)stamp.optics[i]={i+3,i*11+5};
    incoming.optical=stamp.optics[0];
    for(size_t i=0;i<halo.size();++i){const auto p=halo[i];manager.chunks[{p[0],p[1],p[2]}].optical=stamp.optics[i+1];}
    auto candidate=[&]{incoming.candidate=std::make_unique<P::Candidate>();incoming.candidate->stamp=stamp;incoming.candidate->levels.fill(7);};
    candidate();check(system.adopt_resolved_arrival(incoming)&&!incoming.candidate&&incoming.ready&&incoming.light.get_block(0,0,0)==7&&incoming.light.get_sky(0,0,0)==11,"confirmed halo adopts field and preserves sky");
    auto p=halo[0];auto key=std::make_tuple(p[0],p[1],p[2]);
    manager.chunks[key].optical.reset();candidate();incoming.ready=false;incoming.light.clear_block();
    check(!system.adopt_resolved_arrival(incoming)&&!incoming.ready&&incoming.light.get_block(0,0,0)==0,"unsaved optical edit rejects candidate");
    manager.chunks[key].optical=P::Digest{44,55};candidate();
    check(!system.adopt_resolved_arrival(incoming)&&incoming.light.get_block(0,0,0)==0,"different resident digest rejects candidate");
    manager.chunks.erase(key);candidate();check(!system.adopt_resolved_arrival(incoming),"unloaded neighbour rejects disk-only field");
    system.saved[p]=stamp.optics[1];candidate();
    check(system.adopt_resolved_arrival(incoming)&&incoming.light.get_block(0,0,0)==7,"persisted external source restores with neighbour unloaded");
    system.saved[p]={8,9};candidate();check(!system.adopt_resolved_arrival(incoming),"changed unloaded emitter rejects stale worker proof");
    system.saved.clear();
    const P::Digest opaque_zero{1001,1002};
    auto classify=[&]{incoming.candidate->safe_absent=P::safe_absent_mask(incoming.candidate->stamp,incoming.candidate->levels,opaque_zero);};
    auto dark_candidate=[&]{candidate();incoming.candidate->levels.fill(0);classify();};
    dark_candidate();check(system.adopt_resolved_arrival(incoming)&&incoming.ready&&incoming.light.get_block(0,0,0)==0&&incoming.light.get_sky(0,0,0)==11,"zero complete field can be adopted with missing neighbour");
    system.saved[p]={81,91};dark_candidate();
    check(!system.adopt_resolved_arrival(incoming),"zero field cannot conceal a newly committed unloaded emitter");
    system.saved.clear();
    manager.chunks[key].optical.reset();dark_candidate();check(!system.adopt_resolved_arrival(incoming),"zero field still rejects unknown resident optics");
    manager.chunks[key].optical=P::Digest{90,91};dark_candidate();check(!system.adopt_resolved_arrival(incoming),"zero field rejects changed resident optics");
    manager.chunks.erase(key);candidate();incoming.candidate->levels.fill(0);incoming.candidate->levels.back()=1;classify();
    check(!system.adopt_resolved_arrival(incoming),"one nonzero voxel disables absent-neighbour shortcut");
    auto opaque_candidate=[&]{candidate();incoming.candidate->stamp.optics[1]=opaque_zero;classify();};
    opaque_candidate();check(system.adopt_resolved_arrival(incoming)&&incoming.light.get_block(0,0,0)==7,"missing fully opaque non-emitting chunk is safe for nonzero field");
    auto p2=halo[1];auto key2=std::make_tuple(p2[0],p2[1],p2[2]);manager.chunks.erase(key2);
    opaque_candidate();check(!system.adopt_resolved_arrival(incoming),"another missing nonopaque dependency rejects nonzero field");
    manager.chunks[key2].optical=stamp.optics[2];manager.chunks[key].optical.reset();opaque_candidate();
    check(!system.adopt_resolved_arrival(incoming),"opaque stamp cannot bypass unknown present neighbour");
    manager.chunks[key].optical=stamp.optics[1];incoming.optical.reset();candidate();check(!system.adopt_resolved_arrival(incoming),"changed center rejects candidate");
    incoming.optical=stamp.optics[0];candidate();incoming.candidate->stamp.center[0]++;check(!system.adopt_resolved_arrival(incoming),"candidate cannot cross positions");
    check(!system.adopt_resolved_arrival(incoming),"candidate consumed exactly once");
    Chunk deferred;deferred.blocks=emitting.blocks;deferred.blocks.unpack_calls=0;deferred.optical=emitting.optical;
    Light_System::initialize_worker_light(deferred,gen,false,nullptr,false,true);
    check(!deferred.ready&&deferred.blocks.unpack_calls==0&&deferred.light.get_block(0,0,0)==0,"candidate path defers cold local wave without publishing external light");
    namespace S=Resolved_Sky_Proof;
    Chunk sky;sky.x=12;sky.y=Config::world_max_chunk_y-2;sky.z=-7;
    S::Stamp ss;ss.center={sky.x,sky.y,sky.z};ss.optics.resize(S::dependency_count(ss.center));
    for(size_t i=0;i<ss.optics.size();++i){auto p=S::key_at(ss.center,i);ss.optics[i]={i+1024,i+2048};
        if(p==ss.center)sky.optical=ss.optics[i];else manager.chunks[{p[0],p[1],p[2]}].optical=ss.optics[i];}
    auto sc=[&](uint8_t level){sky.sky_candidate=std::make_unique<S::Candidate>();sky.sky_candidate->stamp=ss;sky.sky_candidate->levels.fill(level);};
    sky.light.set_block(0,0,0,9);sc(14);
    check(system.adopt_resolved_sky_arrival(sky)&&!sky.sky_candidate&&sky.light.get_sky(0,0,0)==14&&sky.light.get_block(0,0,0)==9,"sky adoption preserves block channel");
    sc(0);sky.sky_candidate->levels.back()=15;
    check(system.adopt_resolved_sky_arrival(sky)&&sky.light.get_sky(0,0,0)==0&&sky.light.get_sky(31,31,31)==15&&sky.light.get_block(0,0,0)==9,"nonuniform sky publication");
    auto far=S::key_at(ss.center,0);auto far_key=std::make_tuple(far[0],far[1],far[2]);
    manager.chunks[far_key].optical.reset();sc(15);check(!system.adopt_resolved_sky_arrival(sky)&&sky.light.get_sky(0,0,0)==0,"unsaved high roof rejects sky");
    manager.chunks.erase(far_key);sc(0);check(!system.adopt_resolved_sky_arrival(sky),"absent high roof rejects even zero sky");
    manager.chunks[far_key].optical=ss.optics[0];sc(15);sky.sky_candidate->stamp.optics.pop_back();check(!system.adopt_resolved_sky_arrival(sky),"truncated dependency proof rejected");
    sc(15);gen.dim.has_sky_light=false;check(!system.adopt_resolved_sky_arrival(sky),"no-sky dimension rejects field");gen.dim.has_sky_light=true;
    sc(15);sky.optical.reset();check(!system.adopt_resolved_sky_arrival(sky),"center edit rejects sky");
    sky.optical=ss.optics[0];for(size_t i=0;i<ss.optics.size();++i){auto p=S::key_at(ss.center,i);if(p==ss.center)sky.optical=ss.optics[i];else manager.chunks[{p[0],p[1],p[2]}].optical=ss.optics[i];}
    sc(14);check(system.adopt_resolved_sky_arrival(sky)&&system.keep_resolved_sky_for_direct_pass(sky)&&sky.light.get_sky(0,0,0)==14,"unchanged final sky survives queued direct pass");
    check(system.keep_resolved_sky_for_direct_pass(sky)&&system.keep_resolved_sky_for_direct_pass(sky),"direct-pass proof persists across repeated unchanged passes");
    sc(14);check(system.adopt_resolved_sky_arrival(sky),"second valid sky adoption");
    manager.chunks[far_key].optical.reset();check(!system.keep_resolved_sky_for_direct_pass(sky),"new unsaved roof edit revokes direct-pass shortcut");
    manager.chunks[far_key].optical=ss.optics[0];sc(14);check(system.adopt_resolved_sky_arrival(sky),"third valid sky adoption");
    manager.chunks.erase(far_key);check(!system.keep_resolved_sky_for_direct_pass(sky),"missing roof revokes direct-pass shortcut");
    manager.chunks[far_key].optical=ss.optics[0];sc(14);check(system.adopt_resolved_sky_arrival(sky),"fourth valid sky adoption");
    sky.set_sky_light(0,0,0,9);check(!system.keep_resolved_sky_for_direct_pass(sky),"local sky write clears shortcut");

    // The high roof is outside the attenuating halo; its exact map + digest
    // survives eviction. Lower neighbouring geometry still must be resident.
    sc(14);check(system.adopt_resolved_sky_arrival(sky),"valid proof before high roof eviction");
    system.remember_evicted_roof(far[0],far[1],far[2]);manager.chunks.erase(far_key);
    check(system.keep_resolved_sky_for_direct_pass(sky),"observed high roof can be evicted without invalidating proof");
    sc(14);check(system.adopt_resolved_sky_arrival(sky),"high roof history can validate a fresh cached field");
    manager.chunks[far_key].optical.reset();
    check(!system.keep_resolved_sky_for_direct_pass(sky),"unknown resident replacement overrides known evicted digest");
    sc(14);check(!system.adopt_resolved_sky_arrival(sky),"cannot adopt with unknown replacement");
    system.remember_evicted_roof(far[0],far[1],far[2]);manager.chunks.erase(far_key);
    sc(14);check(!system.adopt_resolved_sky_arrival(sky),"re-eviction with unknown optics erases older digest");
    manager.chunks[far_key].optical=ss.optics[0];system.remember_evicted_roof(far[0],far[1],far[2]);manager.chunks.erase(far_key);
    sc(14);check(system.adopt_resolved_sky_arrival(sky),"restored roof history validates again");
    system.discard_evicted_roof(far[0],far[1],far[2]);
    check(!system.keep_resolved_sky_for_direct_pass(sky),"GPU authority revokes retained roof proof");
    manager.chunks[far_key].optical=ss.optics[0];
    const auto near=S::key_at(ss.center,9);const auto near_key=std::make_tuple(near[0],near[1],near[2]);
    sc(14);check(system.adopt_resolved_sky_arrival(sky),"valid proof before halo eviction");
    system.remember_evicted_roof(near[0],near[1],near[2]);manager.chunks.erase(near_key);
    check(!system.keep_resolved_sky_for_direct_pass(sky),"roof alone cannot prove absent halo geometry");
    sc(14);check(!system.adopt_resolved_sky_arrival(sky),"fresh candidate also rejects absent halo geometry");
    system.saved[near]=ss.optics[size_t(Config::world_max_chunk_y-near[1])*9+(near[2]-ss.center[2]+1)*3+near[0]-ss.center[0]+1];
    sc(14);check(system.adopt_resolved_sky_arrival(sky)&&system.keep_resolved_sky_for_direct_pass(sky),"shaded sky restores without nonopaque neighbour in memory");
    system.saved[near]={42,53};check(!system.keep_resolved_sky_for_direct_pass(sky),"offscreen change revokes retained sky");
    system.saved.clear();
    manager.chunks[near_key].optical=ss.optics[9];sc(14);
    check(system.adopt_resolved_sky_arrival(sky),"proof restored after halo reload");
    manager.chunks[far_key].optical=S::Digest{1,2};
    check(!system.keep_resolved_sky_for_direct_pass(sky)&&!sky.direct_proof,"changed digest revokes compact certificate");
    manager.chunks[far_key].optical=ss.optics[0];
    check(!system.keep_resolved_sky_for_direct_pass(sky),"revoked proof never resurrects without field adoption");
    sc(14);check(system.adopt_resolved_sky_arrival(sky),"adoption reinstates certificate");
    gen.dim.has_sky_light=false;check(!system.keep_resolved_sky_for_direct_pass(sky),"dimension without sky invalidates certificate");gen.dim.has_sky_light=true;
    // An evicted fully opaque near dependency retains both its roof and its
    // content digest. No light path can enter or exit it.
    const auto previous_near=ss.optics[9];
    ss.optics[9]=Light_Optical_Digest::opaque_zero();
    auto& opaque_near=manager.chunks[near_key];opaque_near.optical=ss.optics[9];opaque_near.map.fill(31);
    sc(14);check(system.adopt_resolved_sky_arrival(sky),"opaque halo proof before eviction");
    system.remember_evicted_roof(near[0],near[1],near[2]);manager.chunks.erase(near_key);
    check(system.keep_resolved_sky_for_direct_pass(sky),"known opaque halo eviction preserves proof");
    sc(14);check(system.adopt_resolved_sky_arrival(sky),"fresh cache accepts retained opaque halo");
    manager.chunks[near_key].optical.reset();sc(14);
    check(!system.adopt_resolved_sky_arrival(sky),"unknown live replacement defeats opaque history");
    manager.chunks.erase(near_key);system.discard_evicted_roof(near[0],near[1],near[2]);sc(14);
    check(!system.adopt_resolved_sky_arrival(sky),"GPU claim revokes opaque halo history");
    ss.optics[9]=previous_near;manager.chunks[near_key].optical=previous_near;
    // Saturation is derived from the actual target optical layout. No arbitrary
    // zero field or field with an intermediate level can claim column-only.
    {
        Blocks air,stone,mix;
        air.ids={0};air.flat.fill(0);stone.ids={1,2};stone.flat.fill(1);stone.flat[9]=2;
        mix.ids={0,1};mix.flat.fill(0);mix.flat[3]=1;
        S::Levels levels;levels.fill(15);
        const auto t=sky_optics();
        check(Light_Live_Sky_Proof::saturated(air,t,levels)&&air.unpack_calls==0,"open air saturation needs no unpack");
        levels[123]=14;check(!Light_Live_Sky_Proof::saturated(air,t,levels),"intermediate level rejects air saturation");
        levels.fill(0);check(!Light_Live_Sky_Proof::saturated(air,t,levels),"dark transparent target is not saturated");
        check(Light_Live_Sky_Proof::saturated(stone,t,levels)&&stone.unpack_calls==0,"opaque target saturation needs no unpack");
        levels.fill(15);levels[3]=0;
        check(Light_Live_Sky_Proof::saturated(mix,t,levels)&&mix.unpack_calls==1,"mixed exact saturated field");
        check(Light_Live_Sky_Proof::saturated(mix,t,levels,mix.flat)&&mix.unpack_calls==1,"reuse existing dense optics without unpack");
        levels[4]=0;check(!Light_Live_Sky_Proof::saturated(mix,t,levels,mix.flat),"shaded transparent voxel rejects column shortcut");
        levels[4]=15;levels[3]=15;check(!Light_Live_Sky_Proof::saturated(mix,t,levels,mix.flat),"lit opaque voxel rejects column shortcut");
        levels[3]=0;levels[4]=1;check(!Light_Live_Sky_Proof::saturated(mix,t,levels)&&mix.unpack_calls==1,"intermediate mixed field rejected before unpack");
        const auto valid=Light_Live_Sky_Proof::world_cells({0,Config::world_max_chunk_y,0});
        levels.fill(0);std::fill_n(levels.begin(),valid,uint8_t(15));
        check(Light_Live_Sky_Proof::saturated(air,t,levels,{},valid),"partial world top can be saturated");
        if(valid<levels.size()){levels[valid]=15;check(!Light_Live_Sky_Proof::saturated(air,t,levels,{},valid),"invalid upper cells must remain dark");}
        mix.ids.push_back(99);check(!Light_Live_Sky_Proof::saturated(mix,t,levels),"unknown ID rejects saturation");
    }
    {
        Chunk_Manager isolated;isolated.m_world_generator=&gen;Light_System column_system{isolated,{}};
        Chunk target;target.x=-25;target.y=Config::world_max_chunk_y-3;target.z=9;
        target.blocks.ids={0};target.blocks.flat.fill(0);
        S::Stamp full;full.center={target.x,target.y,target.z};full.optics.resize(S::dependency_count(full.center));
        for(size_t i=0;i<full.optics.size();++i)full.optics[i]={i+11,i+999};
        const auto own_count=S::column_dependency_count(full.center);
        for(size_t i=0;i<own_count;++i){auto p=S::column_key_at(full.center,i);auto d=full.optics[S::column_index(i)];
            if(p==full.center)target.optical=d;else isolated.chunks[{p[0],p[1],p[2]}].optical=d;}
        auto make=[&](){target.sky_candidate=std::make_unique<S::Candidate>();auto& c=*target.sky_candidate;
            c.stamp=full;c.levels.fill(15);c.column_only=Light_Live_Sky_Proof::saturated(target.blocks,sky_optics(),c.levels);};
        make();check(column_system.adopt_resolved_sky_arrival(target)&&target.direct_proof->column_only,"saturated field adopts with all lateral and lower neighbors missing");
        check(column_system.keep_resolved_sky_for_direct_pass(target),"column proof survives missing neighbors on repeat");
        auto lateral=S::key_at(full.center,0);isolated.chunks[{lateral[0],lateral[1],lateral[2]}].optical=S::Digest{1,2};
        check(column_system.keep_resolved_sky_for_direct_pass(target),"lateral optical edit cannot change saturated field");
        const auto upper=S::column_key_at(full.center,own_count-2);const auto uk=std::make_tuple(upper[0],upper[1],upper[2]);
        column_system.remember_evicted_roof(upper[0],upper[1],upper[2]);isolated.chunks.erase(uk);
        check(column_system.keep_resolved_sky_for_direct_pass(target),"immediate upper transparent roof history sufficient");
        make();check(column_system.adopt_resolved_sky_arrival(target),"fresh saturated adoption with evicted upper layer");
        isolated.chunks[uk].optical.reset();check(!column_system.keep_resolved_sky_for_direct_pass(target),"unknown live upper replacement overrides history");
        make();check(!column_system.adopt_resolved_sky_arrival(target),"unknown own column rejects fresh certificate");
        isolated.chunks.erase(uk);column_system.discard_evicted_roof(upper[0],upper[1],upper[2]);
        make();check(!column_system.adopt_resolved_sky_arrival(target),"GPU ownership revokes own upper history");
        isolated.chunks[uk].optical=full.optics[S::column_index(own_count-2)];
        make();check(column_system.adopt_resolved_sky_arrival(target),"known upper replacement reinstates certificate");
        isolated.chunks[uk].optical=S::Digest{88,99};check(!column_system.keep_resolved_sky_for_direct_pass(target),"own roof edit revokes column proof");
        isolated.chunks[uk].optical=full.optics[S::column_index(own_count-2)];make();target.sky_candidate->stamp.optics.pop_back();
        check(!column_system.adopt_resolved_sky_arrival(target),"malformed full stamp rejected in column mode");
        make();target.optical.reset();check(!column_system.adopt_resolved_sky_arrival(target),"target edit rejects column-only field");
        target.optical=full.optics[S::column_index(own_count-1)];make();target.sky_candidate->levels[0]=14;
        target.sky_candidate->column_only=Light_Live_Sky_Proof::saturated(target.blocks,sky_optics(),target.sky_candidate->levels);
        check(!column_system.adopt_resolved_sky_arrival(target),"shaded field retains strict halo requirements");
        bool indices=true;
        for(int y=Config::world_min_chunk_y;y<=Config::world_max_chunk_y;++y){S::Position p{0,y,0};const auto n=S::column_dependency_count(p);
            indices&=n>0&&S::column_key_at(p,n-1)==p&&S::column_key_at(p,0)==S::Position{0,Config::world_max_chunk_y,0};}
        check(indices,"column dependency subset correct across all world layers");
    }
    // Generation and storage use the same canonical hash. Uniform optically
    // equivalent materials require no dense unpack, even on the air path.
    Chunk air;air.blocks.ids={0};air.blocks.flat.fill(0);
    Light_System::initialize_worker_light(air,gen,true);
    check(air.optical==Light_Optical_Digest::uniform(16)&&air.blocks.unpack_calls==0,"generated air has canonical digest without unpack");
    Chunk solid;solid.blocks.ids={1,2};solid.blocks.flat.fill(1);solid.blocks.flat[3]=2;
    Light_System::initialize_worker_light(solid,gen,false);
    check(solid.optical==Light_Optical_Digest::opaque_zero()&&solid.blocks.unpack_calls==0,"equivalent opaque palette has canonical digest without unpack");
    Chunk mixed; mixed.blocks.ids={0,1};mixed.blocks.flat.fill(0);mixed.blocks.flat[123]=1;
    Light_System::initialize_worker_light(mixed,gen,false);
    check(mixed.optical.has_value()&&mixed.blocks.unpack_calls==1,"generated mixed optics fingerprinted once");
    const auto mixed_before=mixed.optical;Light_System::initialize_worker_light(mixed,gen,false);
    check(mixed.optical==mixed_before&&mixed.blocks.unpack_calls==1,"existing worker fingerprint never recomputed");
    Chunk invalid;invalid.blocks.ids={0,99};invalid.blocks.flat[0]=99;
    Light_System::initialize_worker_light(invalid,gen,false);
    check(!invalid.optical,"unknown optical ID cannot create a proof");
    // A positive light field can be independent of ALL neighbouring chunks.
    // Reuse the exact local cache to prove equality without solving again.
    Chunk self;self.x=emitting.x;self.y=emitting.y;self.z=emitting.z;
    self.blocks=emitting.blocks;self.blocks.unpack_calls=0;self.seed=emitting.seed;self.optical=emitting.optical;
    self.candidate=std::make_unique<P::Candidate>();self.candidate->stamp.center={self.x,self.y,self.z};
    self.candidate->stamp.optics[0]=*self.optical;
    for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)
        self.candidate->levels[(y*32+z)*32+x]=emitting.light.get_block(x,y,z);
    auto self_candidate=*self.candidate;
    Light_System::initialize_worker_light(self,gen,false,nullptr,false,true);
    check(self.candidate&&self.candidate->safe_absent==((uint32_t{1}<<P::count)-2)&&self.blocks.unpack_calls==0,
        "cached local equals nonzero final field: all absent neighbours safe without a new solve");
    check(system.adopt_resolved_arrival(self)&&equal(self.light,emitting.light),"self-contained positive field adopted with missing halo");
    self.candidate=std::make_unique<P::Candidate>(self_candidate);self.candidate->levels[32767]=1;
    self.seed=emitting.seed;Light_System::initialize_worker_light(self,gen,false,nullptr,false,true);
    check(self.candidate->safe_absent==0&&!system.adopt_resolved_arrival(self),"single different voxel rejects local equality shortcut");
    self.candidate=std::make_unique<P::Candidate>(self_candidate);self.seed=emitting.seed;
    Light_System::initialize_worker_light(self,gen,false,nullptr,false,true);
    std::array<P::D::Position,P::D::count> self_halo;P::D::neighbours(self_candidate.stamp.center,self_halo);
    const auto sh=self_halo[0];manager.chunks[{sh[0],sh[1],sh[2]}].optical.reset();
    check(!system.adopt_resolved_arrival(self),"local equality cannot bypass unknown present neighbour");
    manager.chunks.erase({sh[0],sh[1],sh[2]});
    // Dense rank storage handles insertion order, removal and world limits.
    Light_Roof_History history;Chunk_Height_Map hm;
    for(int y=Config::world_max_chunk_y;y>=Config::world_min_chunk_y;--y){
        hm.fill((y-Config::world_min_chunk_y)%32);history.remember(y,hm,S::Digest{uint64_t(y),3});
    }
    bool rank_ok=true;
    for(int y=Config::world_min_chunk_y;y<=Config::world_max_chunk_y;++y){
        rank_ok&=history.find(y)&&(*history.find(y))[0]==(y-Config::world_min_chunk_y)%32&&history.optics(y)==S::Digest{uint64_t(y),3};
        if(y%2==0)history.forget(y);
    }
    check(rank_ok,"packed roof rank lookup across all vertical layers");
    rank_ok=true;
    for(int y=Config::world_min_chunk_y;y<=Config::world_max_chunk_y;++y){
        if(y%2==0)rank_ok&=!history.find(y)&&!history.optics(y);
        else rank_ok&=history.find(y)&&(*history.find(y))[0]==(y-Config::world_min_chunk_y)%32&&history.optics(y)==S::Digest{uint64_t(y),3};
    }
    check(rank_ok,"packed roof rank stays correct after alternating removals");
    history.remember(INT32_MIN,hm);history.remember(INT32_MAX,hm);history.forget(INT32_MAX);
    check(!history.find(INT32_MIN)&&!history.find(INT32_MAX)&&!history.optics(INT32_MAX),"invalid height cannot shift presence mask");
    std::cout<<"RESULT "<<passed<<'/'<<total<<" passed\n";return passed!=total;
}
