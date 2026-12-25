#include "mobs/village/Village_Age.h"
#include "mobs/Entity_Cramming.h"
#include "entities/effects/Suffocation.h"
#include "entities/effects/Critical_Hit.h"
#include "physics/Soul_Sand_Surface.h"
#include "entities/items/Snowball_Contact.h"
#include "physics/Surface_Drag.h"
#include "world/transport/Boat_Growth.h"
#include "world/enchanting/Anvil_Impact.h"
#include "rendering/Beacon_Arrow_Outline.h"
#include "world/enchanting/Melee_Specialty.h"
#include "entities/effects/Environment_Damage.h"
#include "mobs/Effect_Perception.h"
#include "mobs/Effect_Particles.h"
#include "core/game/Tick.h"
#include "mobs/village/Village_System.h"
#include "mobs/village/Village_Offer_Value.h"
#include "mobs/village/Village_Trade_Reward.h"
#include "mobs/village/Village_Food.h"
#include "mobs/village/Village_Door.h"
#include "mobs/village/Village_Bed.h"
#include "entities/effects/Lingering_Potion_Cloud.h"
#include "mobs/village/Golem_Assembly.h"
#include "mobs/village/Snow_Guardian_Mask.h"
#include "mobs/village/Snow_Guardian_Climate.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Mob_Voxel_Vision.h"
#include "utils/text/Localization.h"
#include "utils/logging/Logger.h"
#include "world/decoration/Snow_Guardian_Trail_World.h"
#include "entities/hostile/Hostile_Extras.h"
#include "utils/configs/Config_Mobs.h"
#include "mobs/village/Village_Farming.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "entities/player/Inventory.h"
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <random>
#include <sstream>
#include <unordered_set>

namespace {
    using Village::Cell;
    constexpr float k_scan_radius=40.0f;
    constexpr float k_claim_radius=45.0f;
    constexpr float k_active_radius=100.0f;
    std::mt19937& random_engine() {static std::mt19937 engine{0xB177A6Eu};return engine;}
    float random_float(float a,float b) {return std::uniform_real_distribution<float>(a,b)(random_engine());}
    float horizontal_distance(const glm::vec3& a,const glm::vec3& b) {
        return glm::length(glm::vec2(a.x-b.x,a.z-b.z));
    }
    bool loaded(const Chunk_Manager& world,Cell p) {
        const glm::ivec3 c=world.get_chunk_coords_for_world(p.x,p.y,p.z);
        return world.is_chunk_loaded(c.x,c.y,c.z);
    }
    Village::Cell_Data describe(const Chunk_Manager& world,Cell cell) {
        Village::Cell_Data data;
        data.loaded=loaded(world,cell);
        if (!data.loaded) return data;
        const Block_Types b=world.get_block_world(cell.x,cell.y,cell.z);
        const Block_Properties& props=get_block_props(b);
        data.solid=props.is_solid;
        data.door=Village_Door::wooden(b)&&Village_Door::pair_at(world,{cell.x,cell.y,cell.z}).has_value();
        data.bed=props.shape==Block_Shape::Bed;
        data.torch=b==Block_Types::Torch;
        data.hazard=b==Block_Types::Lava||b==Block_Types::Fire||b==Block_Types::Cactus;
        return data;
    }
    // Positive proof: unloaded data is NOT a roof. Search only nearby
    // resident cells and use the existing navigation dimensions for fit.
    bool storm_roof(const Chunk_Manager& world,glm::vec3 feet,float height){
        const auto head=glm::ivec3(glm::floor(feet+glm::vec3(0,height,0)));
        for(int y=head.y;y<=head.y+12&&y<=Config::world_max_y;++y){
            if(!loaded(world,{head.x,y,head.z}))return false;
            if(get_block_props(world.get_block_world(head.x,y,head.z)).is_solid)return true;
        }
        return false;
    }
    const auto& storm_offsets(){
        static const auto offsets=[]{
            std::array<glm::ivec2,25*25> a{};size_t i=0;
            for(int z=-12;z<=12;++z)for(int x=-12;x<=12;++x)a[i++]={x,z};
            std::sort(a.begin(),a.end(),[](auto x,auto y){
                const int dx=x.x*x.x+x.y*x.y,dy=y.x*y.x+y.y*y.y;
                return dx!=dy?dx<dy:x.x!=y.x?x.x<y.x:x.y<y.y;
            });return a;
        }();return offsets;
    }
    glm::vec3 neighbor_of(const glm::vec3& pos,float radius) {
        const float angle=random_float(0.0f,6.2831853f);
        return pos+glm::vec3(std::cos(angle)*radius,0.0f,std::sin(angle)*radius);
    }
    std::string model_path(Village::Profession p) {
        switch(p) {
            case Village::Profession::Farmer:return "assets/mobs/villager_farmer.glb";
            case Village::Profession::Archer:return "assets/mobs/villager_archer.glb";
            case Village::Profession::Librarian:return "assets/mobs/villager_librarian.glb";
            case Village::Profession::Hunter:return "assets/mobs/villager_hunter.glb";
            case Village::Profession::Cook:return "assets/mobs/villager_cook.glb";
            case Village::Profession::Smith:return "assets/mobs/villager_smith.glb";
            case Village::Profession::Surveyor:return "assets/mobs/villager_surveyor.glb";
            case Village::Profession::Cleric:return "assets/mobs/villager_cleric.glb";
            default:return "assets/mobs/villager_unemployed.glb";
        }
    }
    bool near(const glm::vec3& a,const glm::vec3& b,float distance) {
        return horizontal_distance(a,b)<distance && std::abs(a.y-b.y)<12.0f;
    }
    bool curse_visible(const Chunk_Manager& chunks,glm::vec3 a,glm::vec3 b){
        return Mob_Vision::clear({a.x,a.y,a.z},{b.x,b.y,b.z},[&](int x,int y,int z){
            if(!loaded(chunks,{x,y,z}))return true;
            const auto p=chunks.get_block_world(x,y,z);
            if(get_block_props(p).shape==Block_Shape::Door&&(chunks.get_block_meta_world(x,y,z)&4u)!=0)return false;
            return get_block_props(p).is_solid;
        });
    }
    std::optional<float> village_snow(const Chunk_Manager& world,int x,int y,int z){
        const auto b=Environment_Damage::resident_block(world,x,y,z);
        if(!b)return {};
        return *b==Snow_Layers::block?Snow_Layers::collision_height(world.get_block_meta_world(x,y,z)):
               (*b==Block_Types::Soul_Sand||Shallow_Contact::low_soil(*b))?-1.f:0.f;
    }
    glm::vec3 village_ground_pose(const Chunk_Manager& world,glm::vec3 p,float width,
                                 std::optional<glm::vec3> from={}){
        const auto snow=Shallow_Contact::snow_walk_pose(from.value_or(p),p,width*.5f,
            [&](int x,int y,int z){return village_snow(world,x,y,z);});
        return Soul_Sand_Surface::ground_pose(snow,width*.5f,[&](int x,int y,int z)->std::optional<Soul_Sand_Surface::Cell>{
            const auto b=Environment_Damage::resident_block(world,x,y,z);
            return b?std::optional{Soul_Sand_Surface::classify(*b)}:std::nullopt;
        });
    }
    // The village owner uses ground-navigation collision/support rules for
    // external pull as well. Bounded steps never teleport an actor through a
    // closed door, unloaded terrain, or an unsupported ledge.
    void apply_fishing_pull(Mob& mob,glm::vec3& impulse,float dt,float width,float height,
                            Chunk_Manager& world,Mob_Nav::System& nav){
        if(glm::dot(impulse,impulse)<=.0025f){impulse={};return;}
        auto move=impulse*std::min(dt,.1f);const float length=glm::length(move);
        if(length>.5f)move*=.5f/length;
        const int steps=std::max(1,int(std::ceil(glm::length(move)/.125f)));
        const auto part=move/float(steps);
        auto position=mob.get_position();
        const auto fits=[&](glm::vec3 p){return nav.passable(world,p,width,height,Mob_Nav::Travel::Ground,true);};
        for(int i=0;i<steps;++i){
            const auto posed=village_ground_pose(world,position+part,width,position);
            if(fits(posed))position=posed;
            else for(int axis:{0,2})if(std::abs(part[axis])>1e-6f){
                glm::vec3 offset(0.f);offset[axis]=part[axis];
                const auto next=village_ground_pose(world,position+offset,width,position);
                if(fits(next))position=next;
                else impulse[axis]=0.f;
            }
        }
        mob.set_position(position);impulse*=std::exp(-6.f*dt);
    }
    std::string seated_path(std::string path){
        const auto suffix=path.rfind(".glb");
        if(suffix!=std::string::npos)path.insert(suffix,"_seated");
        return path;
    }
    // Visual failure does not introduce a second resident or roll back a cure.
    void update_curse_model(Village_System::Resident& r) noexcept{
        // Derived from the live curse owner; not contingent on a successful mesh swap.
        r.effects.set_timed_immunity(r.cursed(),r.cursed());
        try {
            const auto path=r.cursed()?std::string("assets/mobs/villager_duskbound.glb"):model_path(r.profession);
            if(r.aboard()){
                Mob foot,seated;
                if(foot.load(path)&&seated.load(seated_path(path))){
                    r.boat_foot_model=foot.model_asset();r.mob.use_model_asset(seated.model_asset());
                }else LOG_WARN("Could not load seated villager state model");
            }else if(!r.mob.load(path))LOG_WARN("Could not load villager state model");
            r.mob.set_scale(r.adult()?1.f:.55f);
        }catch(...){}
    }
    // The room entrance must still be a real unpowered wooden pair.
    // Both metadata writes are admitted and committed together.
    void open_door(Chunk_Manager& world,Cell pos) {
        Village_Door::set_open(world,{pos.x,pos.y,pos.z},true);
    }
    void close_door(Chunk_Manager& world,Cell pos) {
        Village_Door::set_open(world,{pos.x,pos.y,pos.z},false);
    }
}

void Village_System::clear() {
    m_open_trader=0;m_trade_selection=-1;m_trade_scroll=0;m_aim_id=0;m_aim_golem=false;
    m_golems.clear();m_pending_guardian_deaths.clear();m_residents.clear();m_homes.clear();m_snow_rescues.clear();m_next_id=1;
    m_scan_timer=1.0f;m_breed_timer=12.0f;m_spawn_timer=0.0f;m_golem_timer=2.0f;m_food_probe=0;m_gossip_probe=0;m_food_share_timer=1.f;
    m_last_scan={100000,0,100000};m_trade_clock=0;m_play_count=0;m_play_probe=0.f;
}

void Village_System::discover_snow_resident(const glm::vec3& player,Chunk_Manager& world) {
    using namespace Snow_Refuge_Residents;
    if(m_residents.size()>=256||m_next_id==std::numeric_limits<uint64_t>::max())return;
    const auto* generator=world.world_generator();
    if(!generator||!std::isfinite(player.x)||!std::isfinite(player.y)||!std::isfinite(player.z)||
       std::abs(player.x)>world_limit||std::abs(player.z)>world_limit||
       player.y<Config::world_min_y||player.y>Config::world_max_y)return;
    const auto center=glm::ivec3(glm::floor(player));
    for(const auto& p:generator->nearby_snow_refuge_residents(center.x,center.y,center.z,radius)){
        const Key key{p.x,p.y,p.z};
        if(!m_snow_rescues.available(key))continue;
        const Cell at{p.x,p.y,p.z};
        const auto pos=feet(at);
        const auto delta=pos-player;
        const float distance2=glm::dot(delta,delta);
        if(distance2>radius*radius||distance2<1.44f)continue;
        const Cell below{p.x,p.y-1,p.z},head{p.x,p.y+1,p.z};
        if(!loaded(world,below)||!loaded(world,at)||!loaded(world,head))continue;
        if(world.get_block_world(at.x,at.y,at.z)!=Block_Types::Air||
           world.get_block_world(head.x,head.y,head.z)!=Block_Types::Air)continue;
        if(world.get_block_world(below.x,below.y,below.z)!=Block_Types::Sun_Stone)continue;
        const bool occupied=std::any_of(m_residents.begin(),m_residents.end(),[&](const auto& r){
            const auto d=r->mob.get_position()-pos;
            return r->alive()&&glm::dot(d,d)<1.f;
        });
        if(occupied)continue;

        // Prepare the standard cursed actor first. Only commit the permanent
        // claim when an actor can be published without any further allocation.
        auto resident=std::make_unique<Resident>();
        resident->id=m_next_id;
        resident->mob.set_position(pos);resident->mob.set_anthropomorphic(true);
        if(!resident->mob.load("assets/mobs/villager_duskbound.glb"))continue;
        if(!Villager_Curse::turn(resident->curse))continue;
        resident->health=14.f;resident->goal=pos;
        m_residents.reserve(m_residents.size()+1);
        if(!m_snow_rescues.remember(key))continue;
        m_residents.push_back(std::move(resident));
        ++m_next_id;
        break; // One rare rescue can be admitted in a discovery tick.
    }
}

bool Village_System::spawn_egg_resident(glm::vec3 p,const Chunk_Manager& world){
    if(m_residents.size()>=256||m_next_id==std::numeric_limits<uint64_t>::max()||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||
       std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<=Config::world_min_y||p.y+2>Config::world_max_y)return false;
    const auto floor=glm::ivec3(glm::floor(p-glm::vec3(0,.05f,0)));
    if(!loaded(world,{floor.x,floor.y,floor.z})||!get_block_props(world.get_block_world(floor.x,floor.y,floor.z)).is_solid)return false;
    const auto lo=glm::ivec3(glm::floor(p-glm::vec3(.55f,0,.55f)));
    const auto hi=glm::ivec3(glm::floor(p+glm::vec3(.55f,1.9f,.55f)));
    for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
        if(!loaded(world,{x,y,z}))return false;
        const auto& b=get_block_props(world.get_block_world(x,y,z));
        if(b.is_solid||b.state==Block_State::Liquid)return false;
    }
    for(const auto& r:m_residents)if(r->alive()){
        const auto d=r->mob.get_position()-p;
        if(std::abs(d.y)<1.9f&&std::abs(d.x)<.8f&&std::abs(d.z)<.8f)return false;
    }
    try {return spawn_villager(p,Village::Profession::Unemployed,true)!=nullptr;}
    catch(const std::bad_alloc&){return false;}
}

