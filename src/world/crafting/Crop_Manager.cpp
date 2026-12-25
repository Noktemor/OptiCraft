#include "world/crafting/Leaf_Decay.h"
#include "world/crafting/Vine_Growth.h"
#include "world/crafting/Mushroom_Spread.h"
#include "world/crafting/Soil_Cover.h"
#include "world/crafting/Soil_Compaction.h"
#include "world/decoration/Precipitation_Climate.h"
#include "utils/configs/Config_Farming.h"
#include "world/crafting/Crop_Manager.h"
#include "mobs/Rabbit_Crop_Raid.h"
#include "world/crafting/Cocoa_Pods.h"
#include "world/crafting/Reed_Rules.h"
#include "world/fluids/Waterlogged.h"
#include "world/crafting/Cactus_Rules.h"
#include "entities/items/Dropped_Item.h"
#include "world/crafting/Chorus_Cultivation.h"
#include "world/crafting/Sapling_Manager.h"
#include "world/chunks/Chunk_Manager.h"
#include "utils/logging/Logger.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <cstdlib>

namespace {
// Проверяем загрузку без синхронной генерации мира: полевые работы никогда не запрашивают чанки.
bool resident(const Chunk_Manager& world, glm::ivec3 p) {
    const auto c = world.get_chunk_coords_for_world(p.x, p.y, p.z);
    return world.is_chunk_loaded(c.x, c.y, c.z);
}
// Caller has already established exact residency. Ordinary dry blocks never
// require a metadata lookup; aquatic cells share the liquid medium.
bool contains_water(const Chunk_Manager& world,glm::ivec3 p,Block_Types type) {
    if(Waterlogged::medium(type)==Block_Types::Water)return true;
    const auto shape=get_block_props(type).shape;
    return Waterlogged::supports(shape)&&
        Waterlogged::any_water(type,shape,world.get_block_meta_world(p.x,p.y,p.z));
}
bool valid_position(glm::ivec3 p) {
    return std::abs(static_cast<long long>(p.x)) <= 10000000 &&
           std::abs(static_cast<long long>(p.z)) <= 10000000 &&
           p.y >= Config::world_min_y && p.y <= Config::world_max_y;
}
Chorus_Cultivation::Cell chorus_cell(const Chunk_Manager& world,glm::ivec3 p){
    namespace C=Chorus_Cultivation;using B=Block_Types;
    if(!valid_position(p))return {C::Kind::Blocked,0};
    if(!resident(world,p))return {};
    const auto b=world.get_block_world(p.x,p.y,p.z);
    if(b==B::Air)return {C::Kind::Air,0};
    if(b==B::End_Stone)return {C::Kind::Soil,0};
    if(b==B::Chorus_Plant){
        const auto m=world.get_block_meta_world(p.x,p.y,p.z);
        if(m==C::root||C::is_child(m))return {C::Kind::Cultivated,m};
    }
    return {C::Kind::Blocked,0};
}

}

Crop_Manager::Crop_Manager() : m_rng(std::random_device{}()) {}

bool Crop_Manager::is_crop_block(Block_Types type) {
    const int id = static_cast<int>(type);
    return Cocoa_Pods::pod(type) || (id >= int(Block_Types::Wheat_Crop_0) && id <= int(Block_Types::Carrot_Crop_3)) ||
           (id >= int(Block_Types::Potato_Crop_0) && id <= int(Block_Types::Potato_Crop_3)) ||
           (id >= int(Block_Types::Beetroot_Crop_0) && id <= int(Block_Types::Beetroot_Crop_3)) ||
           (id >= int(Block_Types::Pumpkin_Stem_0) && id <= int(Block_Types::Melon_Stem_3)) ||
           (id >= int(Block_Types::Nether_Wart_0) && id <= int(Block_Types::Nether_Wart_3));
}

Crop_Kind Crop_Manager::kind_of(Block_Types type) {
    const int id = static_cast<int>(type);
    if(Cocoa_Pods::pod(type))return Crop_Kind::Cocoa;
    if(type>=Block_Types::Nether_Wart_0&&type<=Block_Types::Nether_Wart_3)return Crop_Kind::Nether_Wart;
    if (id >= int(Block_Types::Pumpkin_Stem_0) && id <= int(Block_Types::Pumpkin_Stem_3)) return Crop_Kind::Pumpkin;
    if (id >= int(Block_Types::Melon_Stem_0) && id <= int(Block_Types::Melon_Stem_3)) return Crop_Kind::Melon;
    if (id >= int(Block_Types::Potato_Crop_0) && id <= int(Block_Types::Potato_Crop_3)) return Crop_Kind::Potato;
    if (id >= int(Block_Types::Beetroot_Crop_0) && id <= int(Block_Types::Beetroot_Crop_3)) return Crop_Kind::Beetroot;
    return id >= int(Block_Types::Carrot_Crop_0) && id <= int(Block_Types::Carrot_Crop_3) ? Crop_Kind::Carrot : Crop_Kind::Wheat;
}

Block_Types Crop_Manager::crop_block(Crop_Kind kind, int stage) {
    if(kind==Crop_Kind::Cocoa)return Cocoa_Pods::block(std::clamp(stage,0,2),0);
    const auto base = kind == Crop_Kind::Nether_Wart ? Block_Types::Nether_Wart_0 :
                      kind == Crop_Kind::Melon ? Block_Types::Melon_Stem_0 :
                      kind == Crop_Kind::Pumpkin ? Block_Types::Pumpkin_Stem_0 :
                      kind == Crop_Kind::Potato ? Block_Types::Potato_Crop_0 :
                      kind == Crop_Kind::Beetroot ? Block_Types::Beetroot_Crop_0 :
                      kind == Crop_Kind::Carrot ? Block_Types::Carrot_Crop_0 : Block_Types::Wheat_Crop_0;
    return static_cast<Block_Types>(static_cast<int>(base) + std::clamp(stage, 0, 3));
}

int Crop_Manager::stage_of(Block_Types type) {
    if(Cocoa_Pods::pod(type))return Cocoa_Pods::age(type);
    return is_crop_block(type) ? static_cast<int>(type) - static_cast<int>(crop_block(kind_of(type),0)) : -1;
}

bool Crop_Manager::is_mature(Block_Types b) {
    return stage_of(b)>=(Cocoa_Pods::pod(b)?2:3);
}
std::optional<Crop_Kind> Crop_Manager::seed_kind(Block_Types item) noexcept {
    switch(item){
    case Block_Types::Wheat_Seeds:return Crop_Kind::Wheat;
    case Block_Types::Carrot:return Crop_Kind::Carrot;
    case Block_Types::Potato:return Crop_Kind::Potato;
    case Block_Types::Beetroot_Seeds:return Crop_Kind::Beetroot;
    case Block_Types::Nether_Wart:return Crop_Kind::Nether_Wart;
    case Block_Types::Pumpkin_Seeds:return Crop_Kind::Pumpkin;
    case Block_Types::Melon_Seeds:return Crop_Kind::Melon;
    default:return {};
    }
}

bool Crop_Manager::is_farmland(Block_Types type) {
    return type == Block_Types::Farmland || type == Block_Types::Farmland_Wet || type == Block_Types::Wild_Farmland;
}

bool Crop_Manager::has_water_nearby(const Chunk_Manager& world, const glm::ivec3& pos) {
    constexpr int r = Config::farmland_water_radius;
    // Java-правило: квадрат 9×9, вода в том же Y либо на один блок выше (не ниже).
    // Не читаем выгруженные чанки; край поля не вызывает генерацию.
    for (int dy = 0; dy <= 1; ++dy) {
        for (int dz = -r; dz <= r; ++dz) {
            for (int dx = -r; dx <= r; ++dx) {
                const glm::ivec3 at = pos + glm::ivec3(dx,dy,dz);
                if (resident(world, at) && contains_water(world,at,world.get_block_world(at.x,at.y,at.z)))
                    return true;
            }
        }
    }
    return false;
}

