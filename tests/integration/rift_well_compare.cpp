// Compile against Stage 123, then again with -DOPTICRAFT_WELL_124 using Stage 124.
// Outputs "BASE ..." intentionally identical between both legacy-gate runs.
#include "rendering/atlas/Atlas_Registry.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/World_Generator.h"
#include "world/structures/Rift_Shrine.h"
#include <array>
#include <fstream>
#include <filesystem>
#include <queue>
#include <thread>
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Container_Session.h"
#include <chrono>
#include "world/storage/World_File.h"
#include "core/game/World_Catalog.h"
#include "world/blocks/Block_Shapes.h"
#include "world/portals/Portal_Ignition.h"
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
using namespace Rift_Shrine;
using V=glm::ivec3;
using Key=std::tuple<int,int,int>;
using Words=std::vector<uint32_t>;
V section(V p){return {Dungeon_Regions::floor_div(p.x,32),Dungeon_Regions::floor_div(p.y,32),Dungeon_Regions::floor_div(p.z,32)};}
Key key(V p){return {p.x,p.y,p.z};}
void need(bool ok,const char* expr){if(!ok)throw std::runtime_error(expr);}
struct Value {B type;uint8_t meta;bool operator==(const Value&)const=default;};
using Cells=std::map<Key,Value>;