Village_System::Resident* Village_System::spawn_villager(const glm::vec3& pos,Village::Profession p,bool adult) {
    auto v=std::make_unique<Resident>();
    v->id=m_next_id;v->stock.key=initial_trade_key(v->id);v->profession=p;v->age=adult?600.0f:0.0f;
    v->mob.set_position(pos);v->mob.set_anthropomorphic(true);
    v->mob.load(model_path(p));
    if (!adult) v->mob.set_scale(0.55f);
    v->goal=pos;
    Resident* raw=v.get();m_residents.push_back(std::move(v));++m_next_id;return raw;
}
Village_System::Golem* Village_System::spawn_golem(const glm::vec3& pos,bool snow,bool unmasked) {
    auto g=std::make_unique<Golem>();
    g->snow=g->player_built=snow;g->unmasked=snow&&unmasked;g->health=g->max_health();
    g->mob.set_position(pos);
    if(!g->mob.load(snow?(g->unmasked?"assets/mobs/snow_guardian_unmasked.glb":"assets/mobs/snow_guardian.glb"):"assets/mobs/iron_golem.glb")){
        // A missing optional cosmetic may not erase an already saved actor
        // or restore the ability to obtain its mask again.
        if(!g->unmasked||!g->mob.load("assets/mobs/snow_guardian.glb"))return nullptr;
    }
    if(g->mob.has_animation("Idle"))g->mob.play_animation("Idle");
    g->id=m_next_id++;
    g->home=pos;g->goal=pos;
    Golem* raw=g.get();m_golems.push_back(std::move(g));return raw;
}

size_t Village_System::natural_golem_count() const {
    return std::count_if(m_golems.begin(),m_golems.end(),[](const auto& g){return !g->player_built;});
}

bool Village_System::assemble_golem(glm::vec3 pos,bool snow,const std::function<bool()>& consume_blocks){
    if(!consume_blocks||m_next_id==std::numeric_limits<uint64_t>::max())return false;
    for(const auto& g:m_golems)if(g->health>0&&near(g->mob.get_position(),pos,2.f))return false;
    for(const auto& r:m_residents)if(r->alive()&&near(r->mob.get_position(),pos,1.7f))return false;
    auto guardian=std::make_unique<Golem>();
    guardian->id=m_next_id;
    guardian->player_built=true;guardian->snow=snow;guardian->health=guardian->max_health();
    guardian->home=guardian->goal=pos;
    guardian->mob.set_position(pos);
    if(!guardian->mob.load(snow?"assets/mobs/snow_guardian.glb":"assets/mobs/iron_golem.glb"))return false;
    if(guardian->mob.has_animation("Idle"))guardian->mob.play_animation("Idle");
    if(m_golems.size()==m_golems.capacity())
        m_golems.reserve(m_golems.size()+1+m_golems.size()/2);
    if(!consume_blocks())return false;
    // Construction already removed the input cells; adoption and ID advance cannot allocate.
    m_golems.push_back(std::move(guardian));++m_next_id;
    return true;
}

void Village_System::discover_homes(const glm::vec3& player,Chunk_Manager& world) {
    // A limited player-centered scan (no world-wide block queries or chunk generation).
    const int cx=static_cast<int>(std::floor(player.x));
    const int cy=static_cast<int>(std::floor(player.y));
    const int cz=static_cast<int>(std::floor(player.z));
    const auto read=[&](Cell p){return describe(world,p);};
    std::vector<Village::Home> found;
    for (int y=std::max(1,cy-7);y<=cy+7;++y)
      for (int z=cz-40;z<=cz+40;++z)
        for (int x=cx-40;x<=cx+40;++x) {
            Cell bed{x,y,z};
            if (!loaded(world,bed) || get_block_props(world.get_block_world(x,y,z)).shape!=Block_Shape::Bed) continue;
            const auto pair=Village_Bed::probe(world,{x,y,z});
            if(pair.status!=Village_Bed::Status::Valid||pair.foot!=glm::ivec3(x,y,z))continue;
            if (auto home=Village::find_home(bed,read)) found.push_back(*home);
        }
    // Merge; keep known homes until their chunks are available again. Revalidate
    // loaded old houses, so breaking a wall or door revokes the bed claim.
    for (auto it=m_homes.begin();it!=m_homes.end();) {
        if(loaded(world,it->bed)&&near(feet(it->bed),player,50.0f)){
            const auto pair=Village_Bed::probe(world,{it->bed.x,it->bed.y,it->bed.z});
            if(pair.status==Village_Bed::Status::Unknown){++it;continue;}
            if(pair.status!=Village_Bed::Status::Valid||pair.foot!=glm::ivec3(it->bed.x,it->bed.y,it->bed.z)){
                it=m_homes.erase(it);continue;
            }
            const auto current=Village::find_home(it->bed,read);
            if(!current){it=m_homes.erase(it);continue;}
            *it=*current; // a replaced entrance must not leave a stale route
        }
        ++it;
    }
    for (const Village::Home& home:found) {
        const bool exists=std::any_of(m_homes.begin(),m_homes.end(),[&](const auto& old){return old.bed==home.bed;});
        if (!exists) m_homes.push_back(home);
    }
    // Limit memory for long explorations; retained citizens are persisted separately.
    if (m_homes.size()>1024) m_homes.erase(m_homes.begin(),m_homes.begin()+static_cast<long>(m_homes.size()-1024));
}

const Village_System::Resident* Village_System::boat_resident(uint64_t id)const noexcept{
    if(!id)return nullptr;
    const Resident* match=nullptr;
    for(const auto& r:m_residents)if(r->id==id&&r->alive()){
        if(match)return nullptr; // fail closed on a malformed duplicate legacy identity
        match=r.get();
    }
    return match;
}
float Village_System::boat_resident_scale(uint64_t id)const{
    const auto* r=boat_resident(id);return r?r->mob.get_scale():0.f;
}
uint64_t Village_System::boat_candidate(glm::vec3 center,glm::vec3 seat,const Chunk_Manager& world)const{
    const Resident* best=nullptr;float limit=1.02f*1.02f;
    for(const auto& candidate:m_residents){
        const auto& r=*candidate;
        if(!r.alive()||r.cursed()||r.aboard())continue;
        const auto p=r.mob.get_position(),d=p-center;
        if(std::abs(d.y)>.85f)continue;
        const float d2=d.x*d.x+d.z*d.z;
        if(d2>limit||(best&&d2==limit&&r.id>best->id))continue;
        if(!curse_visible(world,p+glm::vec3(0,.9f,0),seat+glm::vec3(0,.7f,0)))continue;
        best=&r;limit=d2;
    }
    return best?best->id:0;
}
bool Village_System::seat_resident(uint64_t id,glm::vec3 seat,float heading){
    auto* r=const_cast<Resident*>(boat_resident(id));
    if(!r)return false;
    if(!r->aboard()){
        // Both records have to agree on proximity, including after a reload.
        // A stale boat ID never teleports a different resident across the world.
        if(glm::distance(r->mob.get_position(),seat)>1.8f)return false;
        try{
            Mob seated;
            const auto path=r->cursed()?std::string("assets/mobs/villager_duskbound.glb"):model_path(r->profession);
            if(!seated.load(seated_path(path)))return false;
            auto foot=r->mob.model_asset();if(!foot)return false;
            r->boat_foot_model=std::move(foot);r->mob.use_model_asset(seated.model_asset());
            r->navigation.reset();r->fishing_impulse={};
            if(m_open_trader==id)close_trade();
        }catch(const std::bad_alloc&){return false;}
    }
    r->mob.set_position(seat);r->mob.set_yaw_degrees(-glm::degrees(heading)+(r->cursed()?180.f:0.f));
    return true;
}
bool Village_System::release_boat_resident(uint64_t id,glm::vec3 position){
    auto* r=const_cast<Resident*>(boat_resident(id));
    if(!r||!r->aboard())return false;
    r->mob.use_model_asset(r->boat_foot_model);r->boat_foot_model.reset();
    r->mob.set_position(position);r->navigation.reset();r->goal=position;r->wander_timer=.5f;r->fishing_impulse={};
    return true;
}

void Village_System::assign_homes_and_jobs(const glm::vec3& player,Chunk_Manager& world) {
    std::unordered_set<Cell,Village::Cell_Hash> claimed_beds;
    std::unordered_set<Cell,Village::Cell_Hash> claimed_jobs;
    // Normalize a legacy claim at the head to one physical bed identity.
    // A missing section is not evidence of a broken bed.
    for(auto& r:m_residents)if(r->alive()&&r->has_home){
        const auto pair=Village_Bed::probe(world,{r->home.x,r->home.y,r->home.z});
        if(pair.status==Village_Bed::Status::Valid)r->home={pair.foot.x,pair.foot.y,pair.foot.z};
        else if(pair.status==Village_Bed::Status::Invalid)r->has_home=false;
    }
    // Keep a living transformed resident's real claim, without giving it new work.
    for(const auto& r:m_residents)if(r->alive()&&(r->cursed()||r->aboard())){
        if(r->has_home&&!claimed_beds.insert(r->home).second)r->has_home=false;
        if(r->has_job)claimed_jobs.insert(r->job_site);
    }
    for (auto& r:m_residents) {
        if(r->cursed()||r->aboard())continue;
        r->has_home=false;
        if (r->health<=0) continue;
        const auto it=std::find_if(m_homes.begin(),m_homes.end(),[&](const Village::Home& h){return h.bed==r->home;});
        if (it!=m_homes.end() && claimed_beds.insert(r->home).second) r->has_home=true;
    }
    for (auto& r:m_residents) {
        if (!r->alive() || r->cursed() || r->aboard() || r->has_home) continue;
        const Village::Home* best=nullptr;float distance=k_claim_radius;
        for (const auto& h:m_homes) {
            if (claimed_beds.count(h.bed)) continue;
            const float d=horizontal_distance(r->mob.get_position(),feet(h.inside));
            if (d<distance) {distance=d;best=&h;}
        }
        if (best) {r->home=best->bed;r->has_home=true;claimed_beds.insert(best->bed);}
    }
    // Professions require a unique claimable workstation within walking distance.
    // Scan locally once per discovery cycle (not per mob/tick).
    struct Job { Cell pos;Village::Profession p; };
    std::vector<Job> jobs;
    const int cx=static_cast<int>(std::floor(player.x)),cy=static_cast<int>(std::floor(player.y)),cz=static_cast<int>(std::floor(player.z));
    for (int y=std::max(1,cy-7);y<=cy+7;++y)
      for (int z=cz-40;z<=cz+40;++z)
        for (int x=cx-40;x<=cx+40;++x) {
            Cell at{x,y,z};if (!loaded(world,at)) continue;
            Village::Profession p=Village::job_for_block(static_cast<uint16_t>(world.get_block_world(x,y,z)));
            if (p!=Village::Profession::Unemployed) jobs.push_back({at,p});
        }
    // A completed exchange locks the career. A traded resident may attach
    // to another workstation of the same profession, but never become a
    // different profession. The untraded resident can reroll on a real job loss.
    const auto set_profession = [this](Resident& r, Village::Profession p,bool new_job) {
        if(r.stock.locked_profession())return;
        if(r.profession!=p||new_job){
            if(m_open_trader==r.id)close_trade();
            r.stock.reroll();
        }
        if(r.profession!=p){
            r.profession=p;
            r.mob.load(model_path(p));
            r.mob.set_scale(r.adult()?1.0f:0.55f);
        }
    };
    for(auto& r:m_residents){
        if(!r->alive()||r->cursed()||r->aboard()||!r->adult()||!near(r->mob.get_position(),player,55.f))continue;
        const bool locked=r->stock.locked_profession();
        const auto acceptable=[&](const Job& job){return !locked||job.p==r->profession;};
        const bool had_job=r->has_job;
        const Cell old_job=r->job_site;
        // No conclusion about a workstation in an unknown section.
        if(had_job&&!loaded(world,old_job)){claimed_jobs.insert(old_job);continue;}
        r->has_job=false;
        for(const Job& job:jobs){
            if(job.pos==old_job&&acceptable(job)&&claimed_jobs.insert(job.pos).second){
                r->has_job=true;set_profession(*r,job.p,false);break;
            }
        }
        if(r->has_job)continue;
        const Job* best=nullptr;float distance=35.f;
        for(const Job& job:jobs){
            if(!acceptable(job)||claimed_jobs.count(job.pos))continue;
            float d=horizontal_distance(r->mob.get_position(),feet(job.pos));
            if(d<distance){distance=d;best=&job;}
        }
        if(best){
            r->has_job=true;r->job_site=best->pos;
            set_profession(*r,best->p,had_job||r->profession==best->p);
            claimed_jobs.insert(best->pos);
        }else if(!locked)set_profession(*r,Village::Profession::Unemployed,false);
    }
}

void Village_System::walk(Mob& mob,Mob_Nav::Agent& agent,float dt,const glm::vec3& target,
                          float speed,float width,float height,Chunk_Manager& world,Mob_Nav::System& nav) {
    const glm::vec3 pos=mob.get_position();
    if (horizontal_distance(pos,target)<0.30f && std::abs(pos.y-target.y)<1.5f) return;
    const auto logical=[&](glm::vec3 p){
        if(auto y=Shallow_Contact::snow_logical_base(p,[&](int x,int by,int z){return village_snow(world,x,by,z);}))p.y=*y;
        return p;
    };
    Mob_Nav::Steering steer=agent.steer(nav,world,dt,logical(pos),logical(target),width,height,Mob_Nav::Travel::Ground,2);
    glm::vec3 direction=steer.direction;
    if (glm::dot(direction,direction)<0.01f) return;
    glm::vec3 next=pos+glm::vec3(direction.x,0.0f,direction.z)*std::min(dt,0.10f)*speed*Surface_Drag::ground(world,pos,true);
    // Step up one block if A* marked a jump. Do not teleport through the ceiling.
    const auto raw=next;
    next=village_ground_pose(world,next,width,pos);
    bool jumped=false;
    if(steer.jump){
        const auto up=village_ground_pose(world,raw+glm::vec3(0,1,0),width,pos);
        if(nav.passable(world,up,width,height,Mob_Nav::Travel::Ground,true)){next=up;jumped=true;}
    }
    if(!jumped&&!nav.passable(world,next,width,height,Mob_Nav::Travel::Ground,true)) {
        // Step down across minor ledges, otherwise stop and let the agent replan.
        const auto down=village_ground_pose(world,raw-glm::vec3(0,1,0),width,pos);
        if(nav.passable(world,down,width,height,Mob_Nav::Travel::Ground,true))next=down;
        else return;
    }
    // Diagonal movement is checked by nav.passable at the destination; the
    // single sub-step prevents tunnelling through thin blocks.
    mob.set_position(next);
    mob.set_yaw_degrees(glm::degrees(std::atan2(direction.x,direction.z)));
}

void Village_System::share_food(const glm::vec3& player,const Chunk_Manager& world){
    const auto eligible=[&](const Resident& r){
        return r.alive()&&r.adult()&&!r.cursed()&&!r.aboard()&&r.panic_timer<=0.f&&near(r.mob.get_position(),player,55.f);
    };
    for(auto& donor:m_residents){
        if(donor->food_points!=Village_Food::capacity||!eligible(*donor))continue;
        const auto p=donor->mob.get_position();Resident* recipient=nullptr;float nearest=6.f*6.f;
        for(auto& other:m_residents){
            if(other.get()==donor.get()||other->food_points>=Village_Food::ready||!eligible(*other))continue;
            const auto q=other->mob.get_position(),d=q-p;const float distance=glm::dot(d,d);
            if(distance>=nearest||std::abs(d.y)>2.f||
               !curse_visible(world,p+glm::vec3(0,1.f,0),q+glm::vec3(0,1.f,0)))continue;
            nearest=distance;recipient=other.get();
        }
        if(recipient)if(const auto points=Village_Food::share(donor->food_points,recipient->food_points)){
            if(std::getenv("OPTICRAFT_CMDFILE"))try{
                LOG_INFO("[Village food] Shared "+std::to_string(points)+" "+std::to_string(donor->id)+" -> "+std::to_string(recipient->id));
            }catch(...){}
            return; // one visible exchange per bounded social update
        }
    }
}