void Crop_Manager::register_farmland(const glm::ivec3& pos, bool initially_wet) {
    if (!valid_position(pos)) return;
    auto [it, created] = m_soils.try_emplace(pos);
    if (created && initially_wet) it->second.moisture = 7;
    it->second.check_left = 0.f;
}

void Crop_Manager::plant(const glm::ivec3& pos, Crop_Kind kind) {
    std::uniform_real_distribution<float> dist(Config::crop_grow_seconds_min, Config::crop_grow_seconds_max);
    Crop crop;
    crop.kind = kind;
    auto [it, inserted] = m_crops.try_emplace(pos);
    try { if(kind!=Crop_Kind::Nether_Wart&&kind!=Crop_Kind::Cocoa&&kind!=Crop_Kind::Chorus)register_farmland(pos-glm::ivec3(0,1,0),false); }
    catch (...) { if (inserted) m_crops.erase(pos); throw; }
    crop.total = dist(m_rng);
    it->second = crop;
}

bool Crop_Manager::plant_world(const glm::ivec3& pos, Crop_Kind kind, Chunk_Manager& world,bool mature_replant) {
    if (kind==Crop_Kind::Cocoa || kind==Crop_Kind::Chorus || !valid_position(pos) || pos.y <= Config::world_min_y) return false;
    const auto below=pos-glm::ivec3(0,1,0);
    if (!resident(world,pos) || !resident(world,below)) return false;
    const auto soil=world.get_block_world(below.x,below.y,below.z);
    const auto old=world.get_block_world(pos.x,pos.y,pos.z);
    if(!accepts_player_soil(kind,soil))return false;
    if(mature_replant){
        if(!is_crop_block(old)||kind_of(old)!=kind||!is_mature(old))return false;
    }else if(is_crop_block(old)||Sapling_Manager::is_sapling(old)||m_crops.contains(pos)||
        (old!=Block_Types::Air&&(get_block_props(old).is_solid||get_block_props(old).state==Block_State::Liquid)))return false;
    bool crop_added=false, soil_added=false;
    try {
        const std::vector<std::pair<glm::ivec3,Block_Types>> writes{{pos,crop_block(kind,0)}};
        std::vector<glm::ivec3> changed;
        crop_added=m_crops.try_emplace(pos).second;
        if(kind!=Crop_Kind::Nether_Wart)soil_added=m_soils.try_emplace(below).second;
        Crop crop; crop.kind=kind;
        auto rng=m_rng;
        crop.total=std::uniform_real_distribution<float>(Config::crop_grow_seconds_min,Config::crop_grow_seconds_max)(rng);
        // The structure setter returns false only before committing primary data;
        // secondary failures are retained in the owner's edit journal.
        if (world.set_structure_blocks_world(writes,changed)) {
            m_crops.at(pos)=crop;
            if(kind!=Crop_Kind::Nether_Wart){
                auto& state=m_soils.at(below);
                if (soil_added && soil==Block_Types::Farmland_Wet) state.moisture=7;
                state.check_left=0.f;
            }
            m_rng=rng;
            return true;
        }
    } catch (const std::bad_alloc&) {}
    if (crop_added) m_crops.erase(pos);
    if (soil_added) m_soils.erase(below);
    return false;
}

bool Crop_Manager::plant_chorus_world(glm::ivec3 pos,Chunk_Manager& world) {
    using B=Block_Types;
    if(!valid_position(pos)||pos.y<=Config::world_min_y||pos.y>=Config::world_max_y)return false;
    const auto soil=pos-glm::ivec3(0,1,0),top=pos+glm::ivec3(0,1,0);
    if(!resident(world,soil)||!resident(world,pos)||!resident(world,top)||
       world.get_block_world(soil.x,soil.y,soil.z)!=B::End_Stone||
       world.get_block_world(pos.x,pos.y,pos.z)!=B::Air||
       world.get_block_world(top.x,top.y,top.z)!=B::Air)return false;
    bool reserved=false;
    try {
        auto [it,inserted]=m_crops.try_emplace(pos);
        if(!inserted)return false;
        reserved=true;
        if(world.set_plant_block_world(pos,B::Chorus_Plant,Chorus_Cultivation::root)){
            it->second=Crop{Crop_Kind::Chorus,0.f,Chorus_Cultivation::grow_seconds};
            return true;
        }
    } catch(const std::bad_alloc&) {}
    if(reserved)m_crops.erase(pos);
    return false;
}

bool Crop_Manager::harvest_chorus_world(glm::ivec3 top,Chunk_Manager& world) {
    namespace C=Chorus_Cultivation;using B=Block_Types;
    const auto c=chorus_cell(world,top);
    if(c.kind!=C::Kind::Cultivated||!C::is_crown(c.metadata)||
       C::support(top,[&](glm::ivec3 p){return chorus_cell(world,p);})!=C::Support::Valid)return false;
    if(!world.set_plant_block_world(top,B::Air,0))return false;
    m_chorus_nodes.erase(top);return true;
}
void Crop_Manager::notify_chorus_removed(glm::ivec3 p) {
    // Candidate coordinates remain indexed even if neighboring sections are
    // absent. Their exact resident metadata decides whether cleanup is needed.
    for(const auto offset:Chorus_Cultivation::child_offsets){
        const auto child=p+offset;
        if(valid_position(child))try{m_chorus_nodes[child]=0.f;}catch(const std::bad_alloc&){
            // Already admitted descendants retain their own periodic checks.
        }
    }
}

bool Crop_Manager::plant_cocoa_world(glm::ivec3 pos,glm::ivec3 log,Chunk_Manager& world) {
    const int side=Cocoa_Pods::direction(pos-log);
    if(side<0||!valid_position(pos)||!resident(world,pos)||!resident(world,log)||
       world.get_block_world(log.x,log.y,log.z)!=Block_Types::Jungle_Log||
       world.get_block_world(pos.x,pos.y,pos.z)!=Block_Types::Air||m_crops.contains(pos))return false;
    bool reserved=false;
    try{
        reserved=m_crops.try_emplace(pos).second;
        if(!reserved)return false;
        if(world.set_plant_block_world(pos,Cocoa_Pods::block(0,unsigned(side)),0)){
            Crop crop;crop.kind=Crop_Kind::Cocoa;
            crop.total=std::uniform_real_distribution<float>(Config::crop_grow_seconds_min,Config::crop_grow_seconds_max)(m_rng);
            m_crops.at(pos)=crop;
            return true;
        }
    }catch(const std::bad_alloc&){}
    if(reserved)m_crops.erase(pos);
    return false;
}

bool Crop_Manager::till_world(const glm::ivec3& pos, Block_Types farmland, Chunk_Manager& world, bool clear_above) {
    if (!valid_position(pos) || !resident(world,pos) ||
        (farmland!=Block_Types::Farmland && farmland!=Block_Types::Farmland_Wet)) return false;
    const auto old=world.get_block_world(pos.x,pos.y,pos.z);
    if (old!=Block_Types::Dirt && old!=Block_Types::Grass && old!=Block_Types::Air) return false;
    const auto above=pos+glm::ivec3(0,1,0);
    if (clear_above && (!valid_position(above) || !resident(world,above) || m_crops.contains(above))) return false;
    if (clear_above) {
        const auto cover=world.get_block_world(above.x,above.y,above.z);
        if (is_crop_block(cover) || Sapling_Manager::is_sapling(cover) ||
            (cover!=Block_Types::Air && (get_block_props(cover).is_solid || get_block_props(cover).state==Block_State::Liquid))) return false;
    }
    bool added=false;
    try {
        std::vector<std::pair<glm::ivec3,Block_Types>> writes{{pos,farmland}};
        if (clear_above) writes.emplace_back(above,Block_Types::Air);
        std::vector<glm::ivec3> changed;
        added=m_soils.try_emplace(pos).second;
        if (world.set_structure_blocks_world(writes,changed)) {
            auto& state=m_soils.at(pos);
            if (added && farmland==Block_Types::Farmland_Wet) state.moisture=7;
            state.check_left=0.f;
            return true;
        }
    } catch (const std::bad_alloc&) {}
    if (added) m_soils.erase(pos);
    return false;
}

