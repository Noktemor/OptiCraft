// Runtime SnowShelter regression. Optional external Stage111 command-word
// references are from capture_old.cpp linked against the exact old game.
// From source root after a normal native build:
//   python3 tools/link_mesh_fixture.py build build/snow_refuge_native tests/integration/snow_refuge_native.cpp
//   (cd build && ./snow_refuge_native ./new-refuge-world /optional/old-words)
#include "entities/player/Player.h"
#include "world/blocks/Container_Session.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Block_Entity.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/structures/Temple_Regions.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace fs=std::filesystem;
using V=glm::ivec3;
using B=Block_Types;
using namespace std::chrono_literals;
using Temple_Regions::floor_div;
struct Site {uint32_t seed;int cx,cz,x,y,z;};
constexpr std::array old_sites{
 Site{31337,-9,-9,-4250,75,-4448},Site{31337,-4,-7,-1726,79,-3191},
 Site{31337,2,0,1306,65,347},Site{31337,5,2,2770,69,1438},
 Site{31337,-8,10,-3880,72,5252},Site{12095,-9,-7,-4327,63,-3463},
 Site{12095,5,-1,2882,76,-115},Site{12095,3,4,1665,72,2198},
 Site{12095,-4,12,-1822,65,6306},Site{17467,-11,-2,-5487,82,-619},
 Site{17467,0,1,398,67,912},Site{17467,-3,12,-1136,69,6374},
 Site{95996,-2,-12,-750,74,-5744},Site{95996,-3,-9,-1286,62,-4335},
 Site{95996,11,-8,5894,62,-3764},Site{95996,-3,-7,-1405,61,-3384},
 Site{95996,2,-6,1128,61,-2889},Site{95996,-8,6,-3836,63,3435},
};
static void ck(bool p,const char* what){if(!p)throw std::runtime_error(what);}
static std::string label(Site s){return std::to_string(s.seed)+"-"+std::to_string(s.cx)+"-"+std::to_string(s.cz);}
static V origin(Site s){return {s.x-24,s.y,s.z-24};}
static V outer(Site s){return origin(s)+V{26,6,22};}
static bool is_loaded(const Chunk_Manager& w,V p){
    const auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);
    return w.is_chunk_loaded(c.x,c.y,c.z);
}
static void around(Chunk_Manager& w,V center,const std::vector<V>& points){
    const auto until=std::chrono::steady_clock::now()+50s;
    do{
        w.update_player_position(center.x+.5f,center.y+.5f,center.z+.5f);
        if(std::all_of(points.begin(),points.end(),[&](V p){return is_loaded(w,p);}))return;
        std::this_thread::sleep_for(8ms);
    }while(std::chrono::steady_clock::now()<until);
    throw std::runtime_error("resident structural support/chest/entrance sections unavailable");
}
static auto block(const Chunk_Manager& w,V p){
    ck(is_loaded(w,p),"expected actual resident section, not generator fallback");
    return w.get_block_world(p.x,p.y,p.z);
}
static std::vector<std::pair<V,std::vector<uint32_t>>> overlays(const World_Generator& g,Site s){
    std::vector<std::pair<V,std::vector<uint32_t>>> out;
    const auto section=[](int n){const int quotient=n/32;return quotient-int(n%32<0);};
    const V lo{section(s.x-24),section(s.y-10),section(s.z-24)};
    const V hi{section(s.x+24),section(s.y+18),section(s.z+24)};
    for(int z=lo.z;z<=hi.z;++z)
     for(int x=lo.x;x<=hi.x;++x)
      for(int y=lo.y;y<=hi.y;++y){
        auto& [where,words]=out.emplace_back(V{x,y,z},std::vector<uint32_t>{});
        std::vector<uint32_t> native;
        Generation_Overlay cpu(x,y,z,words),gpu(x,y,z,native,nullptr,nullptr,true);
        g.place_temples_in_chunk(cpu);g.place_temples_in_chunk(gpu);
        ck(words==native,"ordered CPU/native GPU structure stream mismatch");
      }
    return out;
}
static void byte_compare(const fs::path& reference,Site site,const auto& streams){
    std::ifstream in(reference/(label(site)+".words"),std::ios::binary);
    ck(bool(in),"missing independent Stage111 reference site");
    for(const auto& [chunk,actual]:streams){
        (void)chunk;
        uint32_t n=0;in.read(reinterpret_cast<char*>(&n),sizeof(n));ck(in&&n==actual.size(),"different old world stream length");
        std::vector<uint32_t> reference_words(n);
        in.read(reinterpret_cast<char*>(reference_words.data()),n*sizeof(uint32_t));
        ck(in&&reference_words==actual,"old world structure changed relative to exact Stage111");
    }
    ck(in.peek()==std::char_traits<char>::eof(),"unexpected extra old stream bytes");
}
static auto generator(uint32_t seed,bool enabled,Dimension_Id d=Dimension_Id::Overworld,uint32_t version=9);
static void exercise(const fs::path& new_save,const fs::path& reference);
int main(int argc,char** argv)try{
    ck(argc==2||argc==3,"required new directory [independent old words]");
    const auto path=fs::absolute(argv[1]);
    const fs::path ref=argc==3?fs::absolute(argv[2]):fs::path{};
    ck(fs::create_directories(path),"refuse existing save directory");
    auto& atlases=Atlas_Registry::get_instance();
    ck(atlases.load_all("assets/atlases",false)>0,"atlas files");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    exercise(path,ref);
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
static auto generator(uint32_t seed,bool enabled,Dimension_Id d,uint32_t version){
    auto gen=std::make_shared<World_Generator>("Classic",seed,d);
    gen->set_generation_algorithm(version);gen->set_classic_landmarks(true);
    gen->set_heathwatch_landmarks(true);gen->set_snow_refuges(enabled);
    return gen;
}
static auto stash(Site s){using namespace Snow_Refuge;return origin(s)+V{stash_x,stash_y,stash_z};}
static auto patient(Site s){using namespace Snow_Refuge;return origin(s)+V{patient_x,patient_y,patient_z};}
static auto metadata(const Chunk_Manager& w,V p){return w.get_block_meta_world(p.x,p.y,p.z);}
static auto info(const World_Generator& g,V p){return g.temple_chest_info(p.x,p.y,p.z);}
static auto local(const World_Generator& g,V p,int radius=24){return g.nearby_snow_refuge_residents(p.x,p.y,p.z,radius);}
static bool same_blocks(const std::vector<Temple_Block>& a,const std::vector<Temple_Block>& b){
    return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin(),[](const auto& lhs,const auto& rhs){
        return lhs.x==rhs.x&&lhs.y==rhs.y&&lhs.z==rhs.z&&lhs.type==rhs.type&&lhs.meta==rhs.meta;
    });
}
static void ordinary_variants(){
    for(auto kind:{Temple_Kind::Legacy,Temple_Kind::JungleShrine,Temple_Kind::MarshHut,
                   Temple_Kind::ForestLodge,Temple_Kind::Heathwatch}){
        for(bool ruin:{false,true}){
            auto a=make_temple_layout(1563216074,ruin,kind,false),b=make_temple_layout(1563216074,ruin,kind,true);
            ck(!a.snow_refuge&&!b.snow_refuge&&a.tile_offsets==b.tile_offsets&&same_blocks(a.blocks,b.blocks)&&
               same_blocks(a.chests,b.chests)&&same_blocks(a.secret_chests,b.secret_chests)&&
               same_blocks(a.spawners,b.spawners)&&same_blocks(a.hazards,b.hazards),"opt-in altered unrelated temple layout");
        }
    }
}
static void physics_route(Chunk_Manager& w,V start){
    using namespace Snow_Refuge;
    Player p;p.set_double_jump_flight(false);p.set_fall_damage_enabled(true);
    const auto hatch_pos=start+V{hatch_x,hatch_y,hatch_z};
    const auto stand=glm::vec3(hatch_pos)+glm::vec3(.5f,1.25f,.5f);
    p.set_position(stand);
    auto wait=[&](int n){for(int i=0;i<n;++i)p.update(.02f,w);};
    wait(40);
    ck(p.get_position().y>=float(hatch_pos.y)+.97f,"closed stock trapdoor supports standing player");
    auto meta=metadata(w,hatch_pos);ck((meta&4u)==0,"hatch starts naturally closed");
    // Toggle metadata to the same ordinary open-bit result; GUI interaction is
    // covered separately. All movement after toggling uses actual Player physics.
    ck(w.set_block_meta_world(hatch_pos.x,hatch_pos.y,hatch_pos.z,meta|4u),"open existing hatch state");
    p.reset_velocity();p.set_position(stand);
    wait(40);
    ck(p.get_position().y<float(hatch_pos.y)+.97f&&p.get_position().y>=float(start.y)+4.4f,
       "opened side hatch passes a real player body to top step");
    auto go=[&](glm::vec2 target){
        for(int i=0;i<220;++i){
            const auto pos=p.get_position(),dir=glm::vec3(target.x-pos.x,0,target.y-pos.z);
            if(glm::length(dir)<.17f){wait(4);return;}
            const auto unit=glm::normalize(dir);
            Input_Manager::Move_Input in{};in.forward=1.f;
            p.set_movement_input(in,unit,{-unit.z,0,unit.x});p.update(.02f,w);
        }
        const auto at=p.get_position();
        std::cerr<<"route collision at "<<at.x<<','<<at.y<<','<<at.z<<" wanted "<<target.x<<','<<target.y<<'\n';
        throw std::runtime_error("actual walking route blocked by geometry");
    };
    go({start.x+21.5f,start.z+22.45f});wait(20);
    const auto lower=p.get_position();
    ck(lower.y>start.y+.9f&&lower.y<start.y+1.2f,"stairs deliver real player to lower landing");
    ck(p.is_alive()&&!p.is_in_liquid(),"normal safe dry approach");
    std::cout<<"PASS actual Player collision: closed hatch holds, open hatch descends to landing at y="<<lower.y<<std::endl;
}
static void exercise(const fs::path& path,const fs::path& reference){
    using namespace Snow_Refuge;
    ordinary_variants();
    int positives=0,negatives=0;std::optional<Site> seen;
    for(const auto s:old_sites){
        auto old=generator(s.seed,false),g=generator(s.seed,true);
        auto a=overlays(*old,s),b=overlays(*g,s);
        if(!reference.empty())byte_compare(reference,s,a);
        const auto normal=info(*g,outer(s)),classic=info(*old,outer(s)),spare=info(*g,stash(s));
        ck(normal&&classic&&normal->kind==Temple_Kind::SnowShelter&&!normal->hidden&&!normal->healing_stash&&
           classic->kind==normal->kind&&!classic->hidden,"original natural SnowShelter exterior chest kept");
        ck(!info(*old,stash(s))&&local(*old,patient(s)).empty(),"opted-out SnowShelter sees new stash/resident");
        auto markers=local(*g,patient(s));
        if(spare){
            ck(spare->healing_stash&&spare->hidden&&spare->kind==Temple_Kind::SnowShelter,"exact stash classified");
            ck(a!=b&&markers.size()==1&&markers[0]==patient(s),"selected stash and cursor appear together");
            ck(local(*g,patient(s)+V{25,0,0}).empty()&&local(*g,patient(s)+V{0,25,0}).empty()&&
               !info(*g,stash(s)+V{1,0,0}),"lookup leaks to neighboring tile or beyond bounded marker query");
            ++positives;seen=s;
            std::cout<<"SELECTED "<<label(s)<<" patient "<<patient(s).x<<' '<<patient(s).y<<' '<<patient(s).z<<std::endl;
        }else{
            ck(a==b&&markers.empty(),"nonselected old/new SnowShelter differ");
            ++negatives;
        }
    }
    ck(positives>0&&negatives>0&&seen,"selected and unselected genuine shelters in sample");
    ck(!generator(31337,true,Dimension_Id::Nether)->snow_refuges_enabled()&&
       !generator(31337,true,Dimension_Id::End)->snow_refuges_enabled()&&
       !generator(31337,true,Dimension_Id::Overworld,8)->snow_refuges_enabled(),
       "wrong dimension / old terrain algorithm enables new room");
    auto no_classic=generator(31337,true);no_classic->set_classic_landmarks(false);
    ck(!no_classic->snow_refuges_enabled(),"classic landmarks off still enables refuge");
    auto reset=generator(seen->seed,false);ck(!info(*reset,stash(*seen)),"disabled pre-cache");
    reset->set_snow_refuges(true);ck(info(*reset,stash(*seen)).has_value(),"enabled stale plan cache");
    reset->set_snow_refuges(false);ck(!info(*reset,stash(*seen)),"disabled stale plan cache");

    const Site seam{12095,26,14,13471,63,7499};
    auto seam_gen=generator(seam.seed,true);
    const bool actual_seam=local(*seam_gen,patient(seam))==std::vector<V>{patient(seam)};
    ck(actual_seam,"known salt-selected vertical seam rejected by natural layout");
    const auto base=origin(seam),resident=patient(seam),reward=stash(seam);
    ck(floor_div(resident.y,32)!=floor_div(resident.y-1,32),"actual resident and support across adjacent vertical sections");
    const auto save=World_File(path/"world.json");
    const std::string legacy=R"({"name":"Stage111 baseline","seed":12095,"generation_algorithm":9,"classic_landmarks":1})";
    {std::ofstream old(save.get_path());old<<legacy;}
    World_Settings st;st.snow_refuges=true;
    ck(save.load(st)&&!st.snow_refuges&&st.generation_algorithm==9,"absent old flag must not enable room");
    st.snow_refuges=true;st.heathwatch_landmarks=true;st.name="Real Stage112 Snow Refuge";st.game_mode="survival";
    st.has_player_position=true;st.player_x=float(base.x)+24.5f;st.player_y=float(base.y)+6.f;st.player_z=float(base.z)+30.5f;
    ck(save.save(st),"save new opted-in setting");
    st.snow_refuges=false;ck(save.load(st)&&st.snow_refuges,"reload persisted terrain opt-in");
    auto bind=[&](Chunk_Manager& w){
        w.set_world_generator(seam_gen);w.set_world_storage(save,seam_gen->get_storage_key());
        w.set_vertical_radius(2);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
        around(w,resident,{resident,resident-V{0,1,0},resident+V{0,1,0},reward,outer(seam),base+V{21,5,26},base+V{21,0,23},base+V{24,0,22}});
    };
    {
        Chunk_Manager w(1,false);bind(w);
        ck(block(w,resident)==B::Air&&block(w,resident+V{0,1,0})==B::Air&&
           block(w,resident-V{0,1,0})==patient_floor,"resident receives one supported dry cell across seam");
        ck(block(w,reward)==B::Chest&&block(w,reward+V{1,0,0})==B::Alchemy_Station&&
           block(w,outer(seam))==B::Chest,"both genuine chests and physically generated brewing stand");
        const auto hatch_pos=base+V{hatch_x,hatch_y,hatch_z};
        ck(block(w,hatch_pos)==hatch&&block(w,base+V{22,6,27})==lantern,"natural hatch + light cue");
        for(int z=23;z<=26;++z){
            const V stair=base+V{21,z-22,z};
            ck(block(w,stair)==B::Spruce_Stairs&&get_block_props(block(w,stair-V{0,1,0})).is_solid,
               "all four stairs lie on proper support");
        }
        physics_route(w,base);
        auto* locker=w.get_block_entity(reward.x,reward.y,reward.z);
        auto* original=w.get_block_entity(outer(seam).x,outer(seam).y,outer(seam).z);
        ck(locker&&original&&locker->slots.size()==27&&
           std::count_if(locker->slots.begin(),locker->slots.end(),[](const auto& v){return !v.is_empty();})==3,
           "exact three nonempty generated remedy slots and ordinary supply chest");
        ck(locker->slots[3].type==B::Golden_Apple&&locker->slots[3].count==1&&
           locker->slots[11].type==B::Weakness_Splash&&locker->slots[11].count==1&&locker->slots[19].type==B::Weakness_Splash&&locker->slots[19].count==1&&
           std::any_of(original->slots.begin(),original->slots.end(),[](const auto& v){return v.type==B::Baked_Potato;}),
           "ordinary snow supply recipe unaffected; one apple and two dose kit");
        Inventory bag;bag.set_mode(Game_Mode::Survival);Container_Session session;
        session.open(*locker);session.quick_move(3,bag);session.quick_move(11,bag);session.quick_move(19,bag);
        ck(bag.has_resource(B::Golden_Apple,1)&&!bag.has_resource(B::Golden_Apple,2)&&
           bag.has_resource(B::Weakness_Splash,2)&&!bag.has_resource(B::Weakness_Splash,3),
           "normal container transfer conserved generated kit");
        ck(w.save_all(),"flush real chest/terrain owner state");
    }
    {
        Chunk_Manager w(1,false);bind(w);
        auto* locker=w.get_block_entity(reward.x,reward.y,reward.z);
        ck(locker&&std::all_of(locker->slots.begin(),locker->slots.end(),[](const auto& v){return v.is_empty();}),
           "emptied real stash never refills on native reload");
        ck((metadata(w,base+V{hatch_x,hatch_y,hatch_z})&4u)!=0,"hatch metadata survives no synthetic room edits");
    }
    std::cout<<"PASS "<<positives<<" selected / "<<negatives<<" unchanged samples; local marker + seam resident/support, persisted gates and emptied stash"<<std::endl;
}