void Village_System::share_reputation(const glm::vec3& player,const Chunk_Manager& world){
    if(m_residents.size()<2)return;
    const auto eligible=[&](const Resident& r){
        return r.alive()&&r.adult()&&!r.cursed()&&!r.aboard()&&r.panic_timer<=0.f&&
               r.reputation.can_share(m_trade_clock)&&near(r.mob.get_position(),player,55.f);
    };
    const unsigned budget=std::min<unsigned>(4,m_residents.size());
    for(unsigned n=0;n<budget;++n){
        auto& receiver=*m_residents[m_gossip_probe++%m_residents.size()];
        if(!eligible(receiver))continue;
        Resident* donor=nullptr;
        const auto pos=receiver.mob.get_position();float best=4.f*4.f;
        for(auto& candidate:m_residents){
            if(candidate.get()==&receiver||!eligible(*candidate)||!candidate->reputation.nonempty())continue;
            const auto d=candidate->mob.get_position()-pos;const float distance=glm::dot(d,d);
            if(distance>=best||!curse_visible(world,pos+glm::vec3(0,1.f,0),candidate->mob.get_position()+glm::vec3(0,1.f,0)))continue;
            donor=candidate.get();best=distance;
        }
        if(!donor)continue;
        auto rng=Village::trade_mix(receiver.id^donor->id^uint64_t(m_trade_clock*20));
        receiver.reputation.transfer_from(donor->reputation,m_trade_clock,[&](unsigned limit){rng=Village::trade_mix(rng);return unsigned(rng%limit);});
        donor->reputation.last_share=m_trade_clock;
        break; // bounded by the existing two-second social update
    }
}

void Village_System::consider_birth(const glm::vec3& player,Chunk_Manager& world) {
    if (m_residents.size()>=256) return;
    // Houses provide bed capacity. No vacant bed -> no breeding.
    for (const auto& house:m_homes) {
        if (!near(feet(house.bed),player,35.0f)) continue;
        bool occupied=false;
        for (const auto& r:m_residents) if (r->alive() && r->has_home && r->home==house.bed) {occupied=true;break;}
        if (occupied) continue;
        Resident* parent_a=nullptr,*parent_b=nullptr;
        for (auto& r:m_residents) {
            if (!r->alive() || r->cursed() || r->aboard() || !r->adult() || r->breeding_cooldown>0 ||
                !near(r->mob.get_position(),feet(house.inside),28.0f) ||
                !Village_Food::willing(r->food_points)) continue;
            if(!parent_a)parent_a=r.get();
            else {parent_b=r.get();break;}
        }
        if(!parent_a||!parent_b)continue;
        Resident* child=spawn_villager(feet(house.inside),Village::Profession::Unemployed,false);
        child->home=house.bed;child->has_home=true;
        Village_Food::spend(parent_a->food_points);Village_Food::spend(parent_b->food_points);
        parent_a->breeding_cooldown=300.0f;parent_b->breeding_cooldown=300.0f;
        if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Village food] Birth");}catch(...){}
        break; // budget: at most one birth per scan period
    }
}

void Village_System::maintain_golems(const glm::vec3& player,Chunk_Manager& world) {
    if (natural_golem_count()>=96) return;
    // Cluster connected homes; villagers count per cluster. No duplication from
    // neighboring houses in the same village. Unloaded houses keep their anchors.
    std::vector<char> visited(m_homes.size(),false);
    for (size_t i=0;i<m_homes.size();++i) {
        if (visited[i] || !near(feet(m_homes[i].bed),player,65.0f)) continue;
        std::vector<size_t> cluster{i};visited[i]=true;
        for (size_t k=0;k<cluster.size();++k)
            for (size_t j=0;j<m_homes.size();++j) {
                if (visited[j]) continue;
                if (near(feet(m_homes[j].bed),feet(m_homes[cluster[k]].bed),48.0f)) {
                    visited[j]=true;cluster.push_back(j);
                }
            }
        glm::vec3 center(0.0f);
        for (size_t h:cluster) center+=feet(m_homes[h].inside);
        center/=static_cast<float>(cluster.size());
        int villagers=0,golems=0;
        for (const auto& r:m_residents) if(r->alive() && near(r->mob.get_position(),center,70.0f))++villagers;
        for (const auto& g:m_golems) if(!g->player_built && g->health>0 && near(g->home,center,70.0f))++golems;
        if (golems>=Village::golem_limit(villagers)) continue;
        const Village::Home& at=m_homes[cluster.front()];
        const glm::vec3 entrance=feet(at.door);
        bool placed=false;
        for (int dz=-6;dz<=6 && !placed;dz+=2)
            for (int dx=-6;dx<=6 && !placed;dx+=2) {
                if (dx==0 && dz==0) continue;
                glm::vec3 candidate=entrance+glm::vec3(static_cast<float>(dx),0.0f,static_cast<float>(dz));
                if (loaded(world,{static_cast<int>(std::floor(candidate.x)),static_cast<int>(std::floor(candidate.y)),static_cast<int>(std::floor(candidate.z))}) &&
                    get_block_props(world.get_block_world(static_cast<int>(std::floor(candidate.x)),
                        static_cast<int>(std::floor(candidate.y))-1,static_cast<int>(std::floor(candidate.z)))).is_solid) {
                    bool clear=true;
                    for(int dy=0;dy<3;++dy) {
                        const int bx=static_cast<int>(std::floor(candidate.x));
                        const int by=static_cast<int>(std::floor(candidate.y))+dy;
                        const int bz=static_cast<int>(std::floor(candidate.z));
                        if(get_block_props(world.get_block_world(bx,by,bz)).is_solid)clear=false;
                    }
                    if(clear) {if(auto* g=spawn_golem(candidate)){g->home=center;placed=true;}}
                }
            }
        break; // at most one golem added per maintenance pass
    }
}

void Village_System::update_child_play(float dt,bool disabled,glm::vec3 player,Chunk_Manager& world,const std::vector<glm::vec3>& enemies){
    namespace Play=Village_Play;
    const bool trace=std::getenv("OPTICRAFT_CMDFILE")!=nullptr;
    const auto find=[&](uint64_t id)->Resident*{
        for(auto& r:m_residents)if(r->id==id)return r.get();
        return nullptr;
    };
    const auto eligible=[&](const Resident* r){
        if(disabled||!r||!r->alive()||r->adult()||r->cursed()||r->aboard()||r->panic_timer>0.f)return false;
        const auto p=r->mob.get_position();
        if(Play::dist2(player,p)>40.f*40.f||std::abs(player.y-p.y)>12.f||
           !loaded(world,{int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z))}))return false;
        for(const auto& danger:enemies)if(near(p,danger,6.f))return false;
        return true;
    };
    for(size_t i=0;i<m_play_count;){
        auto& pair=m_play_pairs[i];auto* a=find(pair.ids[0]);auto* b=find(pair.ids[1]);
        const auto previous=pair.chaser;
        if(!eligible(a)||!eligible(b)||!pair.step(dt,a->mob.get_position(),b->mob.get_position())){
            for(auto* actor:{a,b})if(actor){actor->navigation.reset();actor->wander_timer=0.f;}
            if(trace)LOG_INFO("[Village play] End "+std::to_string(pair.ids[0])+","+std::to_string(pair.ids[1]));
            pair=m_play_pairs[--m_play_count];m_play_probe=std::max(m_play_probe,3.f);continue;
        }
        if(trace&&previous!=pair.chaser)LOG_INFO("[Village play] Tagged id="+std::to_string(pair.ids[previous]));
        ++i;
    }
    m_play_probe=std::max(0.f,m_play_probe-dt);
    if(disabled||m_play_probe>0.f||m_play_count>=m_play_pairs.size())return;
    m_play_probe=5.f;
    const auto busy=[&](uint64_t id){for(size_t i=0;i<m_play_count;++i)if(m_play_pairs[i].contains(id))return true;return false;};
    // Select occasional nearby children only, with one owner per actor.
    for(auto& first:m_residents){
        if(m_play_count>=m_play_pairs.size())break;
        if(!eligible(first.get())||busy(first->id))continue;
        Resident* mate=nullptr;float best=Play::start_range*Play::start_range;
        const auto a=first->mob.get_position();
        for(auto& second:m_residents){
            if(second.get()==first.get()||!eligible(second.get())||busy(second->id))continue;
            const auto b=second->mob.get_position();const float d=Play::dist2(a,b);
            if(d>=best||d<.2f||std::abs(a.y-b.y)>1.f||!curse_visible(world,a+glm::vec3(0,.7f,0),b+glm::vec3(0,.7f,0)))continue;
            mate=second.get();best=d;
        }
        if(mate){
            m_play_pairs[m_play_count++]=Play::begin(first->id,mate->id,a,mate->mob.get_position());
            first->navigation.reset();mate->navigation.reset();
            if(trace)LOG_INFO("[Village play] Pair ids="+std::to_string(first->id)+","+std::to_string(mate->id));
        }
    }
}
void Village_System::update_residents(float dt,bool night,Chunk_Manager& world,Mob_Nav::System& nav,glm::vec3 player,bool player_targetable,
                                      const std::vector<glm::vec3>& enemies,Crop_Manager* crops,Tick_Result& result) {
    for (auto& r:m_residents) {
        if (!r->alive()) continue;
        const auto before=r->mob.get_position();
        if(!loaded(world,{int(std::floor(before.x)),int(std::floor(before.y)),int(std::floor(before.z))})){
            r->fishing_impulse={};continue;
        }
        if(!r->aboard()){
            const auto p=r->mob.get_position(),posed=village_ground_pose(world,p,.58f*r->mob.get_scale());
            if(posed.y!=p.y&&nav.passable(world,posed,.58f*r->mob.get_scale(),1.88f*r->mob.get_scale(),Mob_Nav::Travel::Ground,true))r->mob.set_position(posed);
        }
        if(!r->aboard()&&glm::dot(r->fishing_impulse,r->fishing_impulse)>.0025f){
            const auto preliminary=r->mob.get_position();
            if(!loaded(world,{int(std::floor(preliminary.x)),int(std::floor(preliminary.y)),int(std::floor(preliminary.z))}))r->fishing_impulse={};
            else apply_fishing_pull(r->mob,r->fishing_impulse,dt,.58f*r->mob.get_scale(),1.88f*r->mob.get_scale(),world,nav);
        }else r->fishing_impulse={};
        const glm::vec3 pos=r->mob.get_position();
        r->age=Village_Age::advance(r->age,dt);r->breeding_cooldown=std::max(0.0f,r->breeding_cooldown-dt);
        r->damage_cooldown=std::max(0.0f,r->damage_cooldown-dt);
        r->panic_timer=std::max(0.0f,r->panic_timer-dt);
        if(r->age>=180.f&&r->mob.get_scale()<.99f){
            if(!Boat_Growth::model_can_expand(r->mob,.58f,r->aboard()?1.62f:1.88f,1.f,world))
                r->age=179.99f;
            else{
                r->mob.set_scale(1.f);
                if(std::getenv("OPTICRAFT_CMDFILE")){
                    LOG_INFO("[Village age] Matured id="+std::to_string(r->id));
                    if(r->aboard())LOG_INFO("[Boat] Resident matured id="+std::to_string(r->id));
                }
            }
        }
        if (!loaded(world,{static_cast<int>(std::floor(pos.x)),static_cast<int>(std::floor(pos.y)),static_cast<int>(std::floor(pos.z))})) continue;
        r->reputation.step(m_trade_clock);
        r->health=std::min(20.f,r->health+float(r->effects.update(dt)));
        if(const int poison=r->effects.take_poison_ticks();poison>0&&r->health>1.f)r->health=std::max(1.f,r->health-float(poison));
        const float drown=Environment_Damage::drowning(world,r->breath,pos,(r->aboard()?1.62f:1.88f)*r->mob.get_scale(),dt,r->effects);
        if(drown>0.f){r->health=std::max(0.f,r->health-drown);r->mob.set_hurt_flash(.8f);if(!r->alive())continue;}
        if(r->cursed()){
            const bool paid=r->curse.paid;
            if(Villager_Curse::step(r->curse,dt)){
                r->health=20.f;
                r->effects.clear();
                r->damage_cooldown=4.f;
                r->wander_timer=0.f;
                r->navigation.reset();
                update_curse_model(*r);
                ++result.recovered;
                if(paid){r->reputation.cured();++result.paid_recovered;}
            }else{
                if(r->aboard()){r->mob.update(dt);continue;}
                const auto d=player-pos;
                if(r->curse.phase==Villager_Curse::Phase::Cursed&&player_targetable&&glm::dot(d,d)<13.f*13.f&&
                   curse_visible(world,pos+glm::vec3(0,1.3f*r->mob.get_scale(),0),player+glm::vec3(0,1.15f,0))){
                    const auto distance2=d.x*d.x+d.z*d.z;
                    if(distance2<=1.5f*1.5f&&std::abs(d.y)<=1.06f){
                        if(r->damage_cooldown<=0.f){
                            r->damage_cooldown=1.25f;
                            result.player_damage+=static_cast<int>(r->effects.attack_damage(r->adult()?3.f:2.f));
                            if(r->mob.has_animation("Attack"))r->mob.play_animation("Attack",false);
                        }
                    }else walk(r->mob,r->navigation,dt,player,1.65f*r->effects.speed_factor(),.58f*r->mob.get_scale(),1.88f*r->mob.get_scale(),world,nav);
                }
                r->mob.update(dt);
                continue; // no trade, work, family or door AI during the curse
            }
        }
        if(r->aboard()){
            r->mob.update(dt);continue;
        }
        for (const auto& danger:enemies)
            if (near(pos,danger,5.0f)) {r->danger=danger;r->panic_timer=5.0f;break;}
        if(!night&&!r->adult()&&r->panic_timer<=0.f){
            const Village_Play::Pair* play=nullptr;
            for(size_t i=0;i<m_play_count;++i)if(m_play_pairs[i].contains(r->id)){play=&m_play_pairs[i];break;}
            if(play){
                const auto role=play->index(r->id);
                walk(r->mob,r->navigation,dt,play->goals[role],2.25f*r->effects.speed_factor(),
                     .58f*r->mob.get_scale(),1.88f*r->mob.get_scale(),world,nav);
                r->mob.update(dt);continue;
            }
        }
        r->wander_timer-=dt;
        r->farmer_timer=std::max(0.f,r->farmer_timer-dt);
        if(r->stock.locked_profession()||r->stock.any_used()){
            const auto job=feet(r->job_site);
            const bool work=!night&&m_trade_day_time>=2000.f/24000.f&&m_trade_day_time<9000.f/24000.f&&r->panic_timer<=0.f&&r->adult()&&r->has_job&&
                glm::distance(pos,job+glm::vec3(0,.5f,0))<1.73f&&loaded(world,r->job_site)&&
                Village::job_for_block(static_cast<uint16_t>(world.get_block_world(r->job_site.x,r->job_site.y,r->job_site.z)))==r->profession&&
                r->profession!=Village::Profession::Unemployed&&
                curse_visible(world,pos+glm::vec3(0,1.f,0),job+glm::vec3(0,.5f,0));
            if(r->stock.tick(r->profession,m_trade_clock,m_trade_day,work)&&std::getenv("OPTICRAFT_CMDFILE"))
                LOG_INFO("[Village stock] Restocked id="+std::to_string(r->id));
        }
        if (crops && !night && r->panic_timer<=0.f && r->adult() && r->has_job &&
            r->profession==Village::Profession::Farmer && r->farmer_timer<=0.f &&
            near(pos,feet(r->job_site),12.f)) {
            // Только один участок за интервал: соседние фермеры не создают пик нагрузки.
            const auto plot=Village_Farming::work_once(world,*crops,
                {r->job_site.x,r->job_site.y,r->job_site.z},r->seeds);
            if(plot&&plot->planted&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Village farm] Planted "+std::to_string(unsigned(plot->kind)));
            if (plot && !plot->planted) {
                const auto p=glm::vec3(plot->position)+glm::vec3(.5f,.2f,.5f);
                const Block_Types item=plot->kind==Crop_Kind::Wheat?Block_Types::Wheat:
                    plot->kind==Crop_Kind::Carrot?Block_Types::Carrot:
                    plot->kind==Crop_Kind::Beetroot?Block_Types::Beetroot:Block_Types::Potato;
                Item_Stack harvest{item,plot->surplus};
                if(item==Block_Types::Wheat)Village_Food::take_wheat(r->food_points,r->wheat_reserve,harvest);
                else if(item==Block_Types::Carrot||item==Block_Types::Potato)r->seeds.take(harvest);
                if(plot->extra_seed!=Block_Types::Air){
                    Item_Stack seed{plot->extra_seed,1};r->seeds.take(seed);
                    if(!seed.is_empty())result.farm_drops.emplace_back(p,seed);
                }
                if(!harvest.is_empty())result.farm_drops.emplace_back(p,harvest);
            }
            r->farmer_timer=7.f+float(r->id%4);
        }
        const auto it=std::find_if(m_homes.begin(),m_homes.end(),[&](const Village::Home& h){return r->has_home && h.bed==r->home;});
        if (r->panic_timer>0) {
            glm::vec3 away=pos-r->danger;away.y=0.0f;
            if (glm::length(away)<0.01f) away={1,0,0};
            r->goal=pos+glm::normalize(away)*11.0f;
            r->wander_timer=0.6f;
        } else if (night && it!=m_homes.end()) {
            r->goal=feet(it->inside);r->wander_timer=0.3f;
            // A closed door blocks A* itself: let the resident claim/open its entrance
            // before submitting the route (other species cannot interact with doors).
            if (near(pos,feet(it->door),12.0f))open_door(world,it->door);
        } else if (r->wander_timer<=0.0f) {
            if (r->has_job && r->adult()) {
                r->goal=neighbor_of(feet(r->job_site),1.5f);
                r->wander_timer=random_float(4.0f,8.0f);
            } else if(it!=m_homes.end()) {
                r->goal=neighbor_of(feet(it->door),random_float(3.0f,9.0f));
                r->wander_timer=random_float(4.0f,8.0f);
            } else {
                r->goal=neighbor_of(pos,random_float(3.0f,7.0f));
                r->wander_timer=random_float(5.0f,9.0f);
            }
        }
        if (!night && it!=m_homes.end() && near(pos,feet(it->door),3.0f))open_door(world,it->door);
        walk(r->mob,r->navigation,dt,r->goal,(r->panic_timer>0?3.5f:1.7f)*r->effects.speed_factor(),.58f*r->mob.get_scale(),1.88f*r->mob.get_scale(),world,nav);
        r->mob.update(dt);
    }
}