void Crop_Manager::register_reed(glm::ivec3 pos){
    if(valid_position(pos))m_reeds.try_emplace(pos,0.f);
}
namespace {
template<class Read> auto stack_support(Block_Types plant,glm::ivec3 pos,Read&& read,const Chunk_Manager& world){
    if(plant==Block_Types::Cactus)return Cactus_Rules::support(pos,read,[](Block_Types b){return get_block_props(b).is_solid;});
    return Reed_Rules::support(pos,read,[&](glm::ivec3 p,Block_Types b){return contains_water(world,p,b);});
}
}
void Crop_Manager::discover_stack_plants(float dt,Chunk_Manager& world,glm::ivec3 center,float growth_scale){
    using B=Block_Types;
    if(!std::isfinite(dt)||dt<=0.f||!valid_position(center))return;
    // At most one section per quarter-second, not an arrival-side scan.
    // Cycle the 3x3x3 exact neighborhood; a large dt never causes a burst.
    m_stack_discovery_time=std::min(.5f,m_stack_discovery_time+dt*(growth_scale>0.f?growth_scale:1.f));
    if(m_stack_discovery_time<.25f)return;
    m_stack_discovery_time-=.25f;
    const unsigned i=(m_stack_discovery_cursor+13u)%27u;
    m_stack_discovery_cursor=(m_stack_discovery_cursor+1u)%27u;
    const auto c=world.get_chunk_coords_for_world(center.x,center.y,center.z)+
        glm::ivec3(int(i%3u)-1,int(i/9u)-1,int((i/3u)%3u)-1);
    const auto* chunk=world.get_chunk(c.x,c.y,c.z);
    if(!chunk)return;
    constexpr int n=Config::chunk_size,h=Config::chunk_height;
    const glm::ivec3 origin=c*glm::ivec3(n,h,n),up{0,1,0};
    // Soil succession samples a bounded handful of exact cells, never an
    // unpack or full-section scan merely because the palette contains soil.
    if(growth_scale>0.f&&world.light_stable_for_simulation()&&chunk->get_blocks().any_used_block([](Block_ID id){
        return Soil_Cover::surface(static_cast<B>(id));
    })){
        std::uniform_int_distribution<int> xz(0,n-1),y(0,h-1),delta(-1,1),down(-3,1);
        for(int attempt=0;attempt<8;++attempt){
            const auto p=origin+glm::ivec3(xz(m_rng),y(m_rng),xz(m_rng));
            const auto q=p+glm::ivec3(delta(m_rng),down(m_rng),delta(m_rng));
            if(Soil_Cover::step(world,p,q))break;
        }
    }
    const bool stacks=chunk->get_blocks().any_used_block([](Block_ID id){
        return id==Block_ID(B::Reed)||id==Block_ID(B::Cactus)||Mushroom_Growth::small(static_cast<B>(id));
    });
    // One probabilistic growth attempt per sampled vine section, no persistent
    // per-vine timers and no scan of unrelated terrain.
    // The scan rate saturates at the fixed 20 Hz tick; accelerated random
    // ticking raises admission probability without adding scans per tick.
    const float vine_chance=std::clamp(growth_scale*.025f,.125f,1.f);
    const bool grow_vine=growth_scale>0.f&&chunk->get_blocks().any_used_block([](Block_ID id){return id==Block_ID(Wall_Vine::block);})&&
        std::uniform_real_distribution<float>(0.f,1.f)(m_rng)<vine_chance;
    if(!stacks&&!grow_vine)return;
    // Capture a flat snapshot before any owner edit. Sparse palette gate
    // avoids decoding every empty, solid or unrelated section.
    std::array<Block_ID,Chunk_Block_Grid::voxel_count> flat;
    chunk->get_blocks().unpack(flat.data());
    const auto read=[&](glm::ivec3 p)->std::optional<B>{
        if(!valid_position(p)||!resident(world,p))return {};
        return world.get_block_world(p.x,p.y,p.z);
    };
    if(grow_vine){
        const size_t start=std::uniform_int_distribution<size_t>(0,flat.size()-1)(m_rng);
        const auto meta=[&](glm::ivec3 p){return world.get_block_meta_world(p.x,p.y,p.z);};
        bool spread=false;
        const unsigned direction=std::uniform_int_distribution<unsigned>(0,3)(m_rng);
        if(direction<3)for(size_t j=0;j<flat.size();++j){
            const size_t k=(start+j)%flat.size();
            if(flat[k]!=Block_ID(Wall_Vine::block))continue;
            const auto p=origin+glm::ivec3(k%n,k/(n*n),(k/n)%n);
            if(const auto plan=Vine_Growth::wall_target(p,direction,read,meta)){
                // At most one 9x3x9 density walk per selected section.
                if(Vine_Growth::sparse_neighborhood(plan->cell,read)&&
                   world.place_player_block_world(plan->cell,Wall_Vine::block,plan->facing)){
                    spread=true;
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Vine] Wall spread "+std::to_string(plan->cell.x)+","+std::to_string(plan->cell.y)+","+std::to_string(plan->cell.z));
                }
                break;
            }
        }
        if(!spread)for(size_t j=0;j<flat.size();++j){
            const size_t k=(start+j)%flat.size();
            if(flat[k]!=Block_ID(Wall_Vine::block))continue;
            const auto p=origin+glm::ivec3(k%n,k/(n*n),(k/n)%n);
            if(const auto facing=Vine_Growth::downward(p,read,meta)){
                (void)world.place_player_block_world(p-up,Wall_Vine::block,*facing);
                break;
            }
        }
    }
    if(!stacks)return;
    bool fungus_attempted=false;
    for(size_t k=0;k<flat.size();++k){
        const auto plant=static_cast<B>(flat[k]);
        if(Mushroom_Growth::small(plant)){
            if(growth_scale>0.f&&!fungus_attempted&&std::uniform_int_distribution<int>(0,31)(m_rng)==0){
                fungus_attempted=true; // at most one density walk per sampled section
                const auto p=origin+glm::ivec3(k%n,k/(n*n),(k/n)%n);
                std::uniform_int_distribution<int> horizontal(-2,2),vertical(-1,1);
                const auto q=p+glm::ivec3(horizontal(m_rng),vertical(m_rng),horizontal(m_rng));
                (void)Mushroom_Spread::spread(world,p,q);
            }
            continue;
        }
        if(plant!=B::Reed&&plant!=B::Cactus)continue;
        auto& cells=plant==B::Reed?m_reeds:m_cacti;
        const auto top=origin+glm::ivec3(k%n,k/(n*n),(k/n)%n);
        if(cells.contains(top)||read(top+up)!=B::Air||
            stack_support(plant,top+up,read,world)!=Reed_Rules::Support::Valid)continue;
        const auto height=Reed_Rules::height(top,read,plant);
        // Full-height wild columns need no growth timer. Dry decorative reed
        // from older terrain must not be adopted as a failing cultivated crop.
        if(!height||*height>=Reed_Rules::natural_height)continue;
        bool valid=true;
        for(int j=0;j<*height;++j)
            valid&=stack_support(plant,top-up*j,read,world)==Reed_Rules::Support::Valid;
        if(!valid)continue;
        try{
            // Root-first; an allocation failure leaves only valid cells
            // registered, and the next visit can complete the column.
            for(int j=*height-1;j>=0;--j)cells.try_emplace(top-up*j,0.f);
        }catch(const std::bad_alloc&){}
    }
}
bool Crop_Manager::plant_reed_world(glm::ivec3 pos,Chunk_Manager& world){return plant_stack_world(pos,world,Block_Types::Reed,m_reeds);}
bool Crop_Manager::plant_cactus_world(glm::ivec3 pos,Chunk_Manager& world){return plant_stack_world(pos,world,Block_Types::Cactus,m_cacti);}
void Crop_Manager::register_cactus(glm::ivec3 pos){if(valid_position(pos))m_cacti.try_emplace(pos,0.f);}
void Crop_Manager::update_reeds(float dt,Chunk_Manager& world,Dropped_Item_Manager& drops,std::vector<glm::ivec3>& changed,float growth_scale){update_stack(dt,world,drops,changed,Block_Types::Reed,m_reeds,growth_scale);}
void Crop_Manager::update_cacti(float dt,Chunk_Manager& world,Dropped_Item_Manager& drops,std::vector<glm::ivec3>& changed,float growth_scale){update_stack(dt,world,drops,changed,Block_Types::Cactus,m_cacti,growth_scale);}
void Crop_Manager::tick_stack_plants(float dt,Chunk_Manager& world,Dropped_Item_Manager& drops,std::vector<glm::ivec3>& changed,float growth_scale){
    if(!std::isfinite(dt)||dt<=0.f)return;
    if(m_reeds.size()==0&&m_cacti.size()==0){m_stack_sim_time=0.;return;}
    // Growth is measured in simulated seconds, not calls. Avoid repeating
    // the complete resident index and support walk every 60Hz physics tick.
    m_stack_sim_time+=double(dt);
    if(m_stack_sim_time+1e-7<.1)return;
    const float elapsed=float(m_stack_sim_time);
    m_stack_sim_time=0.;
    update_reeds(elapsed,world,drops,changed,growth_scale);
    update_cacti(elapsed,world,drops,changed,growth_scale);
}
void Crop_Manager::enqueue_leaf(glm::ivec3 p,Chunk_Manager& world){
    if(!valid_position(p))return;
    if(resident(world,p)){
        if(!Leaf_Decay::leaf(world.get_block_world(p.x,p.y,p.z))||
           (world.get_block_meta_world(p.x,p.y,p.z)&Leaf_Decay::persistent_bit))return;
    }
    // A potentially relevant cell across a streaming boundary is retained
    // and resolved only when exact terrain becomes available.
    m_leaf_checks.try_emplace(p,0);
}
void Crop_Manager::notify_tree_removed(glm::ivec3 pos,Chunk_Manager& world,bool definite){
    if(!valid_position(pos))return;
    if(definite){
        m_leaf_scans[pos]={0,static_cast<uint16_t>(Leaf_Decay::count_for(Leaf_Decay::radius))};
        return;
    }
    // Some compound voxel edits carry no old type in the journal. A
    // nearby natural leaf is enough to queue a local check, without scanning
    // unrelated blocks. Decay itself propagates across its six neighbors.
    bool nearby=false;
    for(const auto delta:Leaf_Decay::neighbors){
        const auto q=pos+delta;
        if(valid_position(q)&&resident(world,q)&&Leaf_Decay::leaf(world.get_block_world(q.x,q.y,q.z))&&
           !(world.get_block_meta_world(q.x,q.y,q.z)&Leaf_Decay::persistent_bit)){nearby=true;break;}
    }
    if(nearby){
        // A compound removal adjacent to foliage may have been a log too.
        // Automatic decay already owns the candidate and queues its neighbors;
        // do not start a full scan for every naturally falling leaf.
        if(!m_leaf_checks.contains(pos))m_leaf_scans[pos]={0,static_cast<uint16_t>(Leaf_Decay::count_for(Leaf_Decay::radius))};
        for(const auto delta:Leaf_Decay::neighbors)enqueue_leaf(pos+delta,world);
    }
}
void Crop_Manager::tick_leaf_decay(float dt,Chunk_Manager& world,Dropped_Item_Manager& drops,std::vector<glm::ivec3>& changed){
    namespace D=Leaf_Decay;
    if(!std::isfinite(dt)||dt<=0.f)return;
    if(!leaf_pending()){m_leaf_elapsed=0.f;return;}
    m_leaf_elapsed=std::min(.5f,m_leaf_elapsed+dt);
    if(m_leaf_elapsed<.25f)return;
    m_leaf_elapsed-=.25f;
    const auto read=[&](glm::ivec3 p)->std::optional<Block_Types>{
        if(!valid_position(p))return Block_Types::Air;
        if(!resident(world,p))return {};
        return world.get_block_world(p.x,p.y,p.z);
    };
    try{
        // Each job scans a fixed Manhattan ball around a former log or leaf.
        // Progress survives the save and chunk unload; round-robin jobs avoid a
        // giant synchronous walk even when many logs are removed in one edit.
        m_leaf_scans.resident_positions(world,m_active_positions);
        const auto n=m_active_positions.size();unsigned visits=0;
        const auto scan_start=n?m_leaf_scan_cursor%n:0;
        for(size_t i=0;i<n&&visits<D::scan_budget;++i){
            const auto origin=m_active_positions[(scan_start+i)%n];
            auto it=m_leaf_scans.find(origin);if(it==m_leaf_scans.end())continue;
            auto& scan=it->second;
            const auto fair=std::max<unsigned>(32,D::scan_budget/static_cast<unsigned>(n));
            const auto batch=std::min<unsigned>(fair,D::scan_budget-visits);
            unsigned done=0;
            while(scan.cursor<scan.stop&&done<batch){
                const auto p=origin+D::offsets[scan.cursor];
                const auto type=read(p);
                if(!type)m_leaf_checks.try_emplace(p,0);
                else if(D::leaf(*type)&&!(world.get_block_meta_world(p.x,p.y,p.z)&D::persistent_bit)){
                    scan.stop=std::max(scan.stop,static_cast<uint16_t>(D::count_for(D::reach(*type))));
                    m_leaf_checks.try_emplace(p,0);
                }
                ++scan.cursor;++done;++visits;
            }
            if(scan.cursor==scan.stop)m_leaf_scans.erase(origin);
            m_leaf_scan_cursor=(scan_start+i+1)%n;
        }
        m_leaf_checks.resident_positions(world,m_active_positions);
        const auto count=m_active_positions.size();
        const auto start=count?m_leaf_check_cursor%count:0;
        const auto checks=std::min<size_t>(count,D::check_budget);
        for(size_t i=0;i<checks;++i){
            const auto p=m_active_positions[(start+i)%count];
            const auto type=read(p);
            if(!type)continue;
            if(!D::leaf(*type)||(world.get_block_meta_world(p.x,p.y,p.z)&D::persistent_bit)){
                m_leaf_checks.erase(p);continue;
            }
            const auto support=D::support(p,read,D::reach(*type));
            if(support==D::Support::Unknown)continue;
            if(support==D::Support::Attached){m_leaf_checks.erase(p);continue;}
            std::function<void()> publish;
            // Natural decay uses the same ordinary tree loot with no tool bonus.
            if(!drops.prepare_player_drops(p,*type,false,0,{},publish))continue;
            if(changed.size()==changed.capacity())changed.reserve(changed.size()+1+changed.size()/2);
            for(const auto delta:D::neighbors)enqueue_leaf(p+delta,world);
            if(!world.set_plant_block_world(p,Block_Types::Air,0))continue;
            publish();m_leaf_checks.erase(p);changed.push_back(p);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Foliage] Detached leaf decayed");
        }
        m_leaf_check_cursor=count?(start+checks)%count:0;
    }catch(const std::bad_alloc&){} // uncommitted jobs are retried
}

