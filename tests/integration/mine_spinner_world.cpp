// Production world, spawn and restart probe with no authored mine geometry.
// From a configured Release Ninja build:
// python tools/link_mesh_fixture.py BUILD /tmp/mine_spinner_world tests/integration/mine_spinner_world.cpp
// (cd BUILD && /tmp/mine_spinner_world /tmp/NEW_mine_spinner_proof)
#include "entities/items/Dropped_Item.h"
#include "entities/hostile/Mine_Spinner.h"
#include "mobs/Mobs_Update.h"
#include "physics/Web_Contact.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/structures/Mine_Layout.h"
#include "world/structures/Mine_Regions.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <tuple>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace fs=std::filesystem;
using B=Block_Types;
using V=glm::ivec3;
using namespace std::chrono_literals;
static constexpr V up{0,1,0};
static void ck(bool p,const char* what){if(!p)throw std::runtime_error(what);}
static auto generator(uint32_t seed,bool active,uint32_t version=9,Dimension_Id dim=Dimension_Id::Overworld){
    auto g=std::make_shared<World_Generator>("Classic",seed,dim);
    g->set_generation_algorithm(version);g->set_classic_landmarks(true);g->set_mine_broods(active);
    g->set_heathwatch_landmarks(true);g->set_snow_refuges(true);g->set_desert_cisterns(true);
    g->set_stone_borer_nests(true);g->set_rift_shrines(true);
    return g;
}
static auto actual(const Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
static auto actual_light(const Chunk_Manager& w,V p){return w.get_packed_light_world(p.x,p.y,p.z);}
static int section(int n){return Mine_Regions::floor_div(n,32);}
static bool loaded(const Chunk_Manager& w,V p){return w.is_chunk_loaded(section(p.x),section(p.y),section(p.z));}
static glm::vec3 feet(V p){return glm::vec3(p)+glm::vec3(.5f,.02f,.5f);}
static int children(std::string_view text){
    std::istringstream input{std::string(text)};std::string line;int n=0;
    while(std::getline(input,line))if(line.starts_with("3 18 "))++n;
    return n;
}
static glm::vec3 spinner_position(std::string_view text){
    const auto start=text.find("3 18 ");
    ck(start!=std::string_view::npos,"wild fixture has a genuine spinner row");
    std::istringstream row{std::string(text.substr(start))};
    int group,kind,tier;glm::vec3 p;
    ck(bool(row>>group>>kind>>tier>>p.x>>p.y>>p.z)&&group==3&&kind==18,"parse actual wild position");
    return p;
}
static bool active_at(const Mobs_Update& m,glm::vec3 pos){
    const auto points=m.hostile_positions();
    return std::ranges::any_of(points,[&](glm::vec3 p){return glm::distance(pos,p)<.15f;});
}
static std::string snapshot(const Mobs_Update& mobs){std::ostringstream out;mobs.save_wild(out);return out.str();}
static void advance(Mobs_Update& m,Chunk_Manager& w,Dropped_Item_Manager& drops,Mob_Player_View view,int ticks){
    for(int i=0;i<ticks;++i)(void)m.update_tick(0.f,view,w,drops);
}
struct Site{uint32_t seed;V anchor,approach,base;int cx,cz;};

static void generate_natural(const World_Generator& g,Chunk_Block_Grid& blocks,int x,int y,int z){
    g.generate_chunk(blocks,x,y,z); // base material only
    std::vector<uint32_t> words;
    Generation_Overlay overlay(x,y,z,words);collect_generation_overlay(g,overlay);
    overlay.replay([&](int a,int b,int c,B t){blocks.set(a,b,c,t);},
                   [&](int a,int b,int c,uint8_t m){blocks.set_meta(a,b,c,m);});
    blocks.compact();
}
struct Blocks{
    const World_Generator& gen;
    std::map<std::tuple<int,int,int>,std::unique_ptr<Chunk_Block_Grid>> data;
    B at(V p){
        const int x=section(p.x),y=section(p.y),z=section(p.z);
        auto& ptr=data[{x,y,z}];
        if(!ptr){ptr=std::make_unique<Chunk_Block_Grid>();generate_natural(gen,*ptr,x,y,z);}
        return ptr->get(p.x-x*32,p.y-y*32,p.z-z*32);
    }
};
static bool stand(Blocks& b,V p){
    const auto base=b.at(p-up),lo=b.at(p),hi=b.at(p+up);
    if(!get_block_props(base).is_solid)return false;
    const auto open=[](B t){return t==B::Air||t==B::Mine_Rail||t==Web_Contact::block;};
    return open(lo)&&hi==B::Air;
}
static std::optional<V> walkable_approach(Blocks& b,V anchor){
    // Probe in the existing corridor, not a hollow space manufactured by QA.
    // DFS constrained to small square; out-and-back route requires no edits.
    std::vector<V> todo{anchor};
    std::set<std::pair<int,int>> seen;
    for(size_t i=0;i<todo.size();++i){
        const auto p=todo[i],d=p-anchor;
        const auto distance=d.x*d.x+d.z*d.z;
        if(distance>=81&&distance<=144&&b.at(p)==B::Air)return p;
        for(const V step:{V{1,0,0},V{-1,0,0},V{0,0,1},V{0,0,-1}}){
            const auto q=p+step,n=q-anchor;
            if(std::abs(n.x)>12||std::abs(n.z)>12||!seen.emplace(q.x,q.z).second||!stand(b,q))continue;
            todo.push_back(q);
        }
    }
    return {};
}
static Site find(){
    for(uint32_t seed:{1234u,42u,31337u,12095u}){
        auto g=generator(seed,true);
        for(int ring=0;ring<9;++ring)for(int z=-ring;z<=ring;++z)for(int x=-ring;x<=ring;++x){
            if(std::max(std::abs(x),std::abs(z))!=ring||!Mine_Regions::candidate(seed,x,z))continue;
            const auto [mx,mz]=Mine_Regions::centre(seed,x,z);
            const auto plan=Mine_Regions::site(seed,x,z,g->get_height(mx,mz),World_Generator::sea_level());
            if(!plan)continue;
            const auto mine=make_mine_layout(plan->layout_seed);
            if(!mine.brood_web)continue;
            const auto b=*mine.brood_web;
            const V base{plan->x,plan->y,plan->z},anchor=base+V{b.x,b.y,b.z};
            ck(g->nearby_mine_broods(anchor.x,anchor.y,anchor.z,0)==std::vector<V>{anchor},
               "planned exact web discovered through bounded production query");
            Blocks native{*g,{}};
            if(native.at(anchor)!=Web_Contact::block||!stand(native,anchor))continue;
            if(const auto p=walkable_approach(native,anchor)){
                std::cout<<"NATURAL seed "<<seed<<" region "<<x<<' '<<z<<" base "<<base.x<<' '<<base.y<<' '<<base.z
                         <<" anchor "<<anchor.x<<' '<<anchor.y<<' '<<anchor.z<<" approach "
                         <<p->x<<' '<<p->y<<' '<<p->z<<std::endl;
                return {seed,anchor,*p,base,x,z};
            }
        }
    }
    throw std::runtime_error("no genuine proof site");
}
static void start(Chunk_Manager& w,const auto& g,const World_File& file,V anchor,V approach){
    w.set_world_generator(g);w.set_world_storage(file,g->get_storage_key());w.set_vertical_radius(3);
    w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    const auto stop=std::chrono::steady_clock::now()+50s;
    while(std::chrono::steady_clock::now()<stop){
        const auto p=feet(approach);w.update_player_position(p.x,p.y,p.z);
        if(loaded(w,approach)&&loaded(w,anchor)&&loaded(w,anchor-up)&&loaded(w,anchor+up)&&
           loaded(w,anchor+V{4,0,4})&&loaded(w,anchor-V{4,0,4}))return;
        std::this_thread::sleep_for(8ms);
    }
    throw std::runtime_error("mine must actually be resident");
}
int main(int argc,char** argv)try{
    ck(argc==2,"one new scratch directory");
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"real atlases");
    const auto path=fs::absolute(argv[1]),assets=fs::absolute("assets");
    ck(fs::create_directories(path),"refuse existing path");
    fs::create_directory_symlink(assets,path/"assets");fs::current_path(path);
    const auto s=find();const auto a=s.anchor,p=s.approach;
    const auto g=generator(s.seed,true),old=generator(s.seed,false);
    ck(g->mine_broods_enabled()&&!old->mine_broods_enabled()&&
       !generator(s.seed,true,8)->mine_broods_enabled()&&!generator(s.seed,true,9,Dimension_Id::Nether)->mine_broods_enabled()&&
       old->nearby_mine_broods(a.x,a.y,a.z,64).empty()&&g->nearby_mine_broods(a.x,INT32_MAX,a.z,64).empty(),
       "independent old/mode and extreme query gates");
    std::vector<uint32_t> x,y,z;
    Generation_Overlay on(section(a.x),section(a.y),section(a.z),x),off(section(a.x),section(a.y),section(a.z),y),
        native(section(a.x),section(a.y),section(a.z),z,nullptr,nullptr,true);
    g->place_mines_in_chunk(on);old->place_mines_in_chunk(off);g->place_mines_in_chunk(native);
    ck(!x.empty()&&x==y&&x==z,"intact original mine commands in CPU and GPU-compatible streams");

    World_Settings st;st.seed=s.seed;st.generation_folder="Classic";st.dimension="overworld";st.generation_algorithm=9;
    st.classic_landmarks=st.heathwatch_landmarks=st.snow_refuges=st.desert_cisterns=true;
    st.stone_borer_nests=st.rift_shrines=st.rift_equipment_rewards=true;
    st.mine_broods=true;st.game_mode="survival";st.name="Natural mine spinner verifier";
    st.has_player_position=true;st.player_x=feet(p).x;st.player_y=float(p.y);st.player_z=feet(p).z;
    const auto create_world=[&](const fs::path& loc){fs::create_directory(loc);World_File f(loc/"world.json");ck(f.save(st),"world settings");return f;};
    const auto gui=create_world(path/"gui"),save=create_world(path/"trial");
    {
        // Stage an unmodified naturally generated region so a normal renderer
        // can enter at the approach without creating a giant cold load.
        for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx)for(int dy=-1;dy<=1;++dy){
            const int cx=section(p.x)+dx,cy=section(p.y)+dy,cz=section(p.z)+dz;
            Chunk_Block_Grid blocks;generate_natural(*g,blocks,cx,cy,cz);
            ck(gui.save_chunk(cx,cy,cz,g->get_storage_key(),blocks),"write genuine generated region");
        }
        ck(gui.flush_chunks(g->get_storage_key()),"flush genuine region");
        std::cout<<"GUI_READY "<<(path/"gui")<<std::endl;
    }
    Mob_Player_View view;view.position=feet(p);view.spawn_radius=32;view.visibility_factor=0;view.night_light_floor=15;
    view.overworld=true;view.survival=true;
    Dropped_Item_Manager drops;
    std::string saved;
    {
        Chunk_Manager w(1,false);start(w,g,save,a,p);
        ck(actual(w,a)==Web_Contact::block&&get_block_props(actual(w,a-up)).is_solid,"normal generated cobweb and support resident");
        std::cout<<"LIGHT natural anchor "<<unsigned(actual_light(w,a))<<std::endl;
        ck(Mine_Spinner::dark_enough(actual_light(w,a)),"naturally dark selected web");
        Mobs_Update m;m.set_hostiles_enabled(true);
        advance(m,w,drops,view,450);
        saved=snapshot(m);ck(children(saved)==1,"expected one genuine native spawn after repeated periods");
        std::cout<<"PASS one produced wild kind18 after 450 owner ticks; no second while resident"<<std::endl;
        const auto record=std::string_view(saved).substr(saved.find("3 18 "));
        std::cout<<"WILD "<<record.substr(0,record.find('\n'))<<std::endl;
        ck(w.save_all(),"persist natural world");
        std::ofstream out(path/"kind18-save.txt");out<<saved;ck(bool(out),"write real wild owner save");
    }
    {
        Chunk_Manager w(1,false);start(w,g,save,a,p);
        Mobs_Update restored;restored.set_hostiles_enabled(true);
        std::ifstream in(path/"kind18-save.txt");restored.load_wild(in);
        ck(children(snapshot(restored))==1,"ordinary restart reads one existing kind18");
        advance(restored,w,drops,view,420);
        const auto reopened=snapshot(restored);
        ck(children(reopened)==1&&active_at(restored,spinner_position(reopened)),
           "restart truly wakes the existing creature, does not conjure a duplicate");
        auto short_view=view;short_view.spawn_radius=1;
        advance(restored,w,drops,short_view,420);
        const auto sleeping=snapshot(restored);
        ck(children(sleeping)==1&&!active_at(restored,spinner_position(sleeping)),
           "sleeping local creature prevents eligible anchor duplicates");
        std::cout<<"PASS exact wild save/reopen and bounded repeat while local creature sleeps"<<std::endl;
        const auto light_pos=a+up;
        ck(actual(w,light_pos)==B::Air&&w.set_block_world(light_pos.x,light_pos.y,light_pos.z,B::Torch),
           "add a stock player torch next to the anchor in this disposable copy");
        const auto settle_light=[&](bool dark){
            const auto until=std::chrono::steady_clock::now()+15s;
            while(std::chrono::steady_clock::now()<until){
                if(Mine_Spinner::dark_enough(actual_light(w,a))==dark)return true;
                const auto f=feet(p);w.update_player_position(f.x,f.y,f.z);std::this_thread::sleep_for(12ms);
            }
            return false;
        };
        ck(settle_light(false),"native torch light propagated into the anchor");
        const auto bright=unsigned(actual_light(w,a));
        Mobs_Update illuminated;illuminated.set_hostiles_enabled(true);
        advance(illuminated,w,drops,view,420);
        ck(children(snapshot(illuminated))==0,"propagated torch light prevents a genuine spawn");
        ck(w.set_block_world(light_pos.x,light_pos.y,light_pos.z,B::Air)&&settle_light(true),"torch removal returns the naturally dark anchor");
        Mobs_Update dark_again;dark_again.set_hostiles_enabled(true);
        advance(dark_again,w,drops,view,420);
        ck(children(snapshot(dark_again))==1,"after removing torch, the same dark natural anchor can spawn again");
        std::cout<<"PASS real added torch suppresses spawn at packed light "<<bright<<"; clearing restores in-game spawn"<<std::endl;
        Mobs_Update disabled;disabled.set_hostiles_enabled(true);
        g->set_mine_broods(false);advance(disabled,w,drops,view,350);
        ck(children(snapshot(disabled))==0,"old-world off never spawns");
        g->set_mine_broods(true);
        ck(w.set_block_world(a.x,a.y,a.z,B::Air),"break selected anchor in disposable copy");
        std::optional<V> chosen;
        for(int z=-4;z<=4&&!chosen;++z)for(int x=-4;x<=4;++x){
            const auto at=a+V{x,0,z},dist=at-p;
            if(at==a||dist.x*dist.x+dist.z*dist.z<36||dist.x*dist.x+dist.z*dist.z>26*26)continue;
            if(loaded(w,at)&&actual(w,at)==B::Air&&actual(w,at-up)==B::Spruce_Planks&&actual(w,at+up)==B::Air){
                chosen=at;break;
            }
        }
        ck(chosen.has_value(),"normal dry in-range decoy position in the same gallery");
        const auto decoy=*chosen;
        ck(w.set_block_world(decoy.x,decoy.y,decoy.z,Web_Contact::block),"place ordinary decoy web above original Spruce floor");
        ck(std::ranges::none_of(g->nearby_mine_broods(decoy.x,decoy.y,decoy.z,0),
              [&](V cell){return cell==decoy;}),"decoy has no natural mine provenance");
        Mobs_Update broken;broken.set_hostiles_enabled(true);advance(broken,w,drops,view,420);
        ck(children(snapshot(broken))==0,"broken anchor and manually placed elsewhere cannot spawn");
        ck(w.save_all(),"persist removed web");
    }
    {
        Chunk_Manager w(1,false);start(w,g,save,a,p);
        ck(actual(w,a)==B::Air,"disconnected anchor remains absent from reopen");
        Mobs_Update m;m.set_hostiles_enabled(true);advance(m,w,drops,view,350);
        ck(children(snapshot(m))==0,"after real reload broken marker does not reappear");
    }
    std::cout<<"PASS flag off and broken/decoy/reopen controls; mine voxels and command order unchanged"<<std::endl;
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