int Village_System::update_golems(float dt,const glm::vec3& player,Chunk_Manager& world,Mob_Nav::System& nav,
                                  const std::vector<glm::vec3>& enemies,
                                  const std::function<bool(const glm::vec3&,float,float)>& damage_enemy,float player_visibility,
                                  Tick_Result& result,bool thunder,bool mob_griefing) {
    int player_damage=0;
    unsigned storm_budget=96; // global resident column probes per simulation tick
    const bool trace=std::getenv("OPTICRAFT_CMDFILE")!=nullptr;
    for(auto& g:m_golems) {
        if (g->health<=0)continue;
        const auto hide_flower=[&](const char* reason){
            if(!g->flower_base_model)return;
            g->mob.use_model_asset(g->flower_base_model);g->flower_base_model.reset();
            g->flower_remaining=0.f;g->flower_child=0;
            if(g->mob.has_animation("Idle"))g->mob.play_animation("Idle");
            if(trace)LOG_INFO(std::string("[Golem flower] End id=")+std::to_string(g->id)+" reason="+reason);
        };
        g->damage_cooldown=std::max(0.f,g->damage_cooldown-dt);
        const auto preliminary=g->mob.get_position();
        if(!loaded(world,{int(std::floor(preliminary.x)),int(std::floor(preliminary.y)),int(std::floor(preliminary.z))})){hide_flower("unloaded");g->fishing_impulse={};continue;}
        const auto posed=village_ground_pose(world,preliminary,g->width());
        if(posed.y!=preliminary.y&&nav.passable(world,posed,g->width(),g->height(),Mob_Nav::Travel::Ground,true))g->mob.set_position(posed);
        apply_fishing_pull(g->mob,g->fishing_impulse,dt,g->width(),g->height(),world,nav);
        const glm::vec3 pos=g->mob.get_position();
        g->health=std::min(g->max_health(),g->health+float(g->effects.update(dt)));
        if(const int poison=g->effects.take_poison_ticks();poison>0&&g->health>1.f)g->health=std::max(1.f,g->health-float(poison));
        g->attack_timer=std::max(0.0f,g->attack_timer-dt);
        if(g->snow){
            bool firing=false;
            if(g->attack_timer<=0.f){
                const auto eye=pos+glm::vec3(0,1.36f,0);
                glm::vec3 target{};
                float best=12.f*12.f;
                for(const auto& hostile:enemies){
                    const auto center=hostile+glm::vec3(0,.72f,0),d=center-eye;
                    const float range=glm::dot(d,d);
                    if(range>=best||range<.15f)continue;
                    if(!Hostile_Extras::clear_segment(eye,center,[&](glm::ivec3 p){
                        return loaded(world,{p.x,p.y,p.z})&&!get_block_props(world.get_block_world(p.x,p.y,p.z)).is_solid;
                    }))continue;
                    target=center;best=range;firing=true;
                }
                if(firing){
                    g->mob.set_yaw_degrees(glm::degrees(std::atan2(eye.x-target.x,eye.z-target.z)));
                    g->mob.play_animation("Attack",false);
                    result.snow_shots.push_back({eye,Hostile_Extras::launch_velocity(eye,target,Config::mob_gravity)});
                }
                g->attack_timer=firing?1.f:.25f;
            }
            g->wander_timer-=dt;
            if(g->wander_timer<=0.f){
                g->goal=neighbor_of(g->home,random_float(1.5f,4.f));
                g->wander_timer=random_float(4.f,8.f);
            }
            if(g->attack_timer<=.55f){
                walk(g->mob,g->navigation,dt,g->goal,1.65f*g->effects.speed_factor(),g->width(),g->height(),world,nav);
                const auto next=g->mob.get_position();
                const auto moved=next-pos;
                g->mob.play_animation(glm::dot(moved,moved)>1e-6f?"Walk":"Idle");
                if(mob_griefing)Snow_Guardian_Trail::leave(world,pos,next);
            }
            g->mob.update(dt);
            continue;
        }
        g->player_aggro_timer=std::max(0.0f,g->player_aggro_timer-dt);
        g->flower_probe=std::max(0.f,g->flower_probe-dt);
        if(thunder){
            hide_flower("thunder");
            if(!g->storm_seeking){
                g->storm_seeking=true;g->storm_sheltered=false;
                g->storm_origin=glm::ivec3(glm::floor(pos));g->storm_cursor=0;
                g->storm_retry=0;g->storm_goal.reset();g->navigation.reset();
            }
            g->storm_retry=std::max(0.f,g->storm_retry-dt);
            if(storm_roof(world,pos,g->height())){
                if(!g->storm_sheltered){
                    g->storm_sheltered=true;g->storm_goal.reset();g->navigation.reset();
                    if(trace)LOG_INFO("[Golem storm] Sheltered id="+std::to_string(g->id));
                }
                g->mob.play_animation("Idle");g->mob.update(dt);continue;
            }
            if(g->storm_sheltered){
                g->storm_sheltered=false;g->storm_cursor=0;g->storm_retry=0;
                g->storm_origin=glm::ivec3(glm::floor(pos));
                g->navigation.reset();
            }
            if(g->storm_goal){
                g->storm_timeout-=dt;
                if(g->storm_timeout<=0.f||!storm_roof(world,*g->storm_goal,g->height())||
                   !nav.passable(world,*g->storm_goal,g->width(),g->height(),Mob_Nav::Travel::Ground,true)){
                    g->storm_goal.reset();g->navigation.reset();
                }
            }
            if(!g->storm_goal&&g->storm_retry<=0.f&&storm_budget){
                const auto& offsets=storm_offsets();
                const auto anchor=glm::vec3(g->storm_origin)+glm::vec3(.5f,0,.5f);
                if(horizontal_distance(pos,anchor)>4.f||std::abs(pos.y-anchor.y)>3.f){
                    g->storm_origin=glm::ivec3(glm::floor(pos));g->storm_cursor=0;
                }
                unsigned local=0;
                while(g->storm_cursor<offsets.size()&&local<24&&storm_budget){
                    const auto d=offsets[g->storm_cursor++];++local;--storm_budget;
                    if(glm::dot(glm::vec2(d),glm::vec2(d))>144.f)continue;
                    for(int dy:{0,1,-1,2,-2}){
                        const auto candidate=village_ground_pose(world,glm::vec3(g->storm_origin+glm::ivec3(d.x,dy,d.y))+glm::vec3(.5f,0,.5f),g->width());
                        if(!storm_roof(world,candidate,g->height())||
                           !nav.passable(world,candidate,g->width(),g->height(),Mob_Nav::Travel::Ground,true))continue;
                        g->storm_goal=candidate;g->storm_timeout=8.f;
                        g->navigation.reset();
                        if(trace)LOG_INFO("[Golem storm] Seeking id="+std::to_string(g->id)+" x="+std::to_string(candidate.x)+" y="+std::to_string(candidate.y)+" z="+std::to_string(candidate.z));
                        break;
                    }
                    if(g->storm_goal)break;
                }
                if(!g->storm_goal&&g->storm_cursor==offsets.size()){
                    g->storm_cursor=0;g->storm_retry=2.f;
                }
            }
            if(g->storm_goal){
                const float speed=3.2f*g->effects.speed_factor();
                const glm::vec3 d=*g->storm_goal-pos;
                const float dist=horizontal_distance(pos,*g->storm_goal);
                // Agent's usual 0.7-block acceptance radius may stop on the
                // exposed side of the last voxel. Finish that short, level
                // leg with the same collision proof and speed, not a teleport.
                if(dist>0.01f&&dist<.75f&&std::abs(d.y)<.2f){
                    const auto direction=glm::vec3(d.x,0.f,d.z)/dist;
                    const auto next=village_ground_pose(world,pos+direction*std::min(dist,dt*speed),g->width(),pos);
                    if(nav.passable(world,next,g->width(),g->height(),Mob_Nav::Travel::Ground,true)){
                        g->mob.set_position(next);
                        g->mob.set_yaw_degrees(glm::degrees(std::atan2(direction.x,direction.z)));
                    }
                }else walk(g->mob,g->navigation,dt,*g->storm_goal,speed,
                     g->width(),g->height(),world,nav);
                const auto delta=g->mob.get_position()-pos;
                g->mob.play_animation(glm::dot(delta,delta)>1e-6f?"Walk":"Idle");
                g->mob.update(dt);continue;
            }
        }else if(g->storm_seeking){
            g->storm_seeking=false;g->storm_sheltered=false;g->storm_goal.reset();
            g->navigation.reset();g->wander_timer=0.f;
        }
        glm::vec3 target{};bool aggro=false,target_player=false;
        float best=16.0f;
        for(const auto& hostile:enemies) {
            if (!near(hostile,g->home,35.0f)) continue;
            const float d=horizontal_distance(hostile,pos);
            if(d<best){best=d;target=hostile;aggro=true;}
        }
        if(Golem_Assembly::can_target_builder(g->player_built)&&g->player_aggro_timer>0 && near(player,pos,Effect_Perception::range(18.f,player_visibility))){
            aggro=true;target_player=true;target=player;best=horizontal_distance(player,pos);
        }
        // A rare peaceful gesture never overrides defense, shelter or a
        // real hit. Sight and stable resident identity are checked while the
        // prop is visible; there is no generated item to collect.
        if(aggro||thunder||g->damage_cooldown>0.f||g->attack_timer>0.f){
            hide_flower(aggro?"threat":thunder?"thunder":"combat");
        }else{
            const auto eligible=[&](const Resident& child,float radius){
                if(!child.alive()||child.adult()||child.cursed())return false;
                const auto feet=child.mob.get_position();
                const auto delta=feet-pos;
                if(glm::dot(delta,delta)>=radius*radius)return false;
                return Hostile_Extras::clear_segment(pos+glm::vec3(0,1.55f,0),feet+glm::vec3(0,.8f,0),[&](glm::ivec3 p){
                    return loaded(world,{p.x,p.y,p.z})&&!get_block_props(world.get_block_world(p.x,p.y,p.z)).is_solid;
                });
            };
            const Resident* child=nullptr;
            if(g->flower_base_model){
                for(const auto& r:m_residents)if(r->id==g->flower_child){if(eligible(*r,4.5f))child=r.get();break;}
                g->flower_remaining=std::max(0.f,g->flower_remaining-dt);
                if(!child||g->flower_remaining<=0.f){hide_flower(child?"finished":"child-away");child=nullptr;}
            }else if(g->flower_probe<=0.f){
                g->flower_probe=4.f+float(g->id%4);
                float closest=3.5f*3.5f;
                for(const auto& r:m_residents){
                    const auto d=r->mob.get_position()-pos;const float distance=glm::dot(d,d);
                    if(distance<closest&&eligible(*r,3.5f)){closest=distance;child=r.get();}
                }
                if(child){
                    // The flower variant shares every body joint and all
                    // ordinary clips. The original asset remains owned.
                    Mob variant;
                    if(variant.load("assets/mobs/iron_golem_flower.glb")&&variant.has_animation("Offer")){
                        g->flower_base_model=g->mob.model_asset();
                        g->mob.use_model_asset(variant.model_asset());
                        g->flower_child=child->id;g->flower_remaining=4.f;
                        g->flower_probe=60.f+float(g->id%21);
                        g->navigation.reset();g->mob.play_animation("Offer",false);
                        if(trace)LOG_INFO("[Golem flower] Offered id="+std::to_string(g->id)+" child="+std::to_string(child->id));
                    }else child=nullptr;
                }
            }
            if(child&&g->flower_base_model){
                const auto direction=child->mob.get_position()-pos;
                if(direction.x*direction.x+direction.z*direction.z>.0001f)
                    g->mob.set_yaw_degrees(glm::degrees(std::atan2(direction.x,direction.z)));
                g->mob.update(dt);continue;
            }
        }
        if(aggro){
            g->goal=target;
            if(best<2.6f && g->attack_timer<=0.0f){
                if(target_player){
                    if(std::abs(player.y-pos.y)<3.5f){g->player_hostile=true;player_damage+=12;}
                } else damage_enemy(pos,3.5f,12.0f);
                g->attack_timer=1.3f;
                if(g->mob.has_animation("Attack"))g->mob.play_animation("Attack",false);
            }
        } else {
            g->wander_timer-=dt;
            if(g->wander_timer<=0) {
                g->goal=neighbor_of(g->home,random_float(3.0f,10.0f));
                g->wander_timer=random_float(5.0f,11.0f);
            }
        }
        walk(g->mob,g->navigation,dt,g->goal,(aggro?3.2f:1.3f)*g->effects.speed_factor(),1.2f,2.75f,world,nav);
        if(g->attack_timer<=.58f && g->mob.has_animation("Walk")){
            const auto moved=g->mob.get_position()-pos;
            g->mob.play_animation(glm::dot(moved,moved)>1e-6f?"Walk":"Idle");
        }
        g->mob.update(dt);
    }
    return player_damage;
}