bool Crop_Manager::plant_stack_world(glm::ivec3 pos,Chunk_Manager& world,Block_Types plant,Resident_Plant_Map<float>& cells){
    using B=Block_Types;
    const auto read=[&](glm::ivec3 p)->std::optional<B>{
        if(!valid_position(p)||!resident(world,p))return {};
        return world.get_block_world(p.x,p.y,p.z);
    };
    if(pos.y<=Config::world_min_y||read(pos)!=B::Air||
       stack_support(plant,pos,read,world)!=Reed_Rules::Support::Valid)return false;
    bool added=false;
    try{
        added=cells.try_emplace(pos,0.f).second;
        if(!added)return false;
        if(world.set_plant_block_world(pos,plant,0))return true;
    }catch(const std::bad_alloc&){}
    if(added)cells.erase(pos);
    return false;
}
void Crop_Manager::update_stack(float dt,Chunk_Manager& world,Dropped_Item_Manager& drops,std::vector<glm::ivec3>& changed,Block_Types plant,Resident_Plant_Map<float>& cells,float growth_scale){
    using B=Block_Types;
    if(!std::isfinite(dt)||dt<=0.f)return;
    const auto read=[&](glm::ivec3 p)->std::optional<B>{
        if(!valid_position(p)||!resident(world,p))return {};
        return world.get_block_world(p.x,p.y,p.z);
    };
    const auto reserve_change=[&]{
        if(changed.size()==changed.capacity())changed.reserve(changed.size()+1+changed.size()/2);
    };
    cells.resident_positions(world,m_active_positions);
    for(const auto pos:m_active_positions){
        auto it=cells.find(pos);
        if(it==cells.end())continue;
        const auto block=read(pos);
        if(!block)continue;
        if(*block!=plant){cells.erase(pos);continue;}
        const auto support=stack_support(plant,pos,read,world);
        if(support==Reed_Rules::Support::Unknown)continue;
        if(support==Reed_Rules::Support::Invalid){
            // Reserve the item before changing the grid. Upper cultivated cells
            // subsequently see their missing support and follow the same path.
            try{
                std::function<void()> publish;reserve_change();
                if(drops.prepare_piston_drops({{pos,plant}},publish)&&publish&&world.set_plant_block_world(pos,B::Air,0)){
                    publish();cells.erase(pos);changed.push_back(pos);
                }
            }catch(const std::bad_alloc&){}
            continue;
        }
        const auto above=pos+glm::ivec3(0,1,0);
        if(read(above)!=B::Air||stack_support(plant,above,read,world)!=Reed_Rules::Support::Valid)continue;
        const auto h=Reed_Rules::height(pos,read,plant);
        if(!h||*h>=Reed_Rules::natural_height)continue;
        if(growth_scale<=0.f)continue;
        it->second=std::min(Reed_Rules::grow_seconds,it->second+dt*growth_scale);
        if(it->second<Reed_Rules::grow_seconds)continue;
        bool added=false;
        try{
            reserve_change();added=cells.try_emplace(above,0.f).second;
            if(!added)continue;
            if(world.set_plant_block_world(above,plant,0)){
                cells.at(pos)=0.f;changed.push_back(above);continue;
            }
        }catch(const std::bad_alloc&){}
        if(added)cells.erase(above);
    }
}
bool Crop_Manager::rabbit_nibble(const glm::ivec3& pos,Chunk_Manager& world){
    const auto below=pos-glm::ivec3(0,1,0);
    if(!valid_position(pos)||!valid_position(below)||!resident(world,pos)||!resident(world,below)||
       !Rabbit_Crop_Raid::mature(world.get_block_world(pos.x,pos.y,pos.z))||
       !Rabbit_Crop_Raid::soil(world.get_block_world(below.x,below.y,below.z)))return false;
    bool added=false;
    try{
        // Allocate the regrowth record before changing the authoritative voxel.
        auto staged=m_rng;std::uniform_real_distribution<float> dist(Config::crop_grow_seconds_min,Config::crop_grow_seconds_max);
        Crop next;next.kind=Crop_Kind::Carrot;next.total=dist(staged);next.progress=next.total*.5f;
        auto [it,inserted]=m_crops.try_emplace(pos);added=inserted;
        if(!inserted&&it->second.kind!=Crop_Kind::Carrot)return false;
        if(!world.set_plant_block_world(pos,Block_Types::Carrot_Crop_2,0)){if(added)m_crops.erase(pos);return false;}
        it->second=next;m_rng=staged;return true;
    }catch(const std::bad_alloc&){if(added)m_crops.erase(pos);return false;}
}

