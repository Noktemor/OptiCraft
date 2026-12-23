// Production-linked two-release shrine proof.
// Stage 125: python3 tools/link_mesh_fixture.py BUILD /tmp/jungle125 tests/integration/jungle_shrine_stage125.cpp
// Run from BUILD: /tmp/jungle125 /tmp/jungle-off-stage125.bin
// For prior ordered-byte reference, link only jungle_shrine_compare.cpp against Stage 124,
// run from that BUILD with /tmp/jungle-stage124.bin, and cmp the two outputs.
#include "rendering/atlas/Atlas_Registry.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/World_Generator.h"
#include "world/structures/Temple_Regions.h"
#include "world/structures/Temple_Layout.h"
#include <array>
#include <chrono>
#include <filesystem>
#include <thread>
#include "core/game/World_Catalog.h"
#include "entities/player/Player.h"
#include "physics/Raycast.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Container_Session.h"
#include "world/logic/Logic_Manager.h"
#include "world/logic/Copper_Gates.h"
#include "world/storage/World_File.h"
#include "world/structures/Temple_Loot.h"
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <tuple>
using B=Block_Types;
using V=glm::ivec3;
using Key=std::tuple<int,int,int>;
using Words=std::vector<uint32_t>;
struct Value{B id;uint8_t meta;bool operator==(const Value&)const=default;};
using Cells=std::map<Key,Value>;
V section(V p){return {Dungeon_Regions::floor_div(p.x,32),Dungeon_Regions::floor_div(p.y,32),Dungeon_Regions::floor_div(p.z,32)};}
Key key(V p){return {p.x,p.y,p.z};}
void check(bool yes,const char* why){if(!yes)throw std::runtime_error(why);}
Cells fold(const Words& words,V sector,const Cells* relevant=nullptr) {
    Cells map;
    for(uint32_t w:words){
        const auto p=key(sector*32+V{int((w>>16u)&31),int((w>>26u)&31),int((w>>21u)&31)});
        if(relevant&&!relevant->contains(p))continue;
        if(w&0x80000000u){
            if(!Gpu_Native_Flora::marker(w)&&!Gpu_Tree_Overlay::marker(w)&&!Gpu_Tree_Overlay::air_write(w))
                if(auto it=map.find(p);it!=map.end())it->second.meta=uint8_t(w);
        }else map[p]={B(w&0xffffu),0};
    }
    return map;
}
std::optional<V> site(World_Generator& g,unsigned seed,int rx,int rz){
    if(!Temple_Regions::candidate(seed,rx,rz)&&!Temple_Regions::extra_candidate(seed,rx,rz))return {};
    const auto [x,z]=Temple_Regions::centre(seed,rx,rz);const auto y=g.get_height(x,z);
    if(g.get_biome_name(x,y+1,z)!="Jungle")return {};
    const V origin{x-24,y-5,z-24};
    auto a=g.temple_chest_info(origin.x+20,origin.y+6,origin.z+24),b=g.temple_chest_info(origin.x+24,origin.y+7,origin.z+20);
    return a&&b&&a->kind==Temple_Kind::JungleShrine&&b->kind==Temple_Kind::JungleShrine&&!a->hidden&&b->hidden?
        std::optional<V>(origin):std::nullopt;
}
#ifdef OC_JUNGLE_125
#include "world/structures/Jungle_Shrine_Puzzle.h"
namespace J=Jungle_Shrine_Puzzle;
constexpr B door=J::gate;
constexpr V v(J::Position p){return {p.x,p.y,p.z};}
constexpr V door_offset=v(J::door),sun_offset=v(J::sun),shade_offset=v(J::shade),meter_offset=v(J::meter),wire_offset=v(J::flank);
constexpr V open_box{20,6,24}, hidden_box{24,7,20}, clue_pos=v(J::clue);
constexpr bool dogleg=door_offset.x!=hidden_box.x;
namespace fs=std::filesystem;
struct Temp {
    fs::path here=fs::current_path(),dir=fs::temp_directory_path()/("oc-jungle-shrine-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Temp(){check(fs::create_directory(dir),"new temporary witness");}
    ~Temp(){std::error_code e;fs::current_path(here,e);fs::remove_all(dir,e);}
};
void settings(){
    Temp witness;fs::current_path(witness.dir);
    World_Settings initial;initial.name="Legacy Jungle Shrine";initial.generation_algorithm=9;
    initial.generation_folder="Classic";initial.classic_landmarks=true;initial.dimension="overworld";
    World_File file("world.json");check(file.save(initial),"save old without gate");
    const auto bytes=[](){std::ifstream in("world.json");return std::string(std::istreambuf_iterator<char>(in),{});};
    const auto old=bytes();check(old.find("jungle_shrine_puzzles")==std::string::npos,"old preference absent");
    const auto read=[](const char* name){World_Settings st;st.jungle_shrine_puzzles=true;check(World_File(name).load(st),"load settings");return st;};
    check(!read("world.json").jungle_shrine_puzzles,"old world puzzle mode off");
    check(file.save(read("world.json"))&&old==bytes(),"exact old bytes");
    for(const auto* field:{"0","2","-1","01","1e0","1.0","true","null",R"([1])",R"("1")",R"({"v":1})",R"(1,"jungle_shrine_puzzles":0)"}){
        auto row=old;row.insert(1,std::string(R"("jungle_shrine_puzzles":)")+field+",");
        std::ofstream("invalid.json")<<row;
        check(!read("invalid.json").jungle_shrine_puzzles,"nonexact, malformed and duplicate ignored");
    }
    std::ofstream("invalid.json")<<std::string(R"({"extension":{"jungle_shrine_puzzles":1},)")+old.substr(1);
    check(!read("invalid.json").jungle_shrine_puzzles,"nested gate ignored");
    std::string err;const auto fresh=World_Catalog::create_world("Fresh Jungle Trial","31337",true,"Classic","overworld","Plains",err);
    check(fresh&&err.empty(),"real catalog creates");
    World_File created(World_Catalog::world_path(*fresh)/"world.json");World_Settings st;
    check(created.load(st)&&st.jungle_shrine_puzzles&&st.generation_algorithm==9,"new opt-in persisted");
    for(const auto* dim:{"end","nether","overworld"}){
        st.dimension=dim;check(created.save(st)&&created.load(st)&&st.jungle_shrine_puzzles,"gate retained through dimension metadata");
    }
    std::cout<<"PASS strict absent/false/true/new catalog, malformed, duplicate, nested and dimension gate\n";
}
void natural_owners(V o){
    using namespace std::chrono_literals;
    Temp w;
    World_File file(w.dir/"world.json");
    World_Settings st;st.name="Natural jungle shrine authenticated circuit";st.generation_algorithm=9;st.generation_folder="Classic";
    st.classic_landmarks=true;st.heathwatch_landmarks=true;st.jungle_shrine_puzzles=true;st.dimension="overworld";st.seed=31337u;
    check(file.save(st),"prepare fresh enabled copy");
    auto g=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Overworld);
    g->set_generation_algorithm(9);g->set_classic_landmarks(true);g->set_heathwatch_landmarks(true);g->set_jungle_shrine_puzzles(true);
    const auto d=o+door_offset,b=o+open_box,h=o+hidden_box, a=o+sun_offset, s=o+shade_offset, m=o+meter_offset, f=o+wire_offset;
    const std::vector<V> required{d,d+V{0,1,0},b,h,a,s,m,f,o+clue_pos};
    const auto prep=[&](Chunk_Manager& chunks){
        chunks.set_world_generator(g);chunks.set_world_storage(file,g->get_storage_key());
        chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
        chunks.set_load_radius(2);chunks.set_vertical_radius(2);
        const auto end=std::chrono::steady_clock::now()+65s;
        while(std::chrono::steady_clock::now()<end){
            chunks.update_player_position(float(a.x),float(a.y),float(a.z));
            const auto ready=[&](V p){const auto c=section(p);return chunks.is_chunk_loaded(c.x,c.y,c.z);};
            if(std::ranges::all_of(required,ready))return;
            std::this_thread::sleep_for(8ms);
        }
        throw std::runtime_error("actual authored shrine chunks did not become resident");
    };
    const auto tile=[](const Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);};
    const auto bits=[](const Chunk_Manager& w,V p){return w.get_block_meta_world(p.x,p.y,p.z);};
    const auto inside=[&](const Chunk_Manager& w){
        return Raycast::cast(glm::vec3(d)+glm::vec3(.5f,1.20f,1.80f),{0,0,-1},5.f,w);
    };
    const auto chest_ray=[&](const Chunk_Manager& w,glm::vec3 local_eye,glm::vec3 local_aim=glm::vec3(24.5f,7.45f,20.5f)){
        return Raycast::cast(glm::vec3(o)+local_eye,glm::normalize(local_aim-local_eye),5.f,w);
    };
    const auto vacant=[](const Block_Entity& owner){return std::ranges::all_of(owner.slots,[](const auto& stack){return stack.is_empty();});};
    auto baseline_chest=[&](V p,bool hidden,Block_Entity* real){
        check(real&&real->type==Block_Entity_Type::Chest,"actual natural chest lazily materialized");
        auto expected=Block_Entity::make(Block_Entity_Type::Chest);
        const auto info=g->temple_chest_info(p.x,p.y,p.z);
        check(info&&info->kind==Temple_Kind::JungleShrine&&info->hidden==hidden,"generated chest info identical");
        Temple_Loot::fill_detected(expected,st.seed,p.x,p.y,p.z,*info);
        check(expected.slots.size()==real->slots.size()&&!vacant(expected),"original non-empty reward table");
        for(std::size_t i=0;i<expected.slots.size();++i)
            check(expected.slots[i].type==real->slots[i].type&&expected.slots[i].count==real->slots[i].count,"same historical deterministic public and secret cache values");
    };
    {
        Chunk_Manager chunks(1,false);prep(chunks);
        check(tile(chunks,d)==door&&tile(chunks,d+V{0,1,0})==door&&tile(chunks,a)==B::Lever&&tile(chunks,s)==B::Lever_On&&
              tile(chunks,m)==B::Copper_Meter&&tile(chunks,f)==B::Copper_Wire,"actual natural closed components and initial lever defaults");
        check(tile(chunks,o+clue_pos)==Jungle_Shrine_Puzzle::clue_sign&&
              g->jungle_shrine_clue_at(o.x+clue_pos.x,o.y+clue_pos.y,o.z+clue_pos.z),"natural readable clue has exact authored position");
        Logic_Manager logic;const auto world=make_chunk_world(chunks);
        logic.discover_slice(world,d,7,-3,4);
        for(const auto p:{a,s,m,f})check(Logic_Manager::has_support_for(world,p,tile(chunks,p),bits(chunks,p)),"ground supports each actual signal node");
        const auto settle=[&]{for(int i=0;i<30;++i)logic.step(world);};
        auto gate=[&](bool expected){
            settle();
            const auto low=bits(chunks,d), high=bits(chunks,d+V{0,1,0});
            check(bool(low&Copper_Gates::open_bit)==expected&&bool(high&Copper_Gates::open_bit)==expected,"both gate halves match expected truth table");
            check(bool(low&Copper_Gates::power_bit)==expected&&bool(high&Copper_Gates::power_bit)==expected,"gate opens only with stock asserted power");
            check(bool(high&8u)&&!(low&8u),"two half markers preserved");
            check(logic.wire_signal(f)==(tile(chunks,s)==B::Lever_On?15:0)&&
                  Copper_Meter::output(bits(chunks,m))==(expected?15:0),
                  "normal copper flank and subtract output exact, no leakage");
            const auto ray=inside(chunks);
            const bool ray_correct=(!expected?ray.hit&&ray.block_type==door:!ray.hit||ray.block_type!=door);
            if(!ray_correct){
                std::cerr<<"incorrect direct gate rail ray: "<<unsigned(ray.block_type)
                         <<" hit="<<ray.hit<<" at "<<ray.block_x<<","<<ray.block_y<<","<<ray.block_z
                         <<" metadata "<<unsigned(low)<<","<<unsigned(high)<<'\n';
                throw std::runtime_error("real collision rail must block the closed route only");
            }
            if constexpr(dogleg){
                Player body;
                const auto feet=glm::vec3(d)+glm::vec3(.6f,.01f,.10f);
                check(body.check_collision(feet,chunks)!=expected,"actual player body reaches inner doorway only when opened");
                if(!expected){
                    for(const auto eye:{glm::vec3(24.5f,7.62f,22.5f),glm::vec3(22.6f,7.62f,21.5f),glm::vec3(22.5f,7.62f,22.60f)}){
                        const auto r=chest_ray(chunks,eye);
                        check(!r.hit||r.block_type!=B::Chest,"closed decorative aperture no longer offers actual direct grab");
                    }
                }else{
                    for(int i=0;i<=9;++i){
                        const auto bent=glm::vec3(o)+glm::vec3(22.6f+float(i)*.2f,6.01f,19.5f);
                        check(!body.check_collision(bent,chunks),"physical dogleg unobstructed at tread height");
                    }
                    const auto r=chest_ray(chunks,{24.4f,7.62f,19.5f});
                    check(r.hit&&r.block_type==B::Chest,"behind the solved gate, dogleg sees existing secret cache");
                }
            }else if(expected)check(ray.hit&&ray.block_type==B::Chest,"old straight control sees vault when open");
        };
        gate(false); // 0/1 default
        check(logic.interact(world,a),"ordinary sun lever");gate(false); // 1/1
        check(logic.interact(world,s),"ordinary shade lever");gate(true); // 1/0
        check(logic.interact(world,a),"sun off");gate(false); // 0/0
        check(logic.interact(world,a),"sun back on");gate(true); // 1/0 again
        auto* public_cache=chunks.get_block_entity(b.x,b.y,b.z);
        auto* secret_cache=chunks.get_block_entity(h.x,h.y,h.z);
        baseline_chest(b,false,public_cache);baseline_chest(h,true,secret_cache);
        Inventory inventory;inventory.set_mode(Game_Mode::Survival);
        Container_Session chest;chest.open(*secret_cache);
        for(std::size_t i=0;i<secret_cache->slots.size();++i)if(!secret_cache->slots[i].is_empty())chest.quick_move(i,inventory);
        check(chest.close(inventory)&&vacant(*secret_cache)&&!vacant(*public_cache)&&inventory.has_resource(B::Golden_Apple,1),"ordinary chest owner moves prior reward once");
        check(logic.interact(world,s),"close once before saving");gate(false);
        check(chunks.save_all(),"persist processed actual puzzle and both cache owners");
    }
    {
        Chunk_Manager chunks(1,false);prep(chunks);
        auto* secret_cache=chunks.get_block_entity(h.x,h.y,h.z);
        check(secret_cache&&vacant(*secret_cache),"empty hidden chest stays empty after restart with gate closed");
        check(tile(chunks,a)==B::Lever_On&&tile(chunks,s)==B::Lever_On&&!(bits(chunks,d)&Copper_Gates::open_bit),"actual lever and paired door state persisted");
        Logic_Manager logic;const auto world=make_chunk_world(chunks);logic.discover_slice(world,d,7,-3,4);
        for(int i=0;i<30;++i)logic.step(world);
        check(!(bits(chunks,d)&Copper_Gates::open_bit),"loading notices both powered inputs still closed");
        // Move around the closed front and mine its original side wall, as
        // normal Survival may; this is intentionally not a protected block.
        const V side=o+V{dogleg?24:23,7,21};
        check(get_block_props(tile(chunks,side)).is_solid&&chunks.set_block_world(side.x,side.y,side.z,B::Air),"ordinary side wall can be removed without puzzle ownership");
        const auto side_ray=dogleg?
            chest_ray(chunks,{24.5f,7.62f,22.5f},{24.5f,7.43f,20.5f}):
            chest_ray(chunks,{22.4f,7.45f,22.7f},{24.45f,7.45f,20.45f});
        check(side_ray.hit&&side_ray.block_type==B::Chest,"survival mining fallback ray reaches historical cache");
        check(logic.interact(world,s),"stock control still works on reopened generated site");
        for(int i=0;i<30;++i)logic.step(world);
        check(bits(chunks,d)&Copper_Gates::open_bit,"solved after normal reopen");
        check(chunks.set_block_world(h.x,h.y,h.z,B::Air)&&chunks.set_block_world(h.x,h.y,h.z,B::Chest),"normal break/replacement cache");
        const auto* replacement=chunks.get_block_entity(h.x,h.y,h.z);
        check(replacement&&vacant(*replacement),"replaced chest never re-mints treasure");
    }
    std::cout<<"PASS actual generated truth table, collision gate, unchanged rewards, reopen and replacement without duplication\n";
}
#endif
int main(int argc,char** argv)try{
    check(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"production atlas");
#ifdef OC_JUNGLE_125
    settings();
#endif
    std::ofstream raw;
    if(argc>1){raw.open(argv[1],std::ios::binary);check(bool(raw),"raw packet output");}
    int found=0;
    for(const unsigned seed:{31337u,17467u,12345u,17u}){
        World_Generator g("Classic",seed,Dimension_Id::Overworld);
        g.set_generation_algorithm(9);g.set_classic_landmarks(true);g.set_heathwatch_landmarks(true);
        std::optional<V> origin;
        for(int distance=0;distance<=13&&!origin;++distance)
            for(int rz=-distance;rz<=distance&&!origin;++rz)
                for(int rx=-distance;rx<=distance&&!origin;++rx){
                    if(std::max(std::abs(rx),std::abs(rz))!=distance)continue;
                    origin=site(g,seed,rx,rz);
                }
        if(!origin)continue;
        ++found;
        std::cout<<"FOUND "<<seed<<" origin "<<origin->x<<' '<<origin->y<<' '<<origin->z
                 <<"; entrance "<<origin->x+24<<' '<<origin->y+6<<' '<<origin->z+31<<std::endl;
        const V lo=section(*origin),hi=section(*origin+V{48,18,48});
        uint64_t h=14695981039346656037ull;size_t count=0;
#ifdef OC_JUNGLE_125
        Cells baseline_map,new_map;
#endif
        const auto mix=[&](uint64_t u){h=(h^u)*1099511628211ull;};
        for(int cz=lo.z;cz<=hi.z;++cz)for(int cx=lo.x;cx<=hi.x;++cx)for(int cy=lo.y;cy<=hi.y;++cy){
            const V s{cx,cy,cz};Words words;
            Generation_Overlay old(cx,cy,cz,words);g.place_temples_in_chunk(old);
            mix(cx);mix(cy);mix(cz);mix(words.size());for(auto w:words)mix(w);
            count+=words.size();
#ifdef OC_JUNGLE_125
            g.set_jungle_shrine_puzzles(true);
            Words patch,cpu,native;
            Generation_Overlay p(cx,cy,cz,patch),c(cx,cy,cz,cpu),n(cx,cy,cz,native,nullptr,nullptr,true);
            g.place_temples_in_chunk(p);collect_generation_overlay(g,c);collect_generation_overlay(g,n);
            const auto old_cells=fold(words,s),authored=fold(patch,s);
            baseline_map.insert(old_cells.begin(),old_cells.end());new_map.insert(authored.begin(),authored.end());
            check(fold(cpu,s,&authored)==authored&&fold(native,s,&authored)==authored,"CPU and GPU-compatible final authored cells and orientation identical");
            g.set_jungle_shrine_puzzles(false);
#endif
            if(raw){
                const std::array<int,4> header{cx,cy,cz,int(words.size())};
                raw.write(reinterpret_cast<const char*>(header.data()),sizeof(header));
                raw.write(reinterpret_cast<const char*>(words.data()),std::streamsize(words.size()*sizeof(uint32_t)));
            }
        }
        std::cout<<"BASE "<<seed<<' '<<count<<' '<<h<<'\n';
#ifdef OC_JUNGLE_125
        const auto [xx,yy,zz]=key(*origin);
        const auto value=[&](const Cells& c,V q){return c.at(key(*origin+q));};
        check(value(new_map,open_box)==value(baseline_map,open_box)&&value(new_map,hidden_box)==value(baseline_map,hidden_box),
             "both caches stay at exactly original coordinates and values");
        for(int dx=-1;dx<=1;++dx)for(int dy=0;dy<=2;++dy)
            check(value(new_map,{24+dx,6+dy,30})==value(baseline_map,{24+dx,6+dy,30}),"unchanged original entrance");
        check(value(new_map,door_offset).id==door&&value(new_map,door_offset+V{0,1,0}).id==door,"real paired generated iron door");
        int changed=0;
        for(const auto& [point,v]:new_map){
            const auto old=baseline_map.find(point);
            if(old!=baseline_map.end()&&old->second==v)continue;
            ++changed;
            const auto [x,y,z]=point;
            check(x-xx>=18&&x-xx<=30&&y-yy>=2&&y-yy<=14&&z-zz>=18&&z-zz<30,"changes confined to existing interior");
        }
        check(changed>0&&changed<=Jungle_Shrine_Puzzle::cells.size(),"all changes confined to finite authored list");
        const V clue=*origin+clue_pos;
        const auto authentic=[&](V p){return g.jungle_shrine_clue_at(p.x,p.y,p.z);};
        check(!authentic(clue),"no authored clue in old layout");
        g.set_jungle_shrine_puzzles(true);
        check(authentic(clue)&&g.jungle_shrine_puzzles_enabled()&&value(new_map,clue_pos).id==Jungle_Shrine_Puzzle::clue_sign,"same cached natural site exposes exactly its authored clue");
        for(int dx=-1;dx<=1;++dx)for(int dy=-1;dy<=1;++dy)for(int dz=-1;dz<=1;++dz)
            if(dx||dy||dz)check(!authentic(clue+V{dx,dy,dz}),"nearby personal signs do not become generated clues");
        g.set_generation_algorithm(8);check(!authentic(clue)&&!g.jungle_shrine_puzzles_enabled(),"V8 remains unaffected");
        g.set_generation_algorithm(9);g.set_classic_landmarks(false);
        check(!authentic(clue)&&!g.jungle_shrine_puzzles_enabled(),"nonclassic old policy still takes precedence");
        if(seed==31337u)natural_owners(*origin);
        std::cout<<"NEW "<<seed<<' '<<changed<<" interior authored edits; stock entrance and cache positions\n";
#endif
        if(found>=2)break;
    }
    check(found>=1,"at least one naturally sampled real jungle shrine");
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