Village_System::Tick_Result Village_System::tick(float dt,const glm::vec3& player,bool night,Chunk_Manager& world,
                          Mob_Nav::System& nav,const std::vector<glm::vec3>& enemies,
                          const std::function<bool(const glm::vec3&,float,float)>& damage_enemy,float player_visibility,
                          Crop_Manager* crops,bool player_targetable,bool thunder,bool mob_griefing) {
    if(dt<=0.0f)return {};
    dt=std::min(dt,0.10f);m_trade_clock+=dt;m_scan_timer-=dt;m_breed_timer-=dt;m_golem_timer-=dt;
    if (m_attack_cooldown > 0) --m_attack_cooldown;
    if(m_scan_timer<=0.0f && (horizontal_distance(player,m_last_scan)>6.0f || m_scan_timer<=-8.0f)) {
        std::erase_if(m_residents,[](const auto& r){return !r->alive();});
        discover_homes(player,world);
        assign_homes_and_jobs(player,world);
        m_last_scan=player;m_scan_timer=10.0f;
        // Generated villages begin with two residents, later births need two willing, fed parents.
        int near_count=0;
        for(const auto& r:m_residents) if(r->alive() && near(r->mob.get_position(),player,45.0f))++near_count;
        if(near_count<2) for(const auto& h:m_homes) {
            if(near_count>=2 || m_residents.size()>=256) break;
            if(!near(feet(h.bed),player,38.0f)) continue;
            bool occupied=false;
            for(const auto& r:m_residents)if(r->alive()&&r->has_home&&r->home==h.bed)occupied=true;
            if(occupied)continue;
            auto* v=spawn_villager(feet(h.inside),Village::Profession::Unemployed,true);
            v->home=h.bed;v->has_home=true;++near_count;
        }
        assign_homes_and_jobs(player,world);
    }
    m_food_share_timer-=dt;
    if(m_food_share_timer<=0.f){share_food(player,world);share_reputation(player,world);m_food_share_timer=2.f;}
    if(m_breed_timer<=0.0f){consider_birth(player,world);m_breed_timer=12.0f;}
    if(m_golem_timer<=0.0f){
        // Dead guardians stay owned until their reward transaction publishes.
        maintain_golems(player,world);
        m_golem_timer=5.0f;
    }
    m_spawn_timer-=dt;
    if(m_spawn_timer<=0.f){discover_snow_resident(player,world);m_spawn_timer=1.5f;}
    Tick_Result result;
    update_child_play(dt,night||thunder,player,world,enemies);
    update_residents(dt,night,world,nav,player,player_targetable,enemies,mob_griefing?crops:nullptr,result);
    const int golem_damage=update_golems(dt,player,world,nav,enemies,damage_enemy,player_visibility,result,thunder,mob_griefing);
    // Close doors once the house is occupied at night. A resident approaching its
    // entrance reopens it; daytime doors are left under player/AI control.
    if(night) for(const auto& h:m_homes) {
        bool approaching=false,home=false;
        for(const auto& r:m_residents) if(r->alive() && !r->cursed() && r->has_home && r->home==h.bed) {
            home=true;
            if(horizontal_distance(r->mob.get_position(),feet(h.inside))>0.85f) approaching=true;
        }
        if(home && !approaching)close_door(world,h.door);
    }
    result.player_damage+=golem_damage;
    return result;
}

unsigned Village_System::collect_food(const glm::vec3& player,const Chunk_Manager& world,Dropped_Item_Manager& drops){
    if(m_food_probe){--m_food_probe;return 0;}
    m_food_probe=4;
    if(std::none_of(m_residents.begin(),m_residents.end(),[&](const auto& r){
        return r->alive()&&r->adult()&&!r->cursed()&&!r->aboard()&&(r->food_points<Village_Food::capacity||(r->profession==Village::Profession::Farmer&&(Village_Food::can_take_wheat(r->food_points,r->wheat_reserve)||r->seeds.can_take_any())))&&near(r->mob.get_position(),player,55.f);
    }))return 0;
    const auto collected=drops.collect_ground_village_food(world,[&](glm::vec3 at,Item_Stack& item){
        Resident* best=nullptr;float distance=1.2f*1.2f;
        const auto point=at+glm::vec3(0,.1f,0);
        for(auto& r:m_residents){
            if(!r->alive()||!r->adult()||r->cursed()||r->aboard()||!near(r->mob.get_position(),player,55.f)||!(item.type==Block_Types::Wheat?
                r->profession==Village::Profession::Farmer&&Village_Food::can_take_wheat(r->food_points,r->wheat_reserve):
                (Village_Food::can_take(r->food_points,item.type)||(r->profession==Village::Profession::Farmer&&r->seeds.can_take(item.type)))))continue;
            const auto p=r->mob.get_position();auto d=point-p;
            if(std::abs(d.y)>1.3f)continue;
            const float d2=d.x*d.x+d.z*d.z;
            if(d2>distance||!curse_visible(world,p+glm::vec3(0,1.f,0),point))continue;
            if(d2==distance&&best&&best->id<r->id)continue;
            distance=d2;best=r.get();
        }
        if(!best)return false;
        if(item.type==Block_Types::Wheat)return Village_Food::take_wheat(best->food_points,best->wheat_reserve,item);
        const bool seeded=best->profession==Village::Profession::Farmer&&best->seeds.take(item);
        const bool fed=Village_Food::take(best->food_points,item);
        return seeded||fed;
    });
    if(collected&&std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Village food] Pickup "+std::to_string(collected));}catch(...){}
    return collected;
}
size_t Village_System::collect_guardian_rewards(Chunk_Manager& world,Dropped_Item_Manager& drops,bool mob_loot){
    const auto* generator=world.world_generator();
    if(!generator)return 0;
    size_t completed=0;
    const auto publish=[&](const Guardian_Death_Loot::Death& d){
        if(!Guardian_Death_Loot::valid(d,Config::world_min_y,Config::world_max_y))return true;
        if(!mob_loot){++completed;return true;}
        const glm::vec3 pos{d.x,d.y,d.z};
        if(!loaded(world,{int(std::floor(d.x)),int(std::floor(d.y)),int(std::floor(d.z))}))return false;
        const auto reward=Guardian_Death_Loot::roll(generator->get_seed(),d.id,d.snow);
        std::array<Item_Stack,2> stacks{};
        size_t n=0;
        if(reward.iron)stacks[n++]={Block_Types::Iron_Ingot,reward.iron};
        if(reward.flowers)stacks[n++]={Block_Types::Flower,reward.flowers};
        if(reward.snowballs)stacks[n++]={Block_Types::Snowball,reward.snowballs};
        if(n){
            std::function<void()> commit;
            if(!drops.prepare_mob_rewards(pos,std::span<const Item_Stack>(stacks.data(),n),0,commit)||!commit)return false;
            commit();
        }
        ++completed;return true;
    };
    // Publish and erase in the same simulation-owner operation. The checkpoint
    // captures either the pending death or the physical rewards, never both.
    std::erase_if(m_pending_guardian_deaths,publish);
    std::erase_if(m_golems,[&](const auto& g){
        if(g->health>0.f)return false;
        const auto p=g->mob.get_position();
        return publish({g->id,g->snow,p.x,p.y,p.z});
    });
    return completed;
}

bool Village_System::night_watch_occupied(glm::vec3 street,glm::ivec2 centre,int radius,const Chunk_Manager& world) const {
    std::optional<Cell> first;
    for(const auto& resident:m_residents){
        if(!resident->alive()||!resident->adult()||resident->cursed()||!resident->has_home)continue;
        const auto bed=resident->home;
        const auto p=feet(bed);
        const auto x=p.x-centre.x,z=p.z-centre.y;
        if(x*x+z*z>float(radius*radius)||!near(p,street,39.f)||
           !near(resident->mob.get_position(),street,43.f)||!loaded(world,bed)||
           (first&&*first==bed)||!describe(world,bed).bed)continue;
        if(std::ranges::none_of(m_homes,[&](const Village::Home& h){return h.bed==bed;}))continue;
        if(first)return true;
        first=bed;
    }
    return false;
}

void Village_System::render(const Shader& shader,const glm::mat4& view,const glm::mat4& projection,float ambient,Effect_Particles* particles, std::vector<Mob_Effect_Source>* sources) const {
    unsigned marks=0;
    const auto draw=[&](const Mob& mob,const Status_Effects& effects,float height,float radius){
        const bool invisible=effects.has(Status_Effect::Invisibility);
        if(!invisible&&particles)particles->append(effects,mob.get_position(),height,radius);
        if(sources&&((!invisible&&!effects.empty())||effects.beacon_mark_remaining()>0.f)){
            Mob_Effect_Source e{invisible?Status_Effects{}:effects,mob.get_position(),height,radius,false,
                                !invisible&&effects.ember_burning()};
            const auto p=glm::vec3(view*glm::vec4(mob.get_position(),1.f));
            if(effects.beacon_mark_remaining()>0.f&&marks<Beacon_Arrow::max_markers_per_view&&
               glm::dot(p,p)<=Beacon_Arrow::view_limit*Beacon_Arrow::view_limit)
                if((e.beacon_body=mob.capture_beacon_body(effects.beacon_mark_remaining())))++marks;
            if(!invisible||e.beacon_body)sources->push_back(std::move(e));
        }
        if(!invisible)mob.render(shader,view,projection,ambient);
    };
    for(const auto& v:m_residents)if(v->alive())draw(v->mob,v->effects,v->adult()?1.88f:1.05f,v->adult()?.42f:.26f);
    for(const auto& g:m_golems)if(g->health>0)draw(g->mob,g->effects,g->height(),g->width()*.60f);
}
float Village_System::aim(const glm::vec3& eye,const glm::vec3& direction,float reach) {
    m_aim_id=0;m_aim_golem=false;float best=-1.0f;
    for(const auto& r:m_residents) {
        if(!r->alive())continue;
        auto hit=r->mob.raycast_body_part(eye,direction,reach);
        if(hit && (best<0 || hit.distance<best)){best=hit.distance;m_aim_id=r->id;m_aim_golem=false;}
    }
    for(const auto& g:m_golems) {
        if(g->health<=0)continue;
        auto hit=g->mob.raycast_body_part(eye,direction,reach);
        if(hit && (best<0 || hit.distance<best)){best=hit.distance;m_aim_id=g->id;m_aim_golem=true;}
    }
    return best;
}
Archer_Arrow_Hit Village_System::trace_archer_arrow(glm::vec3 start,glm::vec3 direction,float reach) const{
    if(!(reach>=0.f)||!std::isfinite(reach))return {};
    Archer_Arrow_Hit best{reach,0,Archer_Target_Domain::Village};
    const auto consider=[&](const Mob& mob){
        const auto hit=mob.raycast_body_part(start,direction,best.distance);
        if(hit&&(!best.target||hit.distance<best.distance))best={hit.distance,mob.interaction_id(),Archer_Target_Domain::Village};
    };
    for(const auto& r:m_residents)if(r->alive())consider(r->mob);
    for(const auto& g:m_golems)if(g->health>0.f)consider(g->mob);
    return best.target?best:Archer_Arrow_Hit{};
}

bool Village_System::damage_archer_target(uint64_t target,float damage,glm::vec3 source){
    if(!target||!std::isfinite(damage)||damage<=0.f)return false;
    for(auto& r:m_residents)if(r->mob.assigned_interaction_id()==target){
        if(!r->alive()||r->damage_cooldown>0.f)return false;
        const float before=r->health;
        r->health=std::max(0.f,r->health-damage*r->effects.damage_factor());
        if(r->health>=before)return false;
        r->damage_cooldown=1.f;r->mob.set_hurt_flash(.8f);
        if(!r->cursed())alert_at(r->mob.get_position(),source,!r->alive());
        if(!r->alive()){
            r->navigation.reset();
            if(m_open_trader==r->id)close_trade();
            if(m_aim_id==r->id&&!m_aim_golem)m_aim_id=0;
        }
        // The attack is not a player action and never changes reputation
        // or gives a guardian a player target.
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Archer Arrow] Resident contact hp="+std::to_string(r->health));
        return true;
    }
    for(auto& g:m_golems)if(g->mob.assigned_interaction_id()==target){
        if(g->health<=0.f||g->damage_cooldown>0.f)return false;
        const float before=g->health;
        g->health=std::max(0.f,g->health-damage*g->effects.damage_factor());
        if(g->health>=before)return false;
        g->damage_cooldown=.5f;g->mob.set_hurt_flash(.8f);
        alert_at(g->mob.get_position(),source,g->health<=0.f);
        if(g->health<=0.f&&m_aim_id==g->id&&m_aim_golem)m_aim_id=0;
        // Existing guardian death owner publishes its resources once.
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Archer Arrow] Guardian contact hp="+std::to_string(g->health));
        return true;
    }
    return false;
}
const Village_System::Resident* Village_System::trader() const {
    for(const auto& r:m_residents)if(r->id==m_open_trader && r->alive() && !r->cursed() && r->adult() &&
        r->profession==m_trade_profession && r->profession!=Village::Profession::Unemployed)return r.get();
    return nullptr;
}
bool Village_System::aim_is_cursed()const{
    if(!m_aim_id||m_aim_golem)return false;
    return std::any_of(m_residents.begin(),m_residents.end(),[&](const auto& r){
        return r->id==m_aim_id&&r->alive()&&r->cursed();
    });
}