void Crop_Manager::remove(const glm::ivec3& pos) {
    m_crops.erase(pos);
    m_chorus_nodes.erase(pos);
    m_reeds.erase(pos);
    m_cacti.erase(pos);
}

bool Crop_Manager::trample(const glm::ivec3& pos, Chunk_Manager& world, std::vector<glm::ivec3>& changed) {
    if (!valid_position(pos) || !resident(world,pos) || !is_farmland(world.get_block_world(pos.x,pos.y,pos.z))) return false;
    const glm::ivec3 above = pos + glm::ivec3(0,1,0);
    if (!valid_position(above) || !resident(world,above)) return false;
    const auto plant=world.get_block_world(above.x,above.y,above.z);
    const bool has_crop=is_crop_block(plant)&&!Cocoa_Pods::pod(plant);
    try {
        std::vector<std::pair<glm::ivec3,Block_Types>> writes{{pos,Block_Types::Dirt}};
        if (has_crop) writes.emplace_back(above,Block_Types::Air);
        // The setter reserves the output and journals secondary effects before
        // committing either cell. Erasing plant records afterwards cannot allocate.
        if (!world.set_structure_blocks_world(writes,changed)) return false;
    } catch (const std::bad_alloc&) { return false; }
    m_soils.erase(pos);
    if (has_crop) m_crops.erase(above);
    return true;
}

Crop_Manager::Compost_Result Crop_Manager::use_composter(const glm::ivec3& pos, Block_Types held, Chunk_Manager& world) {
    if (!valid_position(pos) || !resident(world,pos) || world.get_block_world(pos.x,pos.y,pos.z) != Block_Types::Composter)
        return Compost_Result::Ignored;
    const int level = Farming_Rules::composter_level(world.get_block_meta_world(pos.x,pos.y,pos.z));
    if (level == 8) {
        try {
            if (!world.set_plant_block_world(pos,Block_Types::Composter,0)) return Compost_Result::Ignored;
        } catch (const std::bad_alloc&) { return Compost_Result::Ignored; }
        m_composters.erase(pos);
        return Compost_Result::Collected;
    }
    if (level == 7) {
        try { m_composters.try_emplace(pos, Farming_Rules::composter_ready_seconds); }
        catch (const std::bad_alloc&) {}
        return Compost_Result::Ignored;
    }
    const float probability = Farming_Rules::compost_probability(held);
    if (probability <= 0.f) return Compost_Result::Ignored;
    auto rng=m_rng;
    const bool grows = level == 0 || std::uniform_real_distribution<float>(0.f,1.f)(rng) < probability;
    bool inserted=false;
    try {
        if (grows) {
            const int next=level+1;
            if (next==7) inserted=m_composters.try_emplace(pos,Farming_Rules::composter_ready_seconds).second;
            if (!world.set_plant_block_world(pos,Block_Types::Composter,static_cast<uint8_t>(next))) {
                if (inserted) m_composters.erase(pos);
                return Compost_Result::Ignored;
            }
            if (next==7) m_composters.at(pos)=Farming_Rules::composter_ready_seconds;
        }
    } catch (const std::bad_alloc&) {
        if (inserted) m_composters.erase(pos);
        return Compost_Result::Ignored;
    }
    m_rng=rng;
    return Compost_Result::Fed; // Расход даже при неудачном броске, но не при отказе записи.
}

