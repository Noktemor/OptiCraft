// Native production-link fixture for Stage117. From OptiCraft root:
//   python3 tools/link_mesh_fixture.py BUILD /tmp/dry_cistern_world tests/integration/dry_cistern_world.cpp
//   (cd BUILD && /tmp/dry_cistern_world --find 8 4)
//   (cd BUILD && /tmp/dry_cistern_world --site SEED REGION_X REGION_Z /tmp/NEW_cistern [old_v9_words old_v8_words])
//   (cd BUILD && /tmp/dry_cistern_world --preserve SEED ORIGIN_X ORIGIN_Y ORIGIN_Z old_v9_words)
// Optional old word references are exact prior-release temple command streams;
// use the same seed/origin, flags classic/heathwatch/refuges=true, x/z+48/y+18
// inclusive, loop sections Z/X/Y and write uint32_t count then ordered words.
#include "entities/player/Inventory.h"
#include "entities/player/Player.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "physics/Raycast.h"
#include "world/blocks/Container_Session.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/World_Generator.h"
#include "world/logic/Logic_Manager.h"
#include "world/storage/World_File.h"
#include "world/structures/Dry_Cistern.h"
#include "world/structures/Temple_Regions.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace std::chrono_literals;
namespace fs=std::filesystem;
namespace D=Dry_Cistern;
using V=glm::ivec3;
using B=Block_Types;
using G=World_Generator;
static constexpr V up{0,1,0};
static V cv(D::Cell p){return {p.x,p.y,p.z};}
static void ck(bool yes,const char* why){if(!yes)throw std::runtime_error(why);}
static int section(int x){return Temple_Regions::floor_div(x,32);}
static auto make_gen(uint32_t seed,bool enable,
                    Dimension_Id dim=Dimension_Id::Overworld,uint32_t version=9,bool classic=true){
    auto g=std::make_shared<G>("Classic",seed,dim);
    g->set_generation_algorithm(version);g->set_classic_landmarks(classic);
    g->set_heathwatch_landmarks(true);g->set_snow_refuges(true);g->set_desert_cisterns(enable);
    return g;
}
static V origin(V entry){return entry-cv(D::entrance);}
static void triplet(V p){std::cout<<p.x<<' '<<p.y<<' '<<p.z;}
static void found(uint32_t seed,int cx,int cz,V entry){
    const auto lo=origin(entry);
    const auto mins=lo+V{D::min_x,D::min_y,D::min_z},maxs=lo+V{D::max_x,D::max_y,D::max_z};
    const unsigned seams=(section(mins.x)!=section(maxs.x)?1:0)|(section(mins.y)!=section(maxs.y)?2:0)|
                         (section(mins.z)!=section(maxs.z)?4:0);
    std::cout<<"SITE seed "<<seed<<" region "<<cx<<' '<<cz<<" entry ";triplet(entry);
    std::cout<<" origin ";triplet(lo);std::cout<<" lever ";triplet(lo+cv(D::lever));
    std::cout<<" treasure ";triplet(lo+cv(D::treasure));
    std::cout<<" supplies ";triplet(lo+cv(D::supplies));
    std::cout<<" seam mask XYZ "<<seams<<std::endl;
}
static void scan(int radius,int want){
    ck(radius>=0&&radius<=64&&want>0,"scan radius/count in bounds");
    unsigned accepted=0,rejected=0,steep=0,low=0,wet=0;
    for(auto seed:{42u,1234u,31337u,95996u,17467u,12095u,205091u}){
        auto gen=make_gen(seed,true);
        for(int r=0;r<=radius;++r)
         for(int z=-r;z<=r;++z)
          for(int x=-r;x<=r;++x){
            if(std::max(std::abs(x),std::abs(z))!=r)continue;
            const auto entry=gen->dry_cistern_entrance_in_region(x,z);
            if(!entry){
                ++rejected;
                if(!Temple_Regions::dry_cistern_candidate(seed,x,z))continue;
                const auto [px,pz]=Temple_Regions::centre(seed,x,z);
                if(gen->surface_biome_id(px,pz)!=Biome_Id::Desert)continue;
                const int h=gen->get_height(px,pz);
                const int ox=px-D::center,oz=pz-D::center;
                if(h<=G::sea_level()+6){
                    if(++low==1)std::cout<<"REJECTED natural low Desert "<<seed<<' '<<x<<' '<<z<<" elevation "<<h<<std::endl;
                    continue;
                }
                bool cliff=false;
                for(int a=D::entry_min_x;a<=D::entry_max_x;++a)
                  for(int b=D::entrance.z;b<=D::entrance.z+1;++b)
                    cliff|=std::abs(gen->get_height(ox+a,oz+b)-h)>1;
                for(int a:{D::min_x,D::max_x})for(int b:{D::min_z,D::max_z})
                    cliff|=std::abs(gen->get_height(ox+a,oz+b)-h)>3;
                if(cliff&&++steep==1)std::cout<<"REJECTED natural steep Desert "<<seed<<' '<<x<<' '<<z<<std::endl;
                // Spot-check the resident river/lake probe independently if a
                // rejected position's footprint is already hydrologically ready.
                if(wet==0)for(int a:{D::min_x,D::center,D::max_x})for(int b:{D::min_z,D::center,D::max_z})
                  for(int y=h-12;y<=h+2&&wet==0;++y)
                    if(gen->try_inland_water(ox+a,y,oz+b).value_or(false)){
                        ++wet;std::cout<<"REJECTED real wet footprint "<<seed<<' '<<x<<' '<<z<<std::endl;
                    }
                continue;
            }
            found(seed,x,z,*entry);
            if(++accepted>=unsigned(want)){
                std::cout<<"PASS scan "<<accepted<<" accepted / "<<rejected<<" rejected (early stop; "<<steep<<" steep, "<<low<<" low, "<<wet<<" independently wet)\n";return;
            }
          }
    }
    ck(accepted>0,"no natural accepted site in bounded candidate scan");
    std::cout<<"PASS scan "<<accepted<<" accepted / "<<rejected<<" rejected (full sample)\n";
}
using Stream=std::vector<std::pair<V,std::vector<uint32_t>>>;
static Stream streams(const G& g,V lo){
    Stream out;
    const auto hi=lo+V{48,18,48};
    for(int z=section(lo.z);z<=section(hi.z);++z)
     for(int x=section(lo.x);x<=section(hi.x);++x)
      for(int y=section(lo.y);y<=section(hi.y);++y){
        auto& [where,cpu]=out.emplace_back(V{x,y,z},std::vector<uint32_t>{});
        (void)where;
        std::vector<uint32_t> native;
        Generation_Overlay a(x,y,z,cpu),b(x,y,z,native,nullptr,nullptr,true);
        g.place_temples_in_chunk(a);g.place_temples_in_chunk(b);
        ck(cpu==native,"temple command stream disagrees with native GPU-compatible scene");
      }
    return out;
}
static void match_old(const Stream& actual,const fs::path& ref){
    std::ifstream bytes(ref,std::ios::binary);
    ck(bool(bytes),"exact prior-release stream reference unavailable");
    for(const auto& [pos,words]:actual){
        (void)pos;uint32_t n=0;bytes.read(reinterpret_cast<char*>(&n),sizeof n);
        ck(bytes&&n==words.size(),"different old temple word count");
        if(n){
            std::vector<uint32_t> old(n);
            bytes.read(reinterpret_cast<char*>(old.data()),n*sizeof(uint32_t));
            ck(bytes&&old==words,"old ordered temple words changed");
        }
    }
    ck(bytes.peek()==std::char_traits<char>::eof(),"unexpected prior-release trailing data");
}
static bool loaded(const Chunk_Manager& w,V p){
    const auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);
    return w.is_chunk_loaded(c.x,c.y,c.z);
}
static B tile(const Chunk_Manager& w,V p){
    ck(loaded(w,p),"actual resident data required");
    return w.get_block_world(p.x,p.y,p.z);
}
static uint8_t meta(const Chunk_Manager& w,V p){return w.get_block_meta_world(p.x,p.y,p.z);}
static auto* entity(Chunk_Manager& w,V p){return w.get_block_entity(p.x,p.y,p.z);}
static bool vacant(const Block_Entity& e){
    return std::all_of(e.slots.begin(),e.slots.end(),[](const auto& s){return s.is_empty();});
}
static int count(const Block_Entity& e,B item){
    int n=0;for(const auto& s:e.slots)if(s.type==item)n+=s.count;return n;
}
static void wait_chunks(Chunk_Manager& w,V start,const std::vector<V>& spots){
    const auto deadline=std::chrono::steady_clock::now()+55s;
    do{
        w.update_player_position(start.x+.5f,start.y+.5f,start.z+.5f);
        if(std::all_of(spots.begin(),spots.end(),[&](V p){return loaded(w,p);}))return;
        std::this_thread::sleep_for(8ms);
    }while(std::chrono::steady_clock::now()<deadline);
    throw std::runtime_error("actual natural structure chunks did not finish");
}
static bool door_open(const Chunk_Manager& w,V p){
    return (meta(w,p)&4u)&&(meta(w,p+up)&4u);
}
static void walk_check(Chunk_Manager& w,V lo,Logic_Manager& logic,const Logic_Manager::World_Access& access){
    const auto lower=lo+cv(D::lower_landing), target=lo+cv(D::door), lever=lo+cv(D::lever);
    Player p;p.set_double_jump_flight(false);p.set_fall_damage_enabled(true);
    p.set_position(glm::vec3(lo+V{24,6,34})+glm::vec3(.5f,.0625f,.5f));
    const glm::vec3 forward{0,0,-1},right{1,0,0};
    const auto move=[&](int ticks,bool moving,float side=0.f){
        Input_Manager::Move_Input in{};in.forward=moving?1.f:0.f;in.strafe=side;
        for(int i=0;i<ticks;++i){p.set_movement_input(in,forward,right);p.update(.02f,w);}
    };
    move(10,false);
    for(int i=0;i<190&&p.get_position().z>lower.z+.55f;++i)move(1,true);
    move(16,false);
    const auto at=p.get_position();
    ck(std::abs(at.y-lower.y)<.2f&&std::abs(at.z-(lower.z+.5f))<.26f&&p.is_alive()&&!p.is_in_liquid(),
       "real Player walked down dry stair treads to lower landing");
    move(45,true);
    ck(p.get_position().z>target.z+.17f,"shut iron door blocks ordinary player movement");
    // A stock iron door has a raycast aperture in its upper half. Physical
    // blocking alone would let the player reach a directly aligned chest.
    const auto stash=lo+cv(D::treasure);
    unsigned rays=0;
    for(float x:{23.35f,24.1f,24.3f,24.5f,24.7f,24.9f,25.65f})
      for(float y:{3.28f,3.5f,3.62f,3.83f})
        for(float z:{21.48f,21.65f,22.1f,22.8f})
          for(float side:{.15f,.5f,.85f})
            for(float height:{.18f,.53f,.85f}){
                const glm::vec3 eye=glm::vec3(lo)+glm::vec3(x,y,z);
                const glm::vec3 at=glm::vec3(stash)+glm::vec3(side,height,.95f);
                const auto hit=Raycast::cast(eye,at-eye,6.f,w);
                ck(!hit.hit||V(hit.block_x,hit.block_y,hit.block_z)!=stash,
                   "closed-gate real ray reaches treasure through aperture");
                ++rays;
            }
    const glm::vec3 operating_eye=glm::vec3(lo)+glm::vec3(25.5f,3.62f,23.1f);
    const glm::vec3 handle=glm::vec3(lever)+glm::vec3(.53f,.55f,.5f);
    const auto lever_hit=Raycast::cast(operating_eye,handle-operating_eye,6.f,w);
    ck(lever_hit.hit&&V(lever_hit.block_x,lever_hit.block_y,lever_hit.block_z)==lever,
       "actual player eye has clear lever hitbox, not just a direct logic call");
    std::cout<<"PASS "<<rays<<" closed-gate rays cannot interact with the treasure; clear actual lever ray\n";
    ck(Logic_Manager::has_support_for(access,lever,tile(w,lever),meta(w,lever))&&logic.interact(access,lever),
       "stock supported copper lever toggled by interaction");
    for(int i=0;i<6;++i)logic.step(access);
    ck(door_open(w,target),"the single real lever opened both ordinary metal door halves");
    move(33,true);move(10,false);
    ck(p.get_position().z<target.z-.15f&&p.is_alive()&&!p.is_in_liquid(),"ordinary Player squeezes through opened chamber door");
    for(int i=0;i<125&&p.get_position().x>lo.x+21.55f;++i)move(1,false,-1.f);
    move(8,false);
    ck(std::abs(p.get_position().x-(lo.x+21.5f))<.25f,"Player reached the western bypass");
    for(int i=0;i<134&&p.get_position().z>lo.z+16.6f;++i)move(1,true);
    move(8,false);
    ck(p.get_position().z<lo.z+17.f&&p.is_alive(),"Player walked around the shield wall");
    const auto eye=p.get_position()+glm::vec3(0.f,p.get_eye_height(),0.f);
    const auto chest_ray=Raycast::cast(eye,glm::vec3(stash)+glm::vec3(.5f)-eye,6.f,w);
    ck(chest_ray.hit&&V(chest_ray.block_x,chest_ray.block_y,chest_ray.block_z)==stash,
       "a normal eye can interact with the treasure after walking around screen");
    ck(logic.interact(access,lever),"toggle the same stable lever off");
    for(int i=0;i<6;++i)logic.step(access);
    ck(!((meta(w,target)|meta(w,target+up))&4u),"ordinary copper logic closes both halves");
    ck(logic.interact(access,lever),"reopen to persist real powered metadata");
    for(int i=0;i<6;++i)logic.step(access);
    ck(door_open(w,target),"second open succeeded");
    std::cout<<"PASS real dry descent, no passage while shut, lever opens BOTH halves, player enters, closes and reopens\n";
}
static void verify(uint32_t seed,int cx,int cz,const fs::path& path,
                   const fs::path& baseline9,const fs::path& baseline8){
    auto gen=make_gen(seed,true),off=make_gen(seed,false),old=make_gen(seed,true,Dimension_Id::Overworld,8);
    const auto entry=gen->dry_cistern_entrance_in_region(cx,cz);
    ck(entry.has_value(),"known natural site unavailable");
    found(seed,cx,cz,*entry);
    const auto lo=origin(*entry), treasure=lo+cv(D::treasure), supplies=lo+cv(D::supplies);
    const auto gate=lo+cv(D::door), lever=lo+cv(D::lever);
    const auto surface=lo+V{D::center,D::ground_y,D::center};
    ck(gen->surface_biome_id(surface.x,surface.z)==Biome_Id::Desert,"confirmed actual desert, not an authored flat world");
    const int h=gen->get_height(surface.x,surface.z);
    ck(h==surface.y&&h>G::sea_level()+6&&h<=221&&Temple_Regions::dry_cistern_candidate(seed,cx,cz)&&
       !Temple_Regions::candidate(seed,cx,cz),
       "real selected site clears sea level in a disjoint spare temple stream");
    for(int x=D::entry_min_x;x<=D::entry_max_x;++x)
      for(int z=D::entrance.z;z<=D::entrance.z+1;++z)
        ck(std::abs(gen->get_height(lo.x+x,lo.z+z)-h)<=1,"natural one-step entry lip");
    for(int x=D::min_x;x<=D::max_x;++x)for(int z=D::min_z;z<=D::max_z;++z)
        ck(std::abs(gen->get_height(lo.x+x,lo.z+z)-h)<=3,"natural tolerable footprint slopes");
    const auto enabled=streams(*gen,lo),disabled=streams(*off,lo),v8=streams(*old,lo);
    ck(enabled!=disabled,"combined temple words include the new landmark only for new-world opt-in");
    if(!baseline9.empty()){match_old(disabled,baseline9);match_old(v8,baseline8);}
    ck(!off->dry_cistern_entrance_in_region(cx,cz)&&!old->dry_cistern_entrance_in_region(cx,cz)&&
       !make_gen(seed,true,Dimension_Id::Nether)->dry_cistern_entrance_in_region(cx,cz)&&
       !make_gen(seed,true,Dimension_Id::End)->dry_cistern_entrance_in_region(cx,cz)&&
       !make_gen(seed,true,Dimension_Id::Overworld,9,false)->dry_cistern_entrance_in_region(cx,cz),
       "disabled / old algorithm / wrong dimension / absent classic landmark gates");
    ck(!gen->dry_cistern_entrance_in_region(INT32_MIN,0)&&
       !gen->dry_cistern_entrance_in_region(0,INT32_MAX),"invalid far region rejects rather than overflows");
    const auto prize=gen->temple_chest_info(treasure.x,treasure.y,treasure.z);
    const auto kit=gen->temple_chest_info(supplies.x,supplies.y,supplies.z);
    ck(prize&&prize->kind==Temple_Kind::DryCistern&&prize->hidden&&kit&&kit->kind==Temple_Kind::DryCistern&&!kit->hidden&&
       !gen->temple_chest_info(treasure.x+1,treasure.y,treasure.z)&&
       !off->temple_chest_info(treasure.x,treasure.y,treasure.z),"separate exact site reward and supply classifiers");
    off->set_desert_cisterns(true);
    ck(off->dry_cistern_entrance_in_region(cx,cz)==entry,"live cache invalidates when enabling");
    off->set_desert_cisterns(false);
    ck(!off->dry_cistern_entrance_in_region(cx,cz),"live cache invalidates when disabling");
    std::cout<<"PASS terrain flags, natural Desert, exact marker scope, ordered CPU/native-scene command parity in "
             <<enabled.size()<<" padded sections"<<(baseline9.empty()?"":" and byte-equal prior V9-off and V8")<<'\n';

    const auto storage=World_File(path/"world.json");
    {std::ofstream f(storage.get_path());f<<"{\"name\":\"Old reference\",\"seed\":"<<seed
      <<",\"generation_algorithm\":9,\"classic_landmarks\":1}";}
    World_Settings spec;spec.desert_cisterns=true;
    ck(storage.load(spec)&&!spec.desert_cisterns,"old world without field remains off");
    spec.desert_cisterns=true;spec.heathwatch_landmarks=true;spec.snow_refuges=true;
    ck(storage.save(spec),"persist opted-in V9 fixture");
    spec.desert_cisterns=false;ck(storage.load(spec)&&spec.desert_cisterns,"read back formal world settings");
    auto setup=[&](Chunk_Manager& w){
        w.set_world_generator(gen);w.set_world_storage(storage,gen->get_storage_key());w.set_vertical_radius(2);
        w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
        wait_chunks(w,*entry,{*entry,*entry-up,gate,gate+up,lever,supplies,treasure,
                lo+V{D::min_x,D::ground_y,D::min_z},lo+V{D::max_x,D::ground_y,D::max_z}});
    };
    {
        Chunk_Manager w(1,false);setup(w);
        ck(tile(w,*entry)==B::Air&&get_block_props(tile(w,*entry-up)).is_solid&&
           tile(w,gate)==D::metal_door&&tile(w,gate+up)==D::metal_door&&meta(w,gate)==D::door_lower&&
           meta(w,gate+up)==D::door_upper&&tile(w,lever)==B::Lever&&meta(w,lever)==D::lever_floor&&
           tile(w,supplies)==B::Chest&&tile(w,treasure)==B::Chest,"true natural entry, paired gate/orientation, lever, and two chests in resident world");
        for(int x=D::baffle_min_x;x<=D::baffle_max_x;++x)
            for(int y=2;y<=4;++y)
                ck(get_block_props(tile(w,lo+V{x,y,D::baffle_z})).is_solid,"solid interior splash wall");
        ck(tile(w,lo+V{D::baffle_min_x-1,2,D::baffle_z})==B::Air &&
           tile(w,lo+V{D::baffle_max_x+1,2,D::baffle_z})==B::Air,"two side approaches still open");
        Logic_Manager logic;
        const auto access=make_chunk_world(w);
        logic.discover_slice(access,lever,7,lever.y-2,lever.y+4);
        walk_check(w,lo,logic,access);
        auto* prize_owner=entity(w,treasure);auto* supply_owner=entity(w,supplies);
        ck(prize_owner&&supply_owner&&prize_owner!=supply_owner&&!vacant(*prize_owner)&&!vacant(*supply_owner),
           "natural unopened site resolves both distinct persistent containers");
        const auto distinct=[](const Block_Entity& owner){
            std::vector<B> types;
            for(const auto& stack:owner.slots)if(!stack.is_empty())types.push_back(stack.type);
            std::sort(types.begin(),types.end());
            return std::pair(types.size(),std::adjacent_find(types.begin(),types.end())==types.end());
        };
        const int gold=count(*prize_owner,B::Gold_Ingot),bread=count(*supply_owner,B::Bread);
        const auto [n_prize,unique_prize]=distinct(*prize_owner);
        const auto [n_supply,unique_supply]=distinct(*supply_owner);
        ck(n_prize==5&&unique_prize&&gold>=2&&gold<=4&&n_supply==4&&bread>=2&&bread<=7,
           "exact distinct treasure chosen without replacement and guaranteed gold/bread");
        Inventory bag;bag.set_mode(Game_Mode::Survival);
        Container_Session session;session.open(*prize_owner);
        unsigned looted=0;
        for(size_t i=0;i<prize_owner->slots.size();++i){
            if(prize_owner->slots[i].is_empty())continue;
            looted+=unsigned(prize_owner->slots[i].count);
            session.quick_move(i,bag);
        }
        unsigned inventory_sum=0;
        for(size_t i=0;i<36;++i)inventory_sum+=unsigned(bag.get_panel_slot(i).count);
        ck(looted&&inventory_sum==looted&&vacant(*prize_owner)&&!vacant(*supply_owner)&&session.close(bag),
           "normal shift transfer moves loot exactly once without affecting supplies");
        ck(w.save_all(),"durable world save after natural looting");
        std::cout<<"PASS two distinct real loot tables, "<<looted<<" treasure items moved through ordinary container owner\n";
    }
    {
        Chunk_Manager w(1,false);setup(w);
        auto* prize_owner=entity(w,treasure);auto* supply_owner=entity(w,supplies);
        ck(prize_owner&&vacant(*prize_owner)&&supply_owner&&!vacant(*supply_owner)&&door_open(w,gate),
           "actual save/reopen preserves empty treasure, separate supply, and copper open metadata");
        std::cout<<"PASS reopened looted chest does not respawn loot; gate/supply unchanged\n";
    }
}
int main(int argc,char** argv)try{
    ck(argc>=2,"--find radius max-hits | --site seed cx cz new-save [previous-v9 previous-v8]");
    auto& atlases=Atlas_Registry::get_instance();
    ck(atlases.load_all("assets/atlases",false)>0,"production atlases");
    const std::string mode(argv[1]);
    if(mode=="--find"){
        ck(argc<=4,"--find [radius max-hits]");scan(argc>=3?std::stoi(argv[2]):8,argc>=4?std::stoi(argv[3]):4);
    }else if(mode=="--preserve"){
        ck(argc==7,"--preserve seed origin-x origin-y origin-z previous-v9");
        const V lo{std::stoi(argv[3]),std::stoi(argv[4]),std::stoi(argv[5])};
        const uint32_t seed=uint32_t(std::stoul(argv[2]));
        const auto off=streams(*make_gen(seed,false),lo),on=streams(*make_gen(seed,true),lo);
        const bool nonempty=std::any_of(off.begin(),off.end(),[](const auto& pair){return !pair.second.empty();});
        ck(nonempty&&off==on,"existing natural landmark must be nonempty and unchanged even when enabling cisterns");
        match_old(off,fs::absolute(argv[6]));
        std::cout<<"PASS nonempty prior-release landmark stream byte-identical in new release, opted in or out\n";
    }else{
        ck(mode=="--site"&&(argc==6||argc==8),"--site seed region-x region-z NEW-path [old-v9 old-v8]");
        const auto path=fs::absolute(argv[5]);
        const fs::path ref9=argc==8?fs::absolute(argv[6]):fs::path{};
        const fs::path ref8=argc==8?fs::absolute(argv[7]):fs::path{};
        ck(fs::create_directories(path),"refuse existing world path");
        fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
        verify(uint32_t(std::stoul(argv[2])),std::stoi(argv[3]),std::stoi(argv[4]),path,ref9,ref8);
    }
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