bool Village_System::use_cure_apple(Inventory& inventory,bool survival,std::string& feedback){
    if(m_aim_golem||!m_aim_id||inventory.get_selected_block()!=Block_Types::Golden_Apple)return false;
    for(auto& r:m_residents){
        if(r->id!=m_aim_id||!r->alive()||!r->cursed())continue;
        const char* message="villager.curse.needs_weakness";
        if(r->curse.phase==Villager_Curse::Phase::Curing){
            message="villager.curse.curing";
        }else if(r->effects.has(Status_Effect::Weakness)){
            const auto start=[&]{return Villager_Curse::start(r->curse,r->effects.has(Status_Effect::Weakness),survival);};
            const bool accepted=survival?inventory.use_selected_after_commit(Block_Types::Golden_Apple,start):start();
            if(accepted){
                r->navigation.reset();
                r->effects.clear();
                message="villager.curse.started";
                if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Villager Curse] Cure started");}catch(...){}
            }else message="villager.curse.needs_apple";
        }
        try{feedback=tr(message);}catch(...){}
        return true;
    }
    return false;
}

namespace {
bool remove_snow_guardian_mask(Village_System::Golem& g,Dropped_Item_Manager& drops){
    Mob replacement;
    std::function<void()> publish;
    return Snow_Guardian_Mask::remove(g.snow,g.unmasked,[&]{
        return replacement.load("assets/mobs/snow_guardian_unmasked.glb")&&
            replacement.model_asset()&&
            drops.prepare_mob_drop(g.mob.get_position(),Item_Stack{Block_Types::Carved_Pumpkin,1},publish)&&bool(publish);
    },[&]{
        g.mob.use_model_asset(replacement.model_asset());
        publish();
    });
}
}

Village_System::Dispenser_Mask_Result Village_System::shear_snow_guardian_at_dispenser(
        glm::ivec3 cell,Item_Stack& tool,Dropped_Item_Manager& drops){
    using R=Dispenser_Mask_Result;
    const int limit=effective_max_durability(tool);
    if(tool.type!=Block_Types::Shears||tool.is_empty()||limit<=0||tool.damage>=limit)return R::No_Target;
    const Piston_Entities::Box outlet{glm::vec3(cell),glm::vec3(cell)+glm::vec3(1.f)};
    for(auto& g:m_golems){
        if(g->health<=0||!g->snow||g->unmasked||
           !Piston_Entities::overlaps(outlet,Piston_Entities::feet_box(g->mob.get_position(),g->width()*.5f,g->height())))continue;
        try{
            if(!remove_snow_guardian_mask(*g,drops))return R::Retry;
            if(++tool.damage>=limit)tool={};
            return R::Applied;
        }catch(const std::bad_alloc&){return R::Retry;}
    }
    return R::No_Target;
}

bool Village_System::snowball_contact(glm::vec3 direction) noexcept{
    if(!m_aim_id)return false;
    if(m_aim_golem){
        for(const auto& g:m_golems)if(g->id==m_aim_id&&g->health>0.f)return true;
    }else{
        for(auto& r:m_residents)if(r->id==m_aim_id&&r->alive()){
            if(!r->aboard()){r->fishing_impulse=Snowball_Contact::impulse(direction);r->navigation.reset();}
            return true;
        }
    }
    return false;
}

Village_System::Iron_Repair_Result Village_System::repair_iron_golem(Inventory& inventory){
    using R=Iron_Repair_Result;
    constexpr auto iron=Block_Types::Iron_Ingot;
    if(!m_aim_golem||!m_aim_id||inventory.get_selected_block()!=iron)return R::No_Target;
    for(auto& g:m_golems){
        if(g->id!=m_aim_id||g->health<=0.f||g->snow)continue;
        const float before=g->health;
        if(!std::isfinite(before)||before>=g->max_health())return R::Handled;
        const float next=std::min(g->max_health(),before+25.f);
        if(!inventory.use_selected_after_commit(iron,[&]{
            g->health=next;return true;
        }))return R::Handled;
        // Repair is not a new actor: identity, hostility, storm intent and
        // status effects remain untouched. Creative does not debit inventory.
        if(std::getenv("OPTICRAFT_CMDFILE"))try{
            LOG_INFO("[Iron golem repair] id="+std::to_string(g->id)+" "+
                std::to_string(before)+"->"+std::to_string(next));
        }catch(...){}
        return R::Repaired;
    }
    return R::No_Target;
}

Village_System::Mask_Result Village_System::use_snow_guardian_shears(
        Inventory& inventory,bool survival,Dropped_Item_Manager& drops,std::string& feedback){
    using R=Mask_Result;
    using B=Block_Types;
    if(!m_aim_golem||!m_aim_id||inventory.get_selected_block()!=B::Shears)return R::No_Target;
    for(auto& g:m_golems){
        if(g->id!=m_aim_id||g->health<=0||!g->snow)continue;
        if(g->unmasked)return R::Handled;
        try{
            if(survival){
                const auto tool=inventory.get_selected_stack();
                const int limit=effective_max_durability(tool);
                if(tool.type!=B::Shears||tool.is_empty()||limit<=0||tool.damage>=limit)return R::Handled;
            }
            // Share asset and physical-drop admission with the dispenser owner.
            const bool removed=remove_snow_guardian_mask(*g,drops);
            if(!removed)return R::Handled;
            const bool broken=survival&&inventory.damage_selected_tool(1);
            try{
                feedback=tr("snow_guardian.unmasked");
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Snow Guardian] Mask removed");
            }catch(...){}
            return broken?R::Broke_Tool:R::Removed;
        }catch(const std::bad_alloc&){return R::Handled;}
    }
    return R::No_Target;
}

Village_System::Zombie_Contact Village_System::zombie_contact(const Chunk_Manager& chunks,glm::vec3 position,
                                                              glm::vec3 eye,float reach,float damage,int difficulty){
    const auto resident_cell=[&](glm::vec3 p){
        if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||
           std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f||p.y<Config::world_min_y||p.y>Config::world_max_y)return false;
        const auto pos=glm::ivec3(glm::floor(p));
        return loaded(chunks,{pos.x,pos.y,pos.z});
    };
    if(!std::isfinite(damage)||damage<=0.f||!std::isfinite(reach)||reach<=0.f||
       !resident_cell(position)||!resident_cell(eye))return Zombie_Contact::None;
    Resident* nearest=nullptr;
    float best=std::min(reach,1.45f);
    best*=best;
    for(auto& r:m_residents){
        if(!r->alive()||r->cursed()||r->damage_cooldown>0.f)continue;
        const auto p=r->mob.get_position(),d=p-position;
        const float distance2=d.x*d.x+d.z*d.z;
        const auto target=p+glm::vec3(0,.95f*r->mob.get_scale(),0);
        if(std::abs(d.y)>1.10f||distance2>best||!resident_cell(p)||!resident_cell(target)||
           !curse_visible(chunks,eye,target))continue;
        if(nearest&&distance2==best&&nearest->id<r->id)continue;
        best=distance2;nearest=r.get();
    }
    if(!nearest)return Zombie_Contact::None;
    auto& r=*nearest;
    r.damage_cooldown=1.f;
    r.danger=position;r.panic_timer=5.f;
    r.health-=damage*r.effects.damage_factor();
    r.mob.set_hurt_flash(.8f);
    if(r.health>0.f)return Zombie_Contact::Hit;
    // Easy kills, normal makes one coin flip, hard turns every time.
    // No reroll after a lethal attack: a failed infection is an actual death.
    if(!Villager_Curse::lethal_turn(difficulty,difficulty==1&&
        std::uniform_int_distribution<unsigned>(0,1)(random_engine())!=0)){
        r.health=0.f;r.navigation.reset();
        if(m_open_trader==r.id)close_trade();
        if(m_aim_id==r.id)m_aim_id=0;
        alert_at(r.mob.get_position(),position,true);
        return Zombie_Contact::Killed;
    }
    // Same resident, same ID, profession, claimed bed and work site.
    if(!Villager_Curse::turn(r.curse))return Zombie_Contact::Hit;
    r.health=14.f;r.effects.clear();r.navigation.reset();
    if(m_open_trader==r.id)close_trade();
    update_curse_model(r);
    return Zombie_Contact::Turned;
}

std::optional<Lightning_Attraction::Candidate> Village_System::lightning_conductor(glm::vec3 player,glm::vec3 reference,Chunk_Manager& chunks){
    using namespace Lightning_Attraction;
    std::optional<Candidate> best;
    for(size_t i=0;i<m_golems.size();++i){
        const auto& g=*m_golems[i];const auto feet=g.mob.get_position();
        if(g.snow||g.health<=0.f||!in_range(Kind::Golem,feet,player))continue;
        const auto top=feet+glm::vec3(0,g.height()-.05f,0);
        const auto cell=glm::ivec3(glm::floor(top));
        if(!Environment_Damage::resident_block(chunks,cell.x,cell.y,cell.z)||
           !chunks.precipitation_open_column(cell))continue;
        consider(best,{Kind::Golem,i,top,distance2(reference,top),4});
    }
    return best;
}
unsigned Village_System::hit_lightning_conductor(const Lightning_Attraction::Candidate& c){
    if(c.kind!=Lightning_Attraction::Kind::Golem||c.index>=m_golems.size())return 0;
    auto& g=*m_golems[c.index];
    if(g.snow||g.health<=0.f)return 0;
    const float before=g.health;
    g.health=std::max(0.f,g.health-float(Lightning_Attraction::damage_for(c.iron_pieces))*g.effects.damage_factor());
    if(g.health<before){g.mob.set_hurt_flash(.8f);alert_at(c.impact,c.impact,g.health<=0.f);return 1;}
    return 0;
}

unsigned Village_System::damage_by_anvil(glm::ivec3 cell,int damage){
    if(damage<=0)return 0;
    unsigned count=0;bool killed=false;
    for(auto& r:m_residents){
        if(!r->alive())continue;
        const auto scale=r->mob.get_scale();
        if(!Anvil_Impact::overlaps_feet(cell,r->mob.get_position(),.29f*scale,1.88f*scale))continue;
        r->health=std::max(0.f,r->health-float(damage)*r->effects.damage_factor());
        r->mob.set_hurt_flash(.8f);++count;
        if(!r->alive()){
            killed=true;if(m_open_trader==r->id)m_open_trader=0;
            if(m_aim_id==r->id)m_aim_id=0;
        }
    }
    for(auto& g:m_golems){
        if(g->health<=0.f)continue;
        const auto scale=g->mob.get_scale();
        if(!Anvil_Impact::overlaps_feet(cell,g->mob.get_position(),g->width()*.5f*scale,g->height()*scale))continue;
        g->health=std::max(0.f,g->health-float(damage)*g->effects.damage_factor());
        g->mob.set_hurt_flash(.8f);++count;killed|=g->health<=0.f;
    }
    if(count){const auto center=glm::vec3(cell)+glm::vec3(.5f);alert_at(center,center,killed);}
    return count;
}

Village_System::Lightning_Result Village_System::lightning_strike(glm::vec3 center,float radius,int damage,
        Chunk_Manager& chunks,const std::function<bool(glm::vec3)>& admit_witch){
    Lightning_Result result;
    if(!(radius>0.f)||!std::isfinite(radius)||damage<=0)return result;
    const auto exposed=[&](glm::vec3 feet,float height){
        const glm::vec3 target=feet+glm::vec3(0,height*.5f,0);
        const glm::vec3 delta=target-center;
        if(glm::dot(delta,delta)>=radius*radius)return false;
        const auto q=glm::ivec3(glm::floor(target));
        return Environment_Damage::resident_block(chunks,q.x,q.y,q.z).has_value()&&
            chunks.precipitation_open_column(q);
    };
    for(auto& resident:m_residents){
        auto& v=*resident;const auto pos=v.mob.get_position();
        if(!v.alive()||!exposed(pos,v.adult()?1.88f:1.04f))continue;
        if(!v.cursed()){
            // The new hostile must already exist before the old resident
            // is revoked. A failed allocation/fit leaves the resident alive.
            if(!admit_witch||!admit_witch(pos))continue;
            v.health=0.f;v.navigation.reset();
            if(m_open_trader==v.id)m_open_trader=0;
            if(m_aim_id==v.id)m_aim_id=0;
            ++result.transformed;
        }else{
            v.health=std::max(0.f,v.health-float(damage)*v.effects.damage_factor());
            v.mob.set_hurt_flash(.8f);++result.damaged;
            if(!v.alive()&&m_open_trader==v.id)m_open_trader=0;
        }
    }
    for(auto& guardian:m_golems){
        auto& g=*guardian;const auto pos=g.mob.get_position();
        if(g.health<=0.f||!exposed(pos,g.height()))continue;
        g.health=std::max(0.f,g.health-float(damage)*g.effects.damage_factor());
        g.mob.set_hurt_flash(.8f);++result.damaged;
    }
    if(result.transformed||result.damaged)alert_at(center,center,result.transformed!=0);
    return result;
}