bool Crop_Manager::fertilize(const glm::ivec3& pos, Chunk_Manager& world) {
    if (!valid_position(pos) || pos.y<=Config::world_min_y) return false;
    const auto below = pos - glm::ivec3(0,1,0);
    if (!resident(world,pos) || !resident(world,below)) return false;
    const auto here = world.get_block_world(pos.x,pos.y,pos.z);
    if(Cocoa_Pods::pod(here)){
        const auto support=Cocoa_Pods::support(pos,here);
        if(is_mature(here)||!resident(world,support)||
           world.get_block_world(support.x,support.y,support.z)!=Block_Types::Jungle_Log)return false;
        const int next=Cocoa_Pods::age(here)+1;
        const bool keep=next<Cocoa_Pods::mature_age;
        bool reserved=false;
        try{
            if(keep)reserved=m_crops.try_emplace(pos).second;
            if(world.set_plant_block_world(pos,Cocoa_Pods::block(next,Cocoa_Pods::facing(here)),0)){
                if(!keep)m_crops.erase(pos);
                else{
                    auto& crop=m_crops.at(pos);crop.kind=Crop_Kind::Cocoa;
                    crop.progress=std::max(crop.progress,crop.total*float(next)/2.f);
                }
                return true;
            }
        }catch(const std::bad_alloc&){}
        if(reserved)m_crops.erase(pos);
        return false;
    }
    const auto soil=world.get_block_world(below.x,below.y,below.z);
    if (!is_crop_block(here) || is_mature(here) || !is_farmland(soil) ||
        kind_of(here)==Crop_Kind::Nether_Wart) return false;
    const auto kind = kind_of(here);
    auto rng=m_rng;
    const int next = std::min(3,stage_of(here)+std::uniform_int_distribution<int>(1,2)(rng));
    bool crop_added=false, soil_added=false;
    try {
        const std::vector<std::pair<glm::ivec3,Block_Types>> writes{{pos,crop_block(kind,next)}};
        std::vector<glm::ivec3> changed;
        Crop prepared;
        bool reset=false;
        const bool keep=next!=3||fruit_of(kind)!=Block_Types::Air;
        if (keep) {
            auto [it,inserted]=m_crops.try_emplace(pos);
            crop_added=inserted;
            reset=inserted || it->second.kind!=kind;
            if (reset) {
                prepared.kind=kind;
                prepared.total=std::uniform_real_distribution<float>(Config::crop_grow_seconds_min,Config::crop_grow_seconds_max)(rng);
                soil_added=m_soils.try_emplace(below).second;
            } else prepared=it->second;
            prepared.progress=next==3?prepared.total:std::max(prepared.progress,prepared.total*float(next)/4.f);
        }
        if (world.set_structure_blocks_world(writes,changed)) {
            if (!keep) m_crops.erase(pos);
            else {
                m_crops.at(pos)=prepared;
                if (reset) {
                    auto& state=m_soils.at(below);
                    if (soil_added && soil==Block_Types::Farmland_Wet) state.moisture=7;
                    state.check_left=0.f;
                }
            }
            m_rng=rng;
            return true;
        }
    } catch (const std::bad_alloc&) {}
    if (crop_added) m_crops.erase(pos);
    if (soil_added) m_soils.erase(below);
    return false;
}