Cells fold(const Words& words,V section_origin, const Cells* include=nullptr){
    Cells result;
    for(uint32_t word:words){
        const auto p=key(section_origin*32+V{int((word>>16u)&31),int((word>>26u)&31),int((word>>21u)&31)});
        if(include&&!include->contains(p))continue;
        if(word&0x80000000u){
            if(!Gpu_Native_Flora::marker(word)&&!Gpu_Tree_Overlay::marker(word)&&!Gpu_Tree_Overlay::air_write(word))
                if(auto it=result.find(p);it!=result.end())it->second.meta=uint8_t(word);
        }else result[p]={B(word&0xffffu),0};
    }
    return result;
}
#ifdef OPTICRAFT_WELL_124
void settings(){
    namespace fs=std::filesystem;
    const auto here=fs::current_path();
    const auto dir=fs::temp_directory_path()/("oc-rift-well-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup{fs::path from,dir;~Cleanup(){std::error_code e;fs::current_path(from,e);fs::remove_all(dir,e);}} cleanup{here,dir};
    need(fs::create_directory(dir),"new settings fixture");
    fs::current_path(dir);
    World_Settings initial; initial.name="Official-like legacy V9";initial.rift_shrines=true;
    initial.dimension="overworld";initial.generation_algorithm=9;initial.generation_folder="Classic";initial.seed=31337u;
    World_File file("world.json");
    need(file.save(initial),"save old world without extension");
    const auto bytes=[](){std::ifstream in("world.json");return std::string(std::istreambuf_iterator<char>(in),{});};
    const auto old=bytes();need(old.find("rift_well_rooms")==std::string::npos,"old layout extension absent");
    const auto read=[](const char* name){World_Settings st; st.rift_well_rooms=true;need(World_File(name).load(st),"read settings");return st;};
    need(read("world.json").rift_shrines&&!read("world.json").rift_well_rooms,"absent field preserves old shrine");
    need(file.save(read("world.json"))&&bytes()==old,"old save byte-preserving");
    std::ofstream("explicit_false.json")<<(std::string("{\"rift_well_rooms\":0,")+old.substr(1));
    auto disabled=read("explicit_false.json");
    need(!disabled.rift_well_rooms&&file.save(disabled)&&bytes()==old,"explicit false rewrites to unchanged legacy form");
    for(const auto* field:{"0","2","1.0","1e0","01","-1","true","null",R"("1")","[1]",R"({"v":1})",R"(1,"rift_well_rooms":0)"}){
        std::string row=old; row.insert(1,std::string("\n\"rift_well_rooms\":")+field+",");
        std::ofstream("invalid.json")<<row;
        need(!read("invalid.json").rift_well_rooms,"bad or duplicate opt-in rejected");
    }
    std::ofstream("invalid.json")<<(std::string("{\"extension\":{\"rift_well_rooms\":1},")+old.substr(1));
    need(!read("invalid.json").rift_well_rooms,"nested opt-in rejected");
    std::string error;
    const auto fresh=World_Catalog::create_world("Fresh Rift Well", "31337", true, "Classic", "overworld", "Plains",error);
    need(fresh.has_value()&&error.empty(),"real world catalog fresh creates");
    World_File new_file(World_Catalog::world_path(*fresh)/"world.json");
    World_Settings created;
    need(new_file.load(created)&&created.rift_well_rooms&&created.rift_shrines&&created.generation_algorithm==9,"actual catalog opts new worlds in");
    for(const auto* dimension:{"end","nether","overworld"}){
        created.dimension=dimension;need(new_file.save(created)&&new_file.load(created)&&created.rift_well_rooms,"single opt-in retained across dimension metadata");
    }
    std::cout<<"PASS strict fresh settings, malformed rejection, exact old bytes and cross-dimension persistence\n";
}
void cache_reopen(V origin){
    namespace fs=std::filesystem;
    using namespace std::chrono_literals;
    const auto dir=fs::temp_directory_path()/("oc-rift-well-cache-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Clean{fs::path dir;~Clean(){std::error_code ec;fs::remove_all(dir,ec);}} cleanup{dir};
    need(fs::create_directory(dir),"new chest fixture directory");
    World_File file(dir/"world.json");
    World_Settings st;st.name="Rift Well cache tester";st.generation_folder="Classic";st.dimension="overworld";
    st.generation_algorithm=9;st.seed=31337u;st.rift_well_rooms=true;st.rift_shrines=true;st.classic_landmarks=true;
    need(file.save(st),"actual cache World_File");
    const auto make_generator=[] {
        auto g=std::make_shared<World_Generator>("Classic",31337u,Dimension_Id::Overworld);
        g->set_generation_algorithm(9);g->set_classic_landmarks(true);g->set_heathwatch_landmarks(true);
        g->set_rift_shrines(true);g->set_rift_well_rooms(true);return g;
    };
    const auto g=make_generator();
    const V pos=origin+V{lower_cache_x,lower_cache_y,lower_cache_z}, c=section(pos);
    const auto packet=g->prepare_chunk_column(c.x,c.z,{c.y});
    Chunk chunk(c.x,c.y,c.z,*g);g->generate_prepared_chunk(packet,0,chunk);chunk.finish_generation(false,true);
    need(file.save_chunk(c.x,c.y,c.z,g->get_storage_key(),chunk.get_blocks())&&file.flush_chunks(g->get_storage_key()),
         "save entirely production-generated chest section");
    const auto prepare=[&](Chunk_Manager& chunks){
        chunks.set_world_generator(g);chunks.set_world_storage(file,g->get_storage_key());
        chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
        chunks.set_load_radius(1);chunks.set_vertical_radius(1);
        const auto until=std::chrono::steady_clock::now()+45s;
        while(std::chrono::steady_clock::now()<until&&!chunks.is_chunk_loaded(c.x,c.y,c.z)){
            chunks.update_player_position(float(pos.x),float(pos.y),float(pos.z));std::this_thread::sleep_for(8ms);
        }
        need(chunks.is_chunk_loaded(c.x,c.y,c.z),"genuine cache chunk loaded by owner");
    };
    const auto count=[](const Block_Entity& e,B id){int n=0;for(const auto& slot:e.slots)if(slot.type==id)n+=slot.count;return n;};
    const auto empty=[](const Block_Entity& e){return std::ranges::all_of(e.slots,[](const auto& slot){return slot.is_empty();});};
    {
        Chunk_Manager chunks(1,false);prepare(chunks);
        need(chunks.get_block_world(pos.x,pos.y,pos.z)==B::Chest,"new chest physically generated");
        Block_Entity* e=chunks.get_block_entity(pos.x,pos.y,pos.z);need(e,"actual lazy container ownership");
        need(count(*e,B::Eye_Of_Ender)==1&&count(*e,B::Torch)==4&&count(*e,B::Bread)==1,"exact authored cache rolls");
        Inventory inventory;inventory.set_mode(Game_Mode::Survival);Container_Session session;
        for(std::size_t index:{4,10,16}){session.open(*e);session.click_slot(index,inventory);need(session.close(inventory),"take real cache item");}
        need(inventory.has_resource(B::Eye_Of_Ender,1)&&inventory.has_resource(B::Torch,4)&&inventory.has_resource(B::Bread,1)&&empty(*e),
             "all cache items now owned by Survival inventory");
        need(chunks.get_block_entity(pos.x,pos.y,pos.z)==e&&empty(*e),"immediate reopen does not regenerate");
        need(chunks.save_all(),"save exhausted generated cache");
    }
    {
        Chunk_Manager chunks(1,false);prepare(chunks);
        const auto* e=chunks.get_block_entity(pos.x,pos.y,pos.z);need(e&&empty(*e),"saved empty cache stays empty after restart");
        need(chunks.set_block_world(pos.x,pos.y,pos.z,B::Air)&&chunks.set_block_world(pos.x,pos.y,pos.z,B::Chest),
             "ordinary replacement at original coordinate");
        const auto* placed=chunks.get_block_entity(pos.x,pos.y,pos.z);need(placed&&empty(*placed),"replacement does not receive natural cache loot");
        need(chunks.save_all(),"save replacement");
    }
    {
        Chunk_Manager chunks(1,false);prepare(chunks);
        const auto* e=chunks.get_block_entity(pos.x,pos.y,pos.z);need(e&&empty(*e),"save/restart retains replacement empty");
    }
    std::cout<<"PASS production-generated cache has 1 lens, 4 torches, 1 bread once; empty on reopen, restart and placed replacement\n";
}
void classify_path(const Cells& structure,V origin){
    const auto value=[&](int x,int y,int z)->Value{
        const auto p=key(origin+V{x,y,z});auto it=structure.find(p);
        if(it==structure.end())throw std::runtime_error("un-authored path cell at "+std::to_string(x)+" "+std::to_string(y)+" "+std::to_string(z));
        return it->second;
    };
    const auto clear=[&](int x,int y,int z){need(value(x,y,z).type==B::Air&&value(x,y+1,z).type==B::Air,"character clearance obstructed");};
    const auto floor=[&](int x,int y,int z){const auto& p=get_block_props(value(x,y,z).type);need(p.is_solid&&p.shape==Block_Shape::None,"walk path floor is not a supported full cell");};
    floor(0,-8,5);clear(0,-7,5);floor(0,-8,4);clear(0,-7,4);
    for(int side:{-1,1}){
        floor(side,-8,5);clear(side,-7,5);
        for(int n=2;n<=5;++n)for(int z:{4,5,6}){
            const int y=-n-6; const auto tread=value(side*n,y,z);
            need(get_block_props(tread.type).shape==Block_Shape::Stairs,"all 3-wide physical treads exist");
            Shape_Box boxes[16]; const int count=shape_boxes(Block_Shape::Stairs,tread.meta,boxes);
            need(count>=6&&stairs_high_side(tread.meta)==(side<0?Block_Meta::facing_east:Block_Meta::facing_west)&&
                 !Half_Block::upper(tread.meta),"high half faces current upper landing; no inverted stairs");
            for(int sample:{-1,1}){
                const float local=.5f+sample*.25f;float top=0.f;
                for(int i=0;i<count;++i)if(local>boxes[i].lo.x&&local<boxes[i].hi.x&&.3f>boxes[i].lo.z&&.3f<boxes[i].hi.z)
                    top=std::max(top,boxes[i].hi.y);
                need(top==(sample==side?.5f:1.f),"production collision profile descends in half steps");
            }
            clear(side*n,y+1,z);
        }
        floor(side*6,-12,5);clear(side*6,-11,5);
    }
    const auto traversable=[&](int x,int z){
        const auto read=[&](int y)->std::optional<B>{
            const auto it=structure.find(key(origin+V{x,y,z}));
            return it==structure.end()?std::nullopt:std::optional<B>{it->second.type};
        };
        const auto base=read(-12),feet=read(-11),head=read(-10);
        if(!base||!feet||!head)return false;
        const auto& floor=get_block_props(*base);
        return floor.is_solid&&floor.shape==Block_Shape::None&&
               !get_block_props(*feet).is_solid&&!get_block_props(*head).is_solid&&
               get_block_props(*feet).state!=Block_State::Liquid&&get_block_props(*head).state!=Block_State::Liquid;
    };
    std::set<std::pair<int,int>> seen{{-6,5}};
    std::queue<std::pair<int,int>> search;search.emplace(-6,5);
    while(!search.empty()){
        const auto [x,z]=search.front();search.pop();
        for(auto [dx,dz]:std::array<std::pair<int,int>,4>{{{1,0},{-1,0},{0,1},{0,-1}}}){
            const auto n=std::pair{x+dx,z+dz};
            if(!seen.contains(n)&&traversable(n.first,n.second)){seen.insert(n);search.push(n);}
        }
    }
    need(seen.contains({6,5}),"room crosspass connects the two landings without jumping or removing blocks");
    for(int side:{-1,1}){
        bool opened_room=false;
        for(int z=10;z<=15;++z)for(int x=2;x<=5;++x)opened_room|=seen.contains({side*x,z});
        need(opened_room,"both room interiors reachable off the main descent");
    }
    // The original way down to the portal room remains independent of both chambers.
    const V portal=origin+V{portal_x,portal_y,portal_z};
    auto ring=structure;
    const auto portal_read=[&](V p)->std::optional<B>{
        const auto it=ring.find(key(p));return it==ring.end()?std::nullopt:std::optional<B>{it->second.type};
    };
    need(!Portal_Ignition::end_ready(portal,portal_read),"exploration does not activate frames");
    int open=0,filled=0;
    for(int dx=-2;dx<=2;++dx)for(int dz=-2;dz<=2;++dz){
        const auto p=portal+V{dx,0,dz};const auto b=portal_read(p);
        if(b==B::End_Portal_Frame_Filled)++filled;
        if(b!=B::End_Portal_Frame)continue;
        ring.at(key(p)).type=B::End_Portal_Frame_Filled;
        need(Portal_Ignition::end_ready(portal,portal_read)==(++open==8),"same center lights on eighth filled frame only");
    }
    need(open==8&&filled==4,"exact count of original empty and filled frames");
}
#endif
int main(int argc,char** argv) try {
    need(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"production atlas");
#ifdef OPTICRAFT_WELL_124
    settings();
#endif
    std::ofstream raw;
    if(argc>1){raw.open(argv[1],std::ios::binary);need(bool(raw),"open reference byte dump");}
    bool saw_negative=false,saw_xz_seam=false,saw_y_seam=false;
    for(const unsigned seed:{31337u,17467u}){
        World_Generator g("Classic",seed,Dimension_Id::Overworld);
        g.set_generation_algorithm(9);g.set_classic_landmarks(true);g.set_heathwatch_landmarks(true);g.set_rift_shrines(true);
        std::optional<V> marker;
        for(V query:{V{0,0,0},V{-1536,0,-1536},V{-2200,0,2200},V{1536,0,-1024},V{1024,0,1536}}){
            marker=g.locate_rift_shrine(query.x,query.z);if(marker)break;
        }
        need(marker.has_value(),"locate genuine old shrine");
        const V origin=*marker-V{entrance_x,entrance_y,entrance_z};
        saw_negative|=origin.x<0||origin.z<0;
        const V lo=section(origin+V{min_x,-32,min_z}),hi=section(origin+V{max_x,max_y,max_z});
        saw_xz_seam|=hi.x!=lo.x||hi.z!=lo.z;
        uint64_t h=14695981039346656037ull;
        size_t count=0, lower=0;
        Cells expanded;
        const auto mix=[&](uint64_t x){h^=x;h*=1099511628211ull;};
        for(int cz=lo.z;cz<=hi.z;++cz)for(int cx=lo.x;cx<=hi.x;++cx)for(int cy=lo.y;cy<=hi.y;++cy){
            const V s{cx,cy,cz};Words baseline;
            Generation_Overlay direct(cx,cy,cz,baseline);
            g.place_rift_shrines_in_chunk(direct);
            mix(cx);mix(cy);mix(cz);mix(baseline.size());for(auto w:baseline)mix(w);
            count+=baseline.size();
            if(raw){
                const std::array<int,4> header{cx,cy,cz,int(baseline.size())};
                raw.write(reinterpret_cast<const char*>(header.data()),sizeof(header));
                raw.write(reinterpret_cast<const char*>(baseline.data()),std::streamsize(baseline.size()*sizeof(uint32_t)));
            }
#ifdef OPTICRAFT_WELL_124
            g.set_rift_well_rooms(true);
            Words newer,cpu,hybrid;
            Generation_Overlay nd(cx,cy,cz,newer),nc(cx,cy,cz,cpu),nh(cx,cy,cz,hybrid,nullptr,nullptr,true);
            g.place_rift_shrines_in_chunk(nd);
            collect_generation_overlay(g,nc);collect_generation_overlay(g,nh);
            const auto legacy=fold(baseline,s),now=fold(newer,s);
            for(const auto& [k,v]:legacy){
                const auto [x,y,z]=k;
                const int ax=std::abs(x-origin.x),zz=z-origin.z,yy=y-origin.y;
                const bool new_connection=(yy==-8||yy==-7)&&ax>=2&&
                    ((zz>=3&&zz<=6&&ax<=5)||(zz==7&&ax<=3));
                if(!new_connection)need(now.contains(k)&&now.at(k)==v,"previous shrine write changed outside of new connection");
            }
            expanded.insert(now.begin(),now.end());
            for(const auto& [k,v]:now){
                const auto [x,y,z]=k;
                need(x-origin.x>=min_x&&x-origin.x<=max_x&&z-origin.z>=min_z&&z-origin.z<=max_z,"outside legacy horizontal footprint");
                if(!legacy.contains(k)){++lower;if(section(V{x,y,z}).y!=section(origin+V{0,-8,0}).y)saw_y_seam=true;}
            }
            const auto c=fold(cpu,s,&now),n=fold(hybrid,s,&now);
            need(c==n&&c==now,"CPU/native final shrine block and metadata differ");
            g.set_rift_well_rooms(false);
#endif
        }
        std::cout<<"BASE "<<seed<<' '<<marker->x<<' '<<marker->y<<' '<<marker->z<<' '<<count<<' '<<h<<'\n';
#ifdef OPTICRAFT_WELL_124
        need(lower>0,"new option adds reachable structure commands");
        classify_path(expanded,origin);
        const V cache=origin+V{lower_cache_x,lower_cache_y,lower_cache_z};
        const auto query_cache=[&](V p){return g.rift_well_chest_at(p.x,p.y,p.z);};
        need(!query_cache(cache),"flag-off never attributes a cache");
        g.set_rift_well_rooms(true);
        need(g.rift_well_rooms_enabled()&&g.locate_rift_shrine(marker->x,marker->z)==marker&&query_cache(cache)&&
             expanded.at(key(cache)).type==B::Chest,"new cache occurs at exact natural marker, same compass target");
        for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)for(int z=-1;z<=1;++z)
            if(x||y||z)need(!query_cache(cache+V{x,y,z}),"unrelated adjacent chest never receives loot");
        g.set_generation_algorithm(8);need(!g.rift_well_rooms_enabled()&&!query_cache(cache),"V8 does not change");
        g.set_generation_algorithm(9);g.set_rift_shrines(false);need(!g.rift_well_rooms_enabled()&&!query_cache(cache),"old no-well policy remains authoritative");
        if(seed==31337u)cache_reopen(origin);
        std::cout<<"NEW "<<seed<<' '<<lower<<" additional cells\n";
#endif
    }
    need(saw_negative&&saw_xz_seam,"negative XZ and horizontal seam evidence required");
#ifdef OPTICRAFT_WELL_124
    need(saw_y_seam,"vertical seam evidence required");
#endif
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