namespace {
void resident_instant_hp(Village_System::Resident& resident,int delta){
    if(delta>0)resident.health=std::min(20.f,resident.health+float(delta));
    else if(delta<0){
        resident.health=std::max(0.f,resident.health+float(delta)*resident.effects.damage_factor());
        resident.mob.set_hurt_flash(.8f);
    }
}
}
bool Village_System::interact(bool right,bool left,const glm::vec3& player,const Item_Stack& held,
                              bool survival,std::string& feedback,float projectile_damage,std::optional<Potion_Info> projectile_effect,
                              const Status_Effects* attacker_effects,Ember_Arrow::Ignition ignition,bool beacon_mark,Chunk_Manager* world,bool player_credited,bool critical_hit) {
    if(m_aim_id==0)return false;
    if(right) {
        if(m_aim_golem)return false;
        for(const auto& r:m_residents) if(r->id==m_aim_id && r->alive()){
            if(r->cursed()){
                feedback=tr(r->curse.phase==Villager_Curse::Phase::Curing?"villager.curse.curing":
                    r->effects.has(Status_Effect::Weakness)?"villager.curse.needs_apple":"villager.curse.needs_weakness");
                return true;
            }
            if(!r->adult()){feedback="Villager is too young to trade";return true;}
            if(r->profession==Village::Profession::Unemployed){feedback="Villager needs a workstation";return true;}
            m_trade_profession=r->profession;m_open_trader=r->id;m_trade_selection=-1;m_trade_scroll=0;
            if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Village trade] Opened id="+std::to_string(r->id));}catch(...){}
            return true;
        }
    }
    if(left && (projectile_damage>0.f||m_attack_cooldown<=0.0f)) {
        const auto apply_tip=[&](float hp,Status_Effects& effects){
            if(hp>0&&projectile_effect)try{
                const auto& p=*projectile_effect;
                if(!p.instant())effects.apply(p.effect,p.duration,p.amplifier);
            }catch(const std::bad_alloc&){}
        };
        float damage=survival?std::max(1.0f,get_block_props(held.type).attack_damage):1000.0f;
        if(projectile_damage>0.f)damage=projectile_damage;
        else {
            m_attack_cooldown=Tick::cooldown_ticks(.55);
            if(survival&&attacker_effects)damage=attacker_effects->attack_damage(damage);
        }
        const bool critical=Critical_Hit::eligible(critical_hit,false,survival,
            projectile_damage<=0.f&&!projectile_effect&&player_credited,attacker_effects!=nullptr);
        if(damage<=0.f)return true;
        const auto mark=[&](Status_Effects& effects,float before,float after){
            if(!beacon_mark||!survival||projectile_damage<=0.f||after<=0.f||after>=before)return;
            effects.set_beacon_mark();
            if(std::getenv("OPTICRAFT_CMDFILE"))try{
                LOG_INFO("[Beacon Arrow] Marked seconds=10 before="+std::to_string(before)+
                         " after="+std::to_string(after));
            }catch(const std::bad_alloc&){}
        };
        const auto ignite=[&](Status_Effects& effects,glm::vec3 feet,float height){
            // The caller supplies ignition only for a credited arrow or an
            // ordinary, focused Survival sword action. Both living/HP gates
            // above are kept in this village owner's actual damage transaction.
            if(survival&&ignition.apply(effects,feet,height)&&std::getenv("OPTICRAFT_CMDFILE"))try{
                if(projectile_damage>0.f)LOG_INFO("[Ember Trail] Target lit");
                else LOG_INFO("[Blade Ember] Target lit pulses="+std::to_string(effects.ember_pulses_remaining()));
            }catch(...){}
        };
        if(m_aim_golem) {
            for(auto& g:m_golems)if(g->id==m_aim_id && g->health>0){
                const float before=g->health;
                g->health-=Critical_Hit::damage(damage,critical)*g->effects.damage_factor();
                apply_tip(g->health,g->effects);
                if(g->health>0.f&&g->health<before)ignite(g->effects,g->mob.get_position(),g->height());
                mark(g->effects,before,g->health);
                if(player_credited&&Golem_Assembly::can_target_builder(g->player_built)){g->player_aggro_timer=20.0f;g->player_hostile=true;}
                g->mob.set_hurt_flash(0.8f);
                return true;
            }
        } else {
            for(auto& r:m_residents)if(r->id==m_aim_id && r->alive()) {
                const auto specialty=Melee_Specialty::for_swing(Melee_Specialty::resident_family(r->cursed()),held,
                    survival&&attacker_effects&&projectile_damage<=0.f&&!projectile_effect);
                const float raw=Critical_Hit::damage(damage+specialty.extra_damage(),critical);
                const float before=r->health;
                r->health-=raw*r->effects.damage_factor();r->mob.set_hurt_flash(0.8f);
                if(specialty&&r->health<before&&std::getenv("OPTICRAFT_CMDFILE"))try{
                    LOG_INFO("[Melee Specialty] kind=dawn rank="+std::to_string(specialty.rank)+
                        " mob=resident before="+std::to_string(before)+" after="+std::to_string(r->health)+" slow=0");
                }catch(const std::bad_alloc&){}
                const bool landed=r->health<before;
                if(r->alive()&&landed&&projectile_effect&&projectile_effect->instant())
                    resident_instant_hp(*r,instant_health_delta(*projectile_effect,r->cursed()));
                else apply_tip(r->health,r->effects);
                if(r->alive()&&landed)ignite(r->effects,r->mob.get_position(),r->adult()?1.88f:1.05f);
                if(r->alive())mark(r->effects,before,r->health);
                if(!r->cursed()){
                    if(survival&&player_credited&&landed){
                        if(r->alive())r->reputation.hurt();
                        else if(world){
                            const auto dead=r->mob.get_position()+glm::vec3(0,1.f,0);
                            for(auto& witness:m_residents)if(witness.get()!=r.get()&&witness->alive()&&!witness->cursed()&&
                                near(witness->mob.get_position(),dead,16.f)&&curse_visible(*world,dead,witness->mob.get_position()+glm::vec3(0,1.f,0)))
                                witness->reputation.witnessed_death();
                        }
                    }
                    alert_at(r->mob.get_position(),player,r->health<=0);
                for(auto& g:m_golems)if(player_credited&&Golem_Assembly::can_target_builder(g->player_built)&&near(g->home,r->mob.get_position(),38.0f)){
                    g->player_hostile=true;g->player_aggro_timer=25.0f;
                }
                }
                if(r->health<=0 && m_open_trader==r->id)m_open_trader=0;
                return true;
            }
        }
    }
    return false;
}
void Village_System::alert_at(const glm::vec3& location,const glm::vec3& attacker,bool death) {
    for(auto& r:m_residents)if(r->alive() && near(r->mob.get_position(),location,death?22.0f:14.0f)){
        r->panic_timer=death?12.0f:6.0f;r->danger=attacker;
    }
}
bool Village_System::select_trade(int index)noexcept{
    if(index<0){m_trade_selection=-1;return true;}
    const auto* r=trader();
    if(!r||index>=int(Village::trade_offer_count)||!r->stock.available(unsigned(index))||
       !Village::offer_at(r->profession,unsigned(index),r->stock.key).cost)return false;
    m_trade_selection=index;
    return true;
}
void Village_System::scroll_trade(int delta,unsigned total,unsigned visible)noexcept{
    const int maximum=int(total>visible?total-visible:0);
    const int prior=std::clamp(int(m_trade_scroll),0,maximum);
    m_trade_scroll=unsigned(std::clamp(prior+std::clamp(delta,-32,32),0,maximum));
}
uint64_t Village_System::trade_token(bool include_scroll)const noexcept{
    const auto* r=trader();if(!r)return 0;
    const auto& s=r->stock;
    uint64_t token=Village::trade_mix(r->id);
    token=Village::trade_mix(token^s.key);token=Village::trade_mix(token^uint64_t(r->profession));
    token=Village::trade_mix(token^s.xp);token=Village::trade_mix(token^uint64_t(uint32_t(m_trade_selection)));token=Village::trade_mix(token^uint64_t(uint32_t(r->reputation.score())));
    for(unsigned n=0;n<Village::trade_offer_count;++n)
        token=Village::trade_mix(token^(uint64_t(uint32_t(s.demand[n]))<<8)^s.uses[n]);
    if(include_scroll)token=Village::trade_mix(token^uint64_t(m_trade_scroll));
    return token?token:1;
}
bool Village_System::trade(int index,Inventory& inventory,std::string& feedback,
                           Inventory::Exchange_Observer observer,void* context,Dropped_Item_Manager* drops,bool from_inputs,bool shift_output) {
    feedback.clear();
    // This non-const simulation owner is the sole stock writer; the panel
    // holds only an immutable view of the currently validated resident.
    const Resident* view=trader();
    if(!view || index<0 || index>=int(Village::trade_offer_count))return false;
    auto& resident=*const_cast<Resident*>(view);
    if(!resident.stock.available(unsigned(index))){
        try {feedback=tr("village.trade_locked");}catch(...){}return false;
    }
    if(!resident.stock.remaining(resident.profession,unsigned(index))){
        try {feedback=tr("village.stock_empty");}catch(...){}
        return false;
    }
    auto listed=Village::offer_value(resident.profession,unsigned(index),resident.stock.key);
    auto& offer=listed.offer;
    // A landmark map needs a real map-store allocation; generic item exchange
    // must not mint an unidentified placeholder.
    if(Village::chart_modifier(offer.modifier))return false;
    offer.cost_count=resident.stock.price(unsigned(index),offer,max_stack_for(Block_Types(offer.cost)),resident.reputation.special_price(offer.cost_count,offer.price_multiplier));
    const bool promotion=Village::merchant_level(unsigned(resident.stock.xp)+offer.merchant_xp)>resident.stock.level();
    const Block_Types cost=static_cast<Block_Types>(offer.cost),item=static_cast<Block_Types>(offer.result);
    using R = Inventory::Exchange_Result;
    const bool rewarded=drops&&inventory.get_mode()==Game_Mode::Survival;
    Village_Trade_Reward::Reward reward{rewarded?drops:nullptr,resident.mob.get_position(),random_engine()};
    reward.bonus_xp=promotion?5:0;
    // Exchange has already verified funds and capacity when this callback
    // runs. Preflight the physical orb before any money or stock changes.
    const auto prepare=rewarded?Village_Trade_Reward::Reward::prepare_callback:nullptr;
    const R result=from_inputs
        ?inventory.exchange_trade_inputs(cost,offer.cost_count,listed.output,listed.extra_cost,listed.extra_count,
            shift_output,observer,context,prepare,rewarded?&reward:nullptr)
        :inventory.exchange_resources(cost,offer.cost_count,listed.output,
            observer,context,false,prepare,rewarded?&reward:nullptr,listed.extra_cost,listed.extra_count);
    if(result==R::Success){
        // The stock mutation is noexcept and follows the synchronous
        // inventory exchange, never a rejected or previewed trade.
        (void)resident.stock.consume(resident.profession,unsigned(index));
        resident.reputation.trade();reward.commit();
        if(promotion)try{resident.effects.apply(Status_Effect::Regeneration,10.f,0);}catch(...){}
        if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Village trade] Committed slot="+std::to_string(index)+" level="+std::to_string(resident.stock.level()));}catch(...){}
    }
    // Чат — диагностический эффект, не часть фиксации обмена.
    try {
        switch (result) {
            case R::Success:
                feedback="Traded "+std::to_string(offer.cost_count)+" "+get_block_props(cost).name+
                         " for "+std::to_string(offer.result_count)+" "+get_block_props(item).name;
                break;
            case R::Insufficient: feedback="Not enough "+get_block_props(cost).name; break;
            case R::Full: feedback="Inventory is full"; break;
            case R::Rejected: case R::Invalid: break;
        }
    } catch (...) { feedback.clear(); }
    return result==R::Success;
}
template<class Visit> bool Village_System::visit_fishable(Visit&& visit){
    for(auto& r:m_residents)if(r->alive()&&!r->aboard()){
        const float scale=r->mob.get_scale(),width=.58f*scale,height=1.88f*scale;
        const auto p=r->mob.get_position();
        if(visit(r->mob,r->fishing_impulse,r->navigation,p-glm::vec3(width*.5f,0,width*.5f),p+glm::vec3(width*.5f,height,width*.5f)))return true;
    }
    for(auto& g:m_golems)if(g->health>0){
        const float radius=g->width()*.5f;const auto p=g->mob.get_position();
        if(visit(g->mob,g->fishing_impulse,g->navigation,p-glm::vec3(radius,0,radius),p+glm::vec3(radius,g->height(),radius)))return true;
    }
    return false;
}

bool Village_System::chart_trade_completed(unsigned slot)noexcept{
    const auto* view=trader();if(!view||view->profession!=Village::Profession::Surveyor)return false;
    auto& r=*const_cast<Resident*>(view);
    if(!Village::chart_modifier(Village::offer_at(r.profession,slot,r.stock.key).modifier))return false;
    const auto old=r.stock.level();
    if(!r.stock.consume(r.profession,slot))return false;
    r.reputation.trade();
    if(r.stock.level()>old)try{r.effects.apply(Status_Effect::Regeneration,10.f,0);}catch(...){}
    if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Village trade] Committed slot="+std::to_string(slot)+" level="+std::to_string(r.stock.level()));}catch(...){}
    return true;
}

std::optional<Fishing_Item_Hook::Contact> Village_System::trace_fishing_living(
        glm::vec3 start,glm::vec3 travel,float cap,Chunk_Manager& chunks){
    std::optional<Fishing_Item_Hook::Contact> best;
    if(!(cap>0.f)||cap>1.f)return {};
    visit_fishable([&](Mob& mob,auto&,auto&,glm::vec3 lo,glm::vec3 hi){
        const auto hit=Fishing_Item_Hook::entry(start,travel,lo-glm::vec3(.07f),hi+glm::vec3(.07f),best?best->time:cap);
        if(!hit||(best&&*hit>=best->time))return false;
        const auto center=(lo+hi)*.5f;
        if(curse_visible(chunks,start,center))best=Fishing_Item_Hook::Contact{mob.interaction_id(),center,*hit,true};
        return false;
    });
    return best;
}
std::optional<glm::vec3> Village_System::hooked_living_center(uint64_t id,glm::vec3 eye,float reach,Chunk_Manager& chunks){
    std::optional<glm::vec3> result;
    if(!id)return result;
    visit_fishable([&](Mob& mob,auto&,auto&,glm::vec3 lo,glm::vec3 hi){
        if(mob.assigned_interaction_id()!=id)return false;
        const auto center=(lo+hi)*.5f;
        if(glm::distance(center,eye)<=reach&&curse_visible(chunks,eye,center))result=center;
        return true;
    });
    return result;
}
bool Village_System::reel_fishing_living(uint64_t id,glm::vec3 eye,float reach,Chunk_Manager& chunks){
    if(!id)return false;bool pulled=false;
    visit_fishable([&](Mob& mob,glm::vec3& impulse,Mob_Nav::Agent& nav,glm::vec3 lo,glm::vec3 hi){
        if(mob.assigned_interaction_id()!=id)return false;
        const auto center=(lo+hi)*.5f;
        if(glm::distance(center,eye)<=reach&&curse_visible(chunks,eye,center)){
            impulse=Fishing_Item_Hook::reel_velocity(center,eye);impulse.y=0.f;
            nav.reset();pulled=true;
        }
        return true;
    });
    return pulled;
}