void Crop_Manager::update(float delta_time, Chunk_Manager& world, std::vector<glm::ivec3>& changed,
                          bool raining,const std::function<bool(glm::ivec3)>& blocked,float growth_scale) {
    if (!std::isfinite(delta_time) || delta_time<=0.f) return;
    static const float debug_speed = [] {
        const char* v = std::getenv("OPTICRAFT_CROP_SPEED");
        const float speed=v?static_cast<float>(std::atof(v)):1.f;
        return std::isfinite(speed)?std::clamp(speed,1.f,1000.f):1.f;
    }();
    const float simulation_time = std::min(delta_time * debug_speed * std::max(0.f,growth_scale),86400.f);
    // Reserve the output before committing, then append without allocation.
    // The journal retains any secondary effects that cannot finish immediately.
    auto apply=[&](glm::ivec3 p,Block_Types type,uint8_t meta=0) {
        try {
            if (changed.size()==changed.capacity()) changed.reserve(changed.size()+1+changed.size()/2);
            if (!world.set_plant_block_world(p,type,meta)) return false;
            changed.push_back(p);
            return true;
        } catch (const std::bad_alloc&) { return false; }
    };

    // Грядка живёт независимо от посевов: пустое поле сохраняет влагу и высыхает.
    m_soils.resident_positions(world, m_active_positions);
    for (const glm::ivec3& pos : m_active_positions) {
        auto it=m_soils.find(pos);
        if (it==m_soils.end()) continue;
        Soil& soil=it->second;
        if (!resident(world,pos) || !resident(world,pos+glm::ivec3(0,1,0))) { continue; }
        soil.check_left=std::max(-1000.f,soil.check_left-(simulation_time>0.f?simulation_time:delta_time));
        if (soil.check_left>0.f) {continue;}
        const Block_Types block=world.get_block_world(pos.x,pos.y,pos.z);
        if (!is_farmland(block) || block==Block_Types::Wild_Farmland) {m_soils.erase(pos);continue;}
        // Интервал ограничивает число проверок воды, а не время симуляции: ускоренные тесты
        // могут в одном обновлении высушить грядку, но скан воды остаётся один.
        const float elapsed = Farming_Rules::soil_check_seconds + std::max(0.f,-soil.check_left);
        Soil next=soil;
        next.check_left = Farming_Rules::soil_check_seconds;
        const auto above=pos+glm::ivec3(0,1,0);
        const Block_Types cover=world.get_block_world(above.x,above.y,above.z);
        // A solid cover invalidates tillage even if water is available.
        if (Soil_Compaction::cover(cover)) {
            if (apply(pos,Block_Types::Dirt)) m_soils.erase(pos);
            continue;
        }
        if(simulation_time<=0.f){soil.check_left=Farming_Rules::soil_check_seconds;continue;}
        const bool has_crop=is_crop_block(cover);
        const bool rainfall = raining && ((world.get_packed_light_world(above.x,above.y,above.z)>>4u)&15u)==15u &&
            Precipitation_Climate::liquid_exposed(world,above);
        const bool hydrated = rainfall || has_water_nearby(world,pos);
        if (hydrated) {next.moisture=7;next.dry_age=0.f;}
        else {
            next.moisture=static_cast<uint8_t>(std::max(0,int(next.moisture)-
                std::max(1,int(elapsed/Farming_Rules::soil_dry_step_seconds))));
            if (next.moisture==0 && !has_crop) next.dry_age=std::min(86400.f,next.dry_age+elapsed);
            else next.dry_age=0.f;
        }
        if (next.moisture==0 && !has_crop && next.dry_age>=Farming_Rules::empty_soil_decay_seconds) {
            if (apply(pos,Block_Types::Dirt)) m_soils.erase(pos);
            continue; // Keep elapsed time and retry, not a partially changed soil.
        }
        const Block_Types wanted=next.moisture>0 ? Block_Types::Farmland_Wet : Block_Types::Farmland;
        if (block==wanted || apply(pos,wanted)) soil=next;
    }

    m_composters.resident_positions(world, m_active_positions);
    for (const glm::ivec3& p : m_active_positions) {
        auto it=m_composters.find(p);
        if (it==m_composters.end()) continue;
        if (!resident(world,p)) {continue;}
        if (world.get_block_world(p.x,p.y,p.z)!=Block_Types::Composter ||
            Farming_Rules::composter_level(world.get_block_meta_world(p.x,p.y,p.z))!=7) {
            m_composters.erase(p);continue;
        }
        it->second=std::max(0.f,it->second-delta_time);
        if (it->second<=0.f) {
            if (apply(p,Block_Types::Composter,8)) {m_composters.erase(p);continue;}
        }
    }

    // Sweep only indexed, resident cultivated descendants; no scans of wild
    // groves or calls into generation. Unknown parent sections suspend cleanup.
    m_chorus_nodes.resident_positions(world,m_active_positions);
    for(const auto pos:m_active_positions){
        namespace C=Chorus_Cultivation;
        auto it=m_chorus_nodes.find(pos);if(it==m_chorus_nodes.end())continue;
        if((it->second=std::max(0.f,it->second-delta_time))>0.f)continue;
        const auto cell=chorus_cell(world,pos);
        if(cell.kind==C::Kind::Unknown)continue;
        if(cell.kind!=C::Kind::Cultivated||!C::is_child(cell.metadata)){m_chorus_nodes.erase(pos);continue;}
        const auto support=C::support(pos,[&](glm::ivec3 p){return chorus_cell(world,p);});
        if(support==C::Support::Missing){
            if(apply(pos,Block_Types::Air)){m_chorus_nodes.erase(pos);notify_chorus_removed(pos);}
        }else m_chorus_nodes.at(pos)=support==C::Support::Valid?1.f:.25f;
    }

    m_crops.resident_positions(world, m_active_positions);
    for (const glm::ivec3& pos : m_active_positions) {
        auto it=m_crops.find(pos);
        if (it==m_crops.end()) continue;
        Crop& crop=it->second;
        const glm::ivec3 below=pos-glm::ivec3(0,1,0);
        if(!resident(world,pos))continue;
        const Block_Types here=world.get_block_world(pos.x,pos.y,pos.z);
        if(crop.kind==Crop_Kind::Chorus){
            namespace C=Chorus_Cultivation;using B=Block_Types;
            if(here!=B::Chorus_Plant||world.get_block_meta_world(pos.x,pos.y,pos.z)!=C::root){
                notify_chorus_removed(pos);m_crops.erase(pos);continue;
            }
            if(pos.y<=Config::world_min_y||pos.y>=Config::world_max_y){m_crops.erase(pos);continue;}
            const auto top=pos+glm::ivec3(0,1,0);
            if(!resident(world,below)||!resident(world,top))continue;
            if(world.get_block_world(below.x,below.y,below.z)!=B::End_Stone){
                if(apply(pos,B::Air)){notify_chorus_removed(pos);m_crops.erase(pos);}
                continue;
            }
            const auto first=chorus_cell(world,top);
            // Restore the direct tip of old two-cell crops into the same
            // descendant index; no need to scan arbitrary generated plants.
            if(first.kind==C::Kind::Cultivated&&C::is_child(first.metadata)&&(first.metadata&C::edge_mask)==0){
                try{m_chorus_nodes.try_emplace(top,0.f);}catch(const std::bad_alloc&){continue;}
            }else if(first.kind!=C::Kind::Air||(blocked&&blocked(top)))continue;
            if(simulation_time<=0.f)continue;
            crop.progress=std::min(crop.total,crop.progress+simulation_time);
            if(crop.progress<crop.total)continue;
            const auto plan=C::growth_plan(pos,[&](glm::ivec3 p){
                auto cell=chorus_cell(world,p);
                if(cell.kind==C::Kind::Air&&blocked&&blocked(p))cell.kind=C::Kind::Blocked;
                return cell;
            });
            if(!plan.count){crop.progress=0.f;continue;}
            // Reserve both the physical edits and the sidecar ownership before
            // publishing any new child. Rejected edits roll back the index.
            std::array<glm::ivec3,3> admitted{};size_t count=0;bool committed=false;
            try{
                std::vector<std::pair<glm::ivec3,B>> writes;writes.reserve(plan.count);
                std::vector<uint8_t> metadata;metadata.reserve(plan.count);
                for(size_t i=0;i<plan.count;++i){
                    const auto change=plan.writes[i];
                    if(m_chorus_nodes.try_emplace(change.pos,0.f).second)admitted[count++]=change.pos;
                    writes.emplace_back(change.pos,B::Chorus_Plant);metadata.push_back(change.metadata);
                }
                committed=world.set_structure_blocks_world(writes,changed,nullptr,&metadata);
                if(committed&&std::getenv("OPTICRAFT_CMDFILE")){
                    LOG_INFO("[Rift Plant] Growth root="+std::to_string(pos.x)+","+std::to_string(pos.y)+","+std::to_string(pos.z)+
                        " cells="+std::to_string(plan.count));
                }
            }catch(const std::bad_alloc&){}
            if(committed)crop.progress=0.f;
            else while(count)m_chorus_nodes.erase(admitted[--count]);
            continue;
        }
        if(crop.kind==Crop_Kind::Cocoa){
            if(!Cocoa_Pods::pod(here)||is_mature(here)){m_crops.erase(pos);continue;}
            const auto log=Cocoa_Pods::support(pos,here);
            if(!resident(world,log)||world.get_block_world(log.x,log.y,log.z)!=Block_Types::Jungle_Log)continue;
            if(simulation_time<=0.f)continue;
            crop.progress=std::min(crop.total,crop.progress+simulation_time);
            const int stage=crop.progress>=crop.total?2:int(crop.progress/crop.total*2.f);
            if(stage>Cocoa_Pods::age(here)&&apply(pos,Cocoa_Pods::block(stage,Cocoa_Pods::facing(here)))&&stage==2)
                m_crops.erase(pos);
            continue;
        }
        if(!resident(world,below))continue;
        const Block_Types support=world.get_block_world(below.x,below.y,below.z);
        if (!is_crop_block(here) || kind_of(here)!=crop.kind) {m_crops.erase(pos);continue;}
        if(crop.kind==Crop_Kind::Nether_Wart){
            if(support!=Block_Types::Soul_Sand){
                if(apply(pos,Block_Types::Air))m_crops.erase(pos);
                continue;
            }
            if(is_mature(here)){m_crops.erase(pos);continue;}
            if(simulation_time<=0.f)continue;
            crop.progress=std::min(crop.total,crop.progress+simulation_time);
            const int stage=crop.progress>=crop.total?3:std::clamp(int(crop.progress/crop.total*4.f),0,3);
            if(stage>stage_of(here)&&apply(pos,crop_block(crop.kind,stage))&&stage==3)m_crops.erase(pos);
            continue;
        }
        if (!is_farmland(support)) {
            // Нельзя оставлять невидимый росток на воздухе. Удаление урожая здесь
            // проводится без дропа; обычный сбор игроком идёт через Game::handle_crop_harvest.
            if (apply(pos,Block_Types::Air)) {m_crops.erase(pos);continue;}
            continue;
        }
        const auto fruit=fruit_of(crop.kind);
        if(is_mature(here)){
            if(fruit==Block_Types::Air){m_crops.erase(pos);continue;}
            if(simulation_time<=0.f)continue;
            crop.fruit_wait=std::max(0.f,crop.fruit_wait-simulation_time);
            if(crop.fruit_wait>0.f)continue;
            crop.fruit_wait=Gourd_Rules::retry_seconds;
            if(!Farming_Rules::can_grow(world.get_packed_light_world(pos.x,pos.y,pos.z)))continue;
            constexpr std::array<glm::ivec3,4> dirs{{{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}};
            std::array<Gourd_Rules::Neighbor,4> cells{};
            for(unsigned i=0;i<cells.size();++i){
                const auto next=pos+dirs[i],soil=next-glm::ivec3(0,1,0);
                if(!valid_position(soil)||!resident(world,next)||!resident(world,soil))continue;
                cells[i]={world.get_block_world(next.x,next.y,next.z),world.get_block_world(soil.x,soil.y,soil.z),
                          true,blocked&&blocked(next)};
            }
            const auto dir=Gourd_Rules::select(cells,fruit,m_rng()&3u);
            if(dir&&apply(pos+dirs[*dir],fruit)){
                crop.fruit_wait=Gourd_Rules::fruit_wait_seconds;
                if(std::getenv("OPTICRAFT_CMDFILE")){
                    const auto at=pos+dirs[*dir];
                    LOG_INFO("[Gourd] "+get_block_props(fruit).name+" "+std::to_string(at.x)+" "+
                        std::to_string(at.y)+" "+std::to_string(at.z));
                }
            }
            continue;
        }
        if (!Farming_Rules::can_grow(world.get_packed_light_world(pos.x,pos.y,pos.z))) {continue;}
        // Грядка без отдельной записи тоже активируется после загрузки старого мира.
        if (!m_soils.contains(below) && support!=Block_Types::Wild_Farmland) {
            try { register_farmland(below,support==Block_Types::Farmland_Wet); }
            catch (const std::bad_alloc&) { continue; }
        }
        const bool wet=support==Block_Types::Farmland_Wet || support==Block_Types::Wild_Farmland;
        if(simulation_time<=0.f)continue;
        crop.progress = std::min(crop.total,crop.progress + simulation_time * (wet ? Config::crop_wet_growth_multiplier : 1.0f));
        const int stage = crop.progress>=crop.total ? 3 : std::clamp(int(crop.progress/crop.total*4.f),0,3);
        if (stage>stage_of(here) && apply(pos,crop_block(crop.kind,stage))) {
            if (stage==3&&fruit==Block_Types::Air) {m_crops.erase(pos);continue;}
        }
    }
}

std::string Crop_Manager::serialize() const {
    std::ostringstream out;
    out.precision(9);
    if(m_stack_sim_time>0.)out<<"T "<<m_stack_sim_time<<'\n';
    // Старые строки без префикса не меняем — файлы Roadmap I по-прежнему читаются.
    for (const auto& [pos, crop] : m_crops){
        out << pos.x << ' ' << pos.y << ' ' << pos.z << ' ' << int(crop.kind) << ' '
            << crop.progress << ' ' << crop.total;
        if(fruit_of(crop.kind)!=Block_Types::Air)out<<' '<<crop.fruit_wait;
        out<<'\n';
    }
    for (const auto& [pos, soil] : m_soils)
        out << "F " << pos.x << ' ' << pos.y << ' ' << pos.z << ' ' << int(soil.moisture) << ' '
            << soil.check_left << ' ' << soil.dry_age << '\n';
    for (const auto& [pos, timer] : m_composters)
        out << "M " << pos.x << ' ' << pos.y << ' ' << pos.z << ' ' << timer << '\n';
    for(const auto& [pos,progress]:m_reeds)out<<"R "<<pos.x<<' '<<pos.y<<' '<<pos.z<<' '<<progress<<'\n';
    for(const auto& [pos,progress]:m_cacti)out<<"C "<<pos.x<<' '<<pos.y<<' '<<pos.z<<' '<<progress<<'\n';
    for(const auto& [pos,scan]:m_leaf_scans)out<<"L "<<pos.x<<' '<<pos.y<<' '<<pos.z<<' '<<scan.cursor<<' '<<scan.stop<<'\n';
    for(const auto& [pos,value]:m_leaf_checks)out<<"Q "<<pos.x<<' '<<pos.y<<' '<<pos.z<<'\n';
    for(const auto& [pos,value]:m_chorus_nodes)out<<"H "<<pos.x<<' '<<pos.y<<' '<<pos.z<<'\n';
    return out.str();
}

void Crop_Manager::deserialize(const std::string& text) {
    decltype(m_crops) crops;
    decltype(m_soils) soils;
    decltype(m_composters) composters;
    decltype(m_reeds) reeds,cacti;
    decltype(m_leaf_scans) leaf_scans;
    decltype(m_leaf_checks) leaf_checks;
    decltype(m_chorus_nodes) chorus_nodes;
    double stack_time=0.;
    std::istringstream input(text);
    input.exceptions(std::ios::badbit);
    std::string line;
    while (std::getline(input,line)) {
        if (line.size()>256 || line.empty()) continue;
        std::istringstream in(line);
        in.exceptions(std::ios::badbit);
        std::string kind;
        if (!(in>>kind)) continue;
        glm::ivec3 pos{};
        if(kind=="T"){
            double value=0.;
            if(!(in>>value)||!std::isfinite(value)||value<0.||value>=.1)continue;
            in>>std::ws;if(in.eof())stack_time=value;
        } else if (kind=="F") {
            int moisture=0;float check=0.f,dry=0.f;
            if (!(in>>pos.x>>pos.y>>pos.z>>moisture>>check>>dry) || !valid_position(pos) ||
                moisture<0 || moisture>7 || !std::isfinite(check) || !std::isfinite(dry) ||
                check < -1000.f || check>1000.f || dry<0.f || dry>86400.f) continue;
            soils[pos]=Soil{static_cast<uint8_t>(moisture),check,dry};
        } else if(kind=="R"||kind=="C"){
            float progress=0.f;
            if(!(in>>pos.x>>pos.y>>pos.z>>progress)||!valid_position(pos)||!std::isfinite(progress)||progress<0.f||progress>Reed_Rules::grow_seconds)continue;
            in>>std::ws;if(!in.eof())continue;
            (kind=="R"?reeds:cacti)[pos]=progress;
        } else if(kind=="H"){
            if(!(in>>pos.x>>pos.y>>pos.z)||!valid_position(pos))continue;
            in>>std::ws;if(in.eof())chorus_nodes[pos]=0.f;
        } else if(kind=="L"||kind=="Q"){
            if(!(in>>pos.x>>pos.y>>pos.z)||!valid_position(pos))continue;
            unsigned cursor=0,stop=0;
            if(kind=="L"&&(!(in>>cursor>>stop)||cursor>=stop||
                (stop!=Leaf_Decay::count_for(6)&&stop!=Leaf_Decay::count_for(7)&&stop!=Leaf_Decay::count_for(8)&&stop!=Leaf_Decay::count_for(15))))continue;
            in>>std::ws;if(!in.eof())continue;
            if(kind=="L")leaf_scans[pos]={static_cast<uint16_t>(cursor),static_cast<uint16_t>(stop)};
            else leaf_checks[pos]=0;
        } else if (kind=="M") {
            float remaining=0.f;
            if (!(in>>pos.x>>pos.y>>pos.z>>remaining) || !valid_position(pos) ||
                !std::isfinite(remaining) || remaining<0.f || remaining>10.f) continue;
            composters[pos]=remaining;
        } else {
            // Первое поле прежнего файла — числовая координата X.
            int x=0;
            try {size_t consumed=0;x=std::stoi(kind,&consumed);if(consumed!=kind.size())continue;}
            catch (const std::invalid_argument&) {continue;}
            catch (const std::out_of_range&) {continue;}
            pos.x=x;
            int crop_kind=0;float progress=0.f,total=0.f;
            if (!(in>>pos.y>>pos.z>>crop_kind>>progress>>total) || !valid_position(pos) ||
                crop_kind<0 || crop_kind>int(Crop_Kind::Chorus) || !std::isfinite(progress) || !std::isfinite(total) ||
                progress<0.f || progress>86400.f || total<1.f || total>86400.f) continue;
            Crop crop;
            crop.kind=static_cast<Crop_Kind>(crop_kind);
            crop.progress=progress;
            crop.total=total;
            if(fruit_of(crop.kind)!=Block_Types::Air){
                in>>std::ws;
                if(!in.eof()&&(!(in>>crop.fruit_wait)||!std::isfinite(crop.fruit_wait)||
                    crop.fruit_wait<0||crop.fruit_wait>Gourd_Rules::fruit_wait_seconds))continue;
            }
            crops[pos]=crop;
        }
    }
    m_crops = std::move(crops);
    m_soils = std::move(soils);
    m_composters = std::move(composters);
    m_reeds=std::move(reeds);
    m_cacti=std::move(cacti);
    m_leaf_scans=std::move(leaf_scans);m_leaf_checks=std::move(leaf_checks);
    m_chorus_nodes=std::move(chorus_nodes);
    m_leaf_scan_cursor=m_leaf_check_cursor=0;m_leaf_elapsed=0.f;
    m_stack_sim_time=stack_time;
    m_stack_discovery_cursor=0;m_stack_discovery_time=0.f;
}