std::string Village_System::serialize() const {
    std::ostringstream out;
    out<<"VILLAGE_1 "<<m_next_id<<'\n';
    out<<"C "<<std::setprecision(std::numeric_limits<double>::max_digits10)<<m_trade_clock<<'\n';
    out<<std::setprecision(std::numeric_limits<float>::max_digits10);
    for(const auto& r:m_residents)if(r->alive()) {
        const glm::vec3 p=r->mob.get_position();
        out<<"R "<<r->id<<' '<<p.x<<' '<<p.y<<' '<<p.z<<' '<<static_cast<int>(r->profession)<<' '
           <<r->home.x<<' '<<r->home.y<<' '<<r->home.z<<' '<<r->has_home<<' '
           <<r->job_site.x<<' '<<r->job_site.y<<' '<<r->job_site.z<<' '<<r->has_job<<' '
           <<r->age<<' '<<r->health<<' '<<r->breeding_cooldown<<' '<<std::quoted(r->effects.serialize());
        Villager_Curse::write_suffix(out,r->curse);
        out<<'\n';
        r->stock.write(out,r->id);
        r->reputation.write(out,r->id);
        Village_Food::write(out,r->id,r->food_points);
        Village_Food::write_wheat(out,r->id,r->wheat_reserve);
        r->seeds.write(out,r->id);
    }
    for(const auto& g:m_golems)if(g->health>0){
        const glm::vec3 p=g->mob.get_position();
        out<<"G "<<g->id<<' '<<p.x<<' '<<p.y<<' '<<p.z<<' '
           <<g->home.x<<' '<<g->home.y<<' '<<g->home.z<<' '<<g->health<<' '<<std::quoted(g->effects.serialize());
        if(g->player_built)out<<' '<<Snow_Guardian_Mask::encode({g->player_built,g->snow,g->unmasked});
        out<<'\n';
    }
    for(const auto& g:m_golems)if(g->health<=0.f){
        const auto p=g->mob.get_position();const Guardian_Death_Loot::Death d{g->id,g->snow,p.x,p.y,p.z};
        if(Guardian_Death_Loot::valid(d,Config::world_min_y,Config::world_max_y))Guardian_Death_Loot::write(out,d);
    }
    for(const auto& d:m_pending_guardian_deaths)Guardian_Death_Loot::write(out,d);
    m_snow_rescues.write(out);
    return out.str();
}
void Village_System::deserialize(const std::string& data) {
    clear();std::istringstream in(data);std::string header;uint64_t next=1;
    if(!(in>>header>>next) || header!="VILLAGE_1")return;
    std::unordered_set<uint64_t> stocks_seen,food_seen,wheat_seen,seeds_seen,reputation_seen;bool clock_seen=false;
    std::string line;std::getline(in,line);
    while(std::getline(in,line)) {
        std::istringstream row(line);std::string type;if(!(row>>type))continue;
        if(type=="C"){
            double now;
            if(!clock_seen&&m_residents.empty()&&(row>>now)&&std::isfinite(now)&&now>=0&&now<=1e12){
                row>>std::ws;if(row.eof()){m_trade_clock=now;clock_seen=true;}
            }
        }else if(type=="T"){
            uint64_t owner=0;Village::Trade_Stock stock;
            if(Village::Trade_Stock::read(row,owner,stock)&&!stocks_seen.contains(owner)){
                const auto resident=std::find_if(m_residents.begin(),m_residents.end(),[&](const auto& r){return r->id==owner;});
                if(resident!=m_residents.end()&&((*resident)->profession!=Village::Profession::Unemployed||!stock.locked_profession())&&stock.valid((*resident)->profession)&&stock.last_probe<=m_trade_clock&&stock.last_restock<=m_trade_clock){
                    if(!stock.key)stock.key=initial_trade_key(owner);
                    (*resident)->stock=stock;stocks_seen.insert(owner);
                }
            }
        }else if(type=="Q"){
            uint64_t owner=0;Village::Reputation reputation;
            if(Village::Reputation::read(row,owner,reputation)&&!reputation_seen.contains(owner)&&
               reputation.last_decay<=m_trade_clock&&reputation.last_share<=m_trade_clock){
                const auto r=std::find_if(m_residents.begin(),m_residents.end(),[&](const auto& resident){return resident->id==owner;});
                if(r!=m_residents.end()){(*r)->reputation=reputation;reputation_seen.insert(owner);}
            }
        }else if(type=="F"){
            uint64_t owner=0;uint8_t points=0;
            if(Village_Food::read(row,owner,points)&&!food_seen.contains(owner)){
                const auto resident=std::find_if(m_residents.begin(),m_residents.end(),[&](const auto& r){return r->id==owner;});
                if(resident!=m_residents.end()){(*resident)->food_points=points;food_seen.insert(owner);}
            }
        }else if(type=="P"){
            uint64_t owner=0;Village_Seeds::Stock seeds;
            if(Village_Seeds::Stock::read(row,owner,seeds)&&!seeds_seen.contains(owner)){
                const auto resident=std::find_if(m_residents.begin(),m_residents.end(),[&](const auto& r){return r->id==owner;});
                if(resident!=m_residents.end()){(*resident)->seeds=seeds;seeds_seen.insert(owner);}
            }
        }else if(type=="W"){
            uint64_t owner=0;uint8_t wheat=0;
            if(Village_Food::read_wheat(row,owner,wheat)&&!wheat_seen.contains(owner)){
                const auto resident=std::find_if(m_residents.begin(),m_residents.end(),[&](const auto& r){return r->id==owner;});
                if(resident!=m_residents.end()){(*resident)->wheat_reserve=wheat;wheat_seen.insert(owner);}
            }
        }else if(type=="S"){
            m_snow_rescues.read_row(row);
        } else if(type=="D"){
            if(auto d=Guardian_Death_Loot::read(row,Config::world_min_y,Config::world_max_y)){
                if(std::none_of(m_pending_guardian_deaths.begin(),m_pending_guardian_deaths.end(),
                   [&](const auto& old){return old.id==d->id;})){
                    m_pending_guardian_deaths.push_back(*d);
                    m_next_id=std::max(m_next_id,d->id+1);
                }
            }
        } else if(type=="R"){
            uint64_t id;glm::vec3 pos;int profession,has_home,has_job;
            Cell home,job;float age,hp,cooldown;
            if(!(row>>id>>pos.x>>pos.y>>pos.z>>profession>>home.x>>home.y>>home.z>>has_home>>
                 job.x>>job.y>>job.z>>has_job>>age>>hp>>cooldown))continue;
            if(!std::isfinite(pos.x)||!std::isfinite(pos.y)||!std::isfinite(pos.z)||hp<=0 || m_residents.size()>=256)continue;
            auto* v=spawn_villager(pos,static_cast<Village::Profession>(std::clamp(profession,0,int(Village::Profession::Cleric))),age>=180.0f);
            v->id=id;v->stock.key=initial_trade_key(id);v->home=home;v->job_site=job;v->has_home=has_home!=0;v->has_job=has_job!=0;
            v->age=age;v->health=std::min(hp,20.0f);v->breeding_cooldown=std::max(0.0f,cooldown);
            row>>std::ws;
            if(!row.eof()){
                std::string snapshot;
                if(row>>std::quoted(snapshot)){
                    v->effects.deserialize(snapshot);
                    // Malformed optional data cannot erase the base resident
                    // or consume the following line of the old save format.
                    if(!Villager_Curse::read_suffix(row,v->curse))LOG_WARN("Invalid optional villager curse suffix");
                }
            }
            if(v->cursed())update_curse_model(*v);
            m_next_id=std::max(m_next_id,id+1);
        } else if(type=="G"){
            uint64_t id;glm::vec3 pos,home;float hp;
            if(!(row>>id>>pos.x>>pos.y>>pos.z>>home.x>>home.y>>home.z>>hp))continue;
            if(!id||id==std::numeric_limits<uint64_t>::max()||!std::isfinite(hp)||hp<=0)continue;
            const auto valid=[](glm::vec3 p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&
                std::abs(p.x)<=1.e7f&&std::abs(p.z)<=1.e7f&&p.y>=Config::world_min_y&&p.y<=Config::world_max_y;};
            if(!valid(pos)||!valid(home))continue;
            std::string snapshot;
            unsigned built=0;
            row>>std::ws;
            if(!row.eof()){
                if(!(row>>std::quoted(snapshot)))continue;
                row>>std::ws;
                if(!row.eof()){
                    if(!(row>>built)||!Snow_Guardian_Mask::decode(built))continue;
                    row>>std::ws;if(!row.eof())continue;
                }
            }
            const auto construction=Snow_Guardian_Mask::decode(built);
            if(!construction||(!construction->player_built&&natural_golem_count()>=96))continue;
            auto* g=spawn_golem(pos,construction->snow,construction->unmasked);if(!g)continue;
            g->id=id;g->home=home;g->health=std::min(hp,g->max_health());g->player_built=construction->player_built;
            if(!snapshot.empty())g->effects.deserialize(snapshot);
            m_next_id=std::max(m_next_id,id+1);
        } else continue;
    }
    // A conflicting live actor wins over a malformed duplicate death record.
    std::erase_if(m_pending_guardian_deaths,[&](const auto& d){
        return std::any_of(m_golems.begin(),m_golems.end(),[&](const auto& g){return g->id==d.id;})||
               std::any_of(m_residents.begin(),m_residents.end(),[&](const auto& r){return r->id==d.id;});
    });
    m_next_id=std::max(m_next_id,next);
}

void Village_System::visit_cloud_targets(const std::function<void(glm::vec3,float,Status_Effects&)>& visit){
    for(auto& r:m_residents)if(r->alive())visit(r->mob.get_position(),r->adult()?1.88f:1.04f,r->effects);
    for(auto& g:m_golems)if(g->health>0.f)visit(g->mob.get_position(),g->height(),g->effects);
}

int Village_System::apply_instant_cloud(Lingering_Potion::Cloud& cloud,
        const std::function<bool(glm::vec3,glm::vec3)>& visible){
    int count=0;
    for(auto& r:m_residents)if(r->alive()){
        count+=cloud.apply_instant(r->mob.get_position(),r->adult()?1.88f:1.04f,r->effects,false,r->cursed(),visible,
            [&](int hp){resident_instant_hp(*r,hp);})?1:0;
        if(!r->alive()&&m_open_trader==r->id)m_open_trader=0;
    }
    return count;
}

int Village_System::splash_potion(glm::vec3 center,float radius,const Potion_Info& potion,const std::function<bool(glm::vec3,glm::vec3)>& visible,int contact_damage){
    if(!(radius>0.f)||!std::isfinite(radius))return 0;
    int count=0;
    auto apply=[&](auto& m,float width,float height){
        const auto p=m.mob.get_position();if(m.health<=0||glm::distance(p,center)>radius+height+width)return;
        auto nearest=glm::clamp(center,p-glm::vec3(width*.5f,0,width*.5f),p+glm::vec3(width*.5f,height,width*.5f));
        const float d=glm::distance(nearest,center);if(d>radius||(visible&&!visible(center,nearest)))return;
        if(potion.instant()){
            if constexpr(std::is_same_v<std::remove_cvref_t<decltype(m)>,Golem>)return;
            else{
                const int hp=contact_damage>0?-contact_damage:instant_health_delta(potion,m.cursed(),1.f-d/radius);
                if(!hp)return;
                resident_instant_hp(m,hp);
                if(!m.alive()&&m_open_trader==m.id)close_trade();
            }
        }else{
            if(!m.effects.accepts_timed(potion.effect))return;
            m.effects.apply(potion.effect,potion.duration*std::clamp(1.f-d/radius,.25f,1.f),potion.amplifier);
        }
        ++count;
    };
    for(auto& r:m_residents)apply(*r,r->adult()?.58f:.32f,r->adult()?1.88f:1.04f);
    for(auto& g:m_golems)apply(*g,g->width(),g->height());return count;
}

void Village_System::append_cramming_bodies(Entity_Cramming::Snapshot& snapshot,const Chunk_Manager& world)const{
    for(const auto& r:m_residents)if(r->alive()&&!r->aboard())
        snapshot.add(r.get(),r->mob.get_position(),.29f*r->mob.get_scale(),1.88f*r->mob.get_scale(),world);
    for(const auto& g:m_golems)if(g->health>0.f)
        snapshot.add(g.get(),g->mob.get_position(),g->width()*.5f*g->mob.get_scale(),g->height()*g->mob.get_scale(),world);
}
void Village_System::damage_environment(const glm::vec3& center,Chunk_Manager& chunks,bool rainy,const Entity_Cramming::Snapshot* crowd){
    auto apply=[&](auto&& list,float width,float height){
        for(auto& m:list){
            const auto p=m->mob.get_position(),d=p-center;
            if(m->health<=0||glm::dot(d,d)>144.f*144.f)continue;
            const float scale=m->mob.get_scale();
            const int burn=Ember_Arrow::pulse(chunks,m->effects,p,height*scale,rainy);
            int n=std::max({burn,Environment_Damage::contact_body(chunks,p,width*.5f*scale,height*scale,m->effects),Environment_Damage::magma_body(chunks,p,width*.5f*scale,height*scale,m->effects)});
            if(!n)n=Environment_Damage::cactus_body(chunks,p,width*.5f*scale,height*scale);
            if(!n)n=Suffocation::mob(chunks,p,width*.5f*scale,height*scale);
            if(!n&&crowd)n=crowd->pulse(m.get());
            // Only the snow guardian uses melting. The ordinary contact pulse
            // already handles fire/lava; do not add concurrent damage twice.
            if constexpr(std::is_same_v<std::remove_cvref_t<decltype(*m)>,Golem>){
                if(m->snow&&!n)try{
                    const auto* generator=chunks.world_generator();
                    if(generator&&Snow_Guardian_Climate::allowed_dimension(generator->get_dimension_id())){
                        n=Snow_Guardian_Climate::pulse(p,height*scale,m->effects.has(Status_Effect::Fire_Resistance),
                            [&](glm::ivec3 at){return Environment_Damage::resident_block(chunks,at.x,at.y,at.z).has_value();},
                            [&]{return Snow_Guardian_Climate::hot_biome(generator->surface_biome_id(
                                    int(std::floor(p.x)),int(std::floor(p.z))));},
                            [&]{return Environment_Damage::doused(chunks,p,height*scale,rainy);});
                    }
                }catch(const std::bad_alloc&){} // incomplete inspection is not damage
            }
            if(n){
                m->health=std::max(0.f,m->health-n*m->effects.damage_factor());m->mob.set_hurt_flash(.8f);
                if(burn&&m->health<=0&&m_open_trader==m->id)m_open_trader=0;
            }
        }
    };
    apply(m_residents,.58f,1.88f);
    for(auto& g:m_golems)apply(std::span(&g,1),g->width(),g->height());
}

void Village_System::visit_pressure_bodies(const std::function<void(glm::vec3,float)>& visit) const {
    for(const auto& r:m_residents)if(r->alive()&&!r->aboard())visit(r->mob.get_position(),.29f*r->mob.get_scale());
    for(const auto& g:m_golems)if(g->health>0.f)visit(g->mob.get_position(),g->width()*.5f*g->mob.get_scale());
}

void Village_System::stage_piston_entities(Piston_Entities::Transaction& tx){
    using namespace Piston_Entities;
    auto apply=[&](auto&& list,float width,float height){for(auto& m:list){if(!tx.valid())return;if(m->health<=0)continue;
        auto* body=m.get();const float scale=body->mob.get_scale();
        if constexpr(std::is_same_v<std::remove_cvref_t<decltype(*body)>,Resident>)if(body->aboard())continue;
        tx.consider(feet_box(body->mob.get_position(),width*.5f*scale,height*scale),[body](Push p){body->mob.set_position(body->mob.get_position()+p.delta);body->navigation.reset();});
    }};
    apply(m_residents,.58f,1.88f);
    for(auto& g:m_golems)apply(std::span(&g,1),g->width(),g->height());
}
