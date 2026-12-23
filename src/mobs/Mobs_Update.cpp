#include <type_traits>
#include <fstream>
#include "mobs/village/Village_System.h"
#include "entities/effects/Lingering_Potion_Cloud.h"
#include "world/structures/Nether_Watch.h"
#include "world/structures/Ocean_Jellies.h"
#include "world/structures/Depth_Hum.h"
#include "physics/Liquid_Physics.h"
#include "world/fluids/Waterlogged.h"
#include "mobs/Rabbit_Loot.h"
#include "mobs/Sheep_Meat.h"
#include "mobs/Spider_Eye_Loot.h"
#include "mobs/Classic_Hostile_Loot.h"
#include "world/enchanting/Sword_Sweep.h"
#include "world/enchanting/Melee_Specialty.h"
#include "entities/player/Thorn_Crown.h"
#include "mobs/Bird_Perch.h"
#include "entities/player/Milk_Use.h"
#include "mobs/Portal_Transfer.h"
#include "mobs/Environmental_Death.h"
#include "entities/effects/Environment_Damage.h"
#include "entities/effects/Melee_Ember.h"
#include "mobs/Effect_Particles.h"
#include "mobs/Effect_Perception.h"
#include "entities/hostile/Hostile_Extras.h"
#include "core/game/Tick.h"
//
// Created by noktemor on 14.10.2026.
//

//
// Mobs_Update.cpp — реализация модуля мобов. Описание назначения и компромиссов — в Mobs_Update.h.
//
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_World.h"
#include "utils/profiling/Profiler.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Mob_Spatial_Bins_Rebuild.h"
#include "entities/effects/Beacon_Arrow.h"
#include "rendering/Beacon_Arrow_Outline.h"
#include "mobs/Web_Rider_Rules.h"
#include "mobs/Bird_Raid_Rules.h"
#include "mobs/Storm_Raid_Rules.h"
#include "mobs/Skeleton_Riding_Pose.h"
#include "entities/hostile/Dune_Worn.h"
#include "entities/hostile/Mine_Spinner.h"
#include "physics/Web_Contact.h"
#include "entities/hostile/Rime_Archer.h"
#include "mobs/Mob_Voxel_Vision.h"
#include "mobs/Fauna_Spawn_Rules.h"
#include "mobs/Sporeback_Forage.h"
#include "mobs/Sporeback_Provision.h"
#include "mobs/Carrier_Save.h"
#include "mobs/Carrier_Death.h"
#include "mobs/Pet_Save.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "rendering/Horse_Barding_Visual.h"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <random>

#include "utils/logging/Logger.h"
#include "utils/text/Localization.h"
#include <cstdlib>
#include "world/chunks/Chunk_Manager.h"
#include "rendering/Shader.h"
#include "world/generation/World_Generator.h"
#include "mobs/Nether_Fauna_Rules.h"
#include "mobs/Stone_Borer_Release.h"

#include <optional>
#include <iomanip>
#include <istream>
#include <ostream>

namespace {
using Wild_Mob_Save::Record;
using Wild_Mob_Save::Pig_Saddle;
std::optional<Block_Types> aquatic_block(const Chunk_Manager&,int,int,int);
void village_watch_trace(const char* action,int day,glm::ivec3 at={},const Hostile_Mob* actor=nullptr) noexcept {
    try{
        if(!std::getenv("OPTICRAFT_VILLAGE_WATCH_TRACE"))return;
        const auto p=actor?actor->get_position():glm::vec3(at);
        LOG_INFO(std::string("[VillageWatch] ")+action+" day="+std::to_string(day)+" x="+
                 std::to_string(p.x)+" y="+std::to_string(p.y)+" z="+std::to_string(p.z)+
                 (actor?" hp="+std::to_string(actor->get_health()):""));
    }catch(...){}
}
void marsh_trace(const char* action,const Hostile_Mob& resident) noexcept {
    if(!resident.marsh_home())return;
    try{
        if(!std::getenv("OPTICRAFT_MARSH_HUT_TRACE"))return;
        const auto h=*resident.marsh_home();const auto p=resident.get_position();
        LOG_INFO(std::string("[MarshHut] ")+action+" x="+std::to_string(h.x)+
                 " y="+std::to_string(h.y)+" z="+std::to_string(h.z)+" hp="+
                 std::to_string(resident.get_health())+" at="+std::to_string(p.x)+","+
                 std::to_string(p.y)+","+std::to_string(p.z));
    }catch(...){}
}
Item_Stack trail_saddle() {return {Block_Types::Trail_Saddle,1};}

void caravan_trace(const char* action,int count=0) noexcept {
    try{
        if(std::getenv("OPTICRAFT_CMDFILE")) {
            auto label=std::string("[Pack Caravan] ")+action;
            if(count)label+=" "+std::to_string(count);
            LOG_INFO(label);
        }
    }catch(...) {} // no diagnostics may own a pack or modify a link
}

bool eligible_caravan_pack(const Horse& horse) noexcept {
    return horse.is_pack_animal()&&horse.is_tamed()&&!horse.is_dying()&&
        !horse.is_baby()&&bool(horse.pack_cargo());
}

bool caravan_loaded(const Chunk_Manager& chunks,glm::vec3 position) {
    if(!std::isfinite(position.x)||!std::isfinite(position.y)||!std::isfinite(position.z)||
       std::abs(position.x)>1.e7f||std::abs(position.z)>1.e7f||
       position.y<Config::world_min_y||position.y>Config::world_max_y)return false;
    const auto q=glm::ivec3(glm::floor(position));
    return aquatic_block(chunks,q.x,q.y,q.z).has_value();
}

bool caravan_has_ground(const Chunk_Manager& chunks,glm::vec3 feet) {
    if(!caravan_loaded(chunks,feet))return false;
    const auto q=glm::ivec3(glm::floor(feet-glm::vec3(0,.13f,0)));
    const auto base=aquatic_block(chunks,q.x,q.y,q.z);
    return base&&get_block_props(*base).is_solid;
}

void pig_ride_trace(const char* message) noexcept {
    try {if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(std::string("[Pig Ride] ")+message);}
    catch(...) {} // diagnostics must never own a mount or item
}

// A sleeping corpse may still own its paid lead as well as the saddle.
// Reserve both before relinquishing either. They are not new death loot.
bool publish_pig_saddle(glm::vec3 position, const Animal_Lead::State* leash,
                       Dropped_Item_Manager& drops) {
    std::function<void()> publish;
    if(leash && *leash && leash->paid){
        const std::array<Item_Stack,2> both{trail_saddle(),Item_Stack{Animal_Lead::item,1}};
        if(!drops.prepare_mob_rewards(position,both,0,publish)||!publish)return false;
    }else if(!drops.prepare_mob_drop(position,trail_saddle(),publish)||!publish)return false;
    publish();
    pig_ride_trace("Saddle dropped");
    return true;
}

// Try nearby loaded, supported, dry positions. A wall, unknown section or
// drop-off must not turn a voluntary dismount into a teleport or a fall.
std::optional<glm::vec3> pig_dismount_position(const Pig& pig, float body_height,
        const Mob_Blocked_Fn& blocked, const Chunk_Manager& chunks) {
    if(!blocked)return std::nullopt;
    const auto p=pig.get_position();
    const float yaw=glm::radians(pig.wild_yaw());
    const glm::vec3 f(std::sin(yaw),0,std::cos(yaw)), l(std::cos(yaw),0,-std::sin(yaw));
    const std::array directions{l,-l,-f,f};
    constexpr float half=Config::player_width*.5f-.002f;
    for(const float dist:{1.02f,1.42f})for(const auto& dir:directions)for(const float dy:{0.f,1.f,-1.f}){
        auto at=p+dir*dist;
        at.y=std::floor(p.y+.06f)+dy+.012f;
        const auto lo=glm::ivec3(glm::floor(at-glm::vec3(half,0,half)));
        const auto hi=glm::ivec3(glm::floor(at+glm::vec3(half,body_height,half)));
        bool safe=true;
        for(int x=lo.x;safe&&x<=hi.x;++x)for(int z=lo.z;safe&&z<=hi.z;++z){
            const auto floor=aquatic_block(chunks,x,lo.y-1,z);
            if(!floor){safe=false;break;}
            const auto& prop=get_block_props(*floor);
            if(!prop.is_solid||prop.shape!=Block_Shape::None){safe=false;break;}
            for(int y=lo.y;y<=hi.y;++y){
                const auto b=aquatic_block(chunks,x,y,z);
                if(!b||get_block_props(*b).state==Block_State::Liquid){safe=false;break;}
            }
        }
        // Never jump through a wall to a nominally open neighbor. The side
        // is sampled over the segment at its standing height.
        if(!safe||blocked(at))continue;
        const auto seat=pig.get_seat_position();
        bool path=true;
        for(const float t:{.2f,.4f,.6f,.8f}){
            auto next=glm::mix(seat,at,t);
            next.y=std::max(seat.y,at.y);
            const auto from=glm::ivec3(glm::floor(next-glm::vec3(half,0,half)));
            const auto to=glm::ivec3(glm::floor(next+glm::vec3(half,body_height,half)));
            for(int y=from.y;path&&y<=to.y;++y)
                for(int x=from.x;path&&x<=to.x;++x)for(int z=from.z;path&&z<=to.z;++z){
                    const auto cell=aquatic_block(chunks,x,y,z);
                    if(!cell||get_block_props(*cell).state==Block_State::Liquid)path=false;
                }
            if(!path||blocked(next)){path=false;break;}
        }
        if(path)return at;
    }
    return std::nullopt;
}
using Wild_Mob_Save::Group;
template<class Actor> bool potion_undead(const Actor& actor);
static_assert(unsigned(Hostile_Kind::Count)==Wild_Mob_Save::hostile_kind_count && unsigned(Aquatic::Kind::Count)==Wild_Mob_Save::fauna_kind_count,"Update wild mob save schema for new species");
static_assert(unsigned(Hostile_Kind::Slime)==Wild_Mob_Save::slime_kind_id);
static_assert(unsigned(Hostile_Kind::Skeleton)==Wild_Mob_Save::skeleton_kind_id);
static_assert(unsigned(Hostile_Kind::HeathwatchWeaver)==Wild_Mob_Save::heathwatch_weaver_kind_id);
static_assert(unsigned(Hostile_Kind::StoneBorer)==Wild_Mob_Save::stone_borer_kind_id);
static_assert(unsigned(Hostile_Kind::DuneWorn)==Wild_Mob_Save::dune_worn_kind_id);
static_assert(unsigned(Hostile_Kind::RimeArcher)==Wild_Mob_Save::rime_archer_kind_id);
static_assert(unsigned(Hostile_Kind::MineSpinner)==Wild_Mob_Save::mine_spinner_kind_id);
static_assert(unsigned(Hostile_Kind::Spider)==Wild_Mob_Save::spider_kind_id);
static_assert(unsigned(Hostile_Kind::EmberScrapper)==Wild_Mob_Save::bird_rider_kind_id);
static_assert(unsigned(Hostile_Kind::StormRider)==Wild_Mob_Save::storm_rider_kind_id);
static_assert(unsigned(Hostile_Kind::StormOmen)==Wild_Mob_Save::storm_omen_kind_id);
static_assert(unsigned(Passive_Kind::Chicken)==Wild_Mob_Save::chicken_kind_id);
static_assert(Horse_Save::pack_slots==Block_Entity_Slots::pack_donkey);
bool aquatic_fits(const Chunk_Manager&,glm::vec3,const Aquatic::Stats&);
bool damage_knight_with_crown(Knight_Ai&,float,glm::vec3,Dropped_Item_Manager&);
void hurt_rabbit_environment(Aquatic::Creature&,float,bool,Dropped_Item_Manager&);
bool publish_slime_split(std::vector<std::unique_ptr<Hostile_Mob>>& hostiles,unsigned parent_tier,glm::vec3 origin,glm::vec3 player_position,Chunk_Manager& chunks){
    if(parent_tier<1||parent_tier>2)return false;
        const unsigned tier=parent_tier-1;
        const auto delta=origin-player_position;
        if(glm::dot(delta,delta)>144.f*144.f||!aquatic_block(chunks,int(std::floor(origin.x)),int(std::floor(origin.y)),int(std::floor(origin.z))))return false;
        // collides_at() also rejects unpublished cells. Distinguish that
        // temporary case from a genuinely blocked child before committing.
        const auto& st=hostile_stats(Hostile_Kind::Slime,tier);
        auto resident=[&](glm::vec3 p){
            constexpr float eps=.001f;
            const float w=st.width*.5f;
            const glm::ivec3 lo(glm::floor(p+glm::vec3(-w+eps,eps,-w+eps)));
            const glm::ivec3 hi(glm::floor(p+glm::vec3(w-eps,st.height-eps,w-eps)));
            for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
                if(y<Config::world_min_y||y>Config::world_max_y)continue;
                if(!aquatic_block(chunks,x,y,z))return false;
            }
            return true;
        };
        if(!resident(origin)||!resident(origin+glm::vec3(-.35f,0,0))||!resident(origin+glm::vec3(.35f,0,0)))return false;
        return Environmental_Death::publish_split(hostiles,Hostile_Extras::child_count(parent_tier),[&](unsigned i)->std::unique_ptr<Hostile_Mob>{
            auto child=std::make_unique<Hostile_Mob>(Hostile_Kind::Slime,"Slime offspring",origin+glm::vec3(i?.35f:-.35f,0,0),tier);
            if(!child->fits_at(child->get_position(),chunks)){
                child=std::make_unique<Hostile_Mob>(Hostile_Kind::Slime,"Slime offspring",origin,tier);
                if(!child->fits_at(origin,chunks))return {};
            }
            if(!child->load_model())throw Environmental_Death::Retry_Split{};
            child->alert(player_position);return child;
        });
}
template<class T> Record common_wild(const T& m,Group g){Record r;r.group=g;r.position=m.get_position();r.hp=m.get_health();r.effects=m.effects().serialize();r.custom_name=m.custom_name;return r;}
void append_hostile_armor(const Hostile_Mob& mob,std::vector<Item_Stack>& loot) {
    if(const auto* gear=mob.equipment())
        gear->for_each_recoverable_armor([&](const auto& item){loot.push_back(item);});
}
// The exact stock hostile loot/XP rules, shared by normal weapon strikes and
// eligible player-credited retaliation. Only the caller supplies Looting.
template<class Roll>
void append_hostile_combat_reward(const Hostile_Mob& target,Roll roll,std::vector<Item_Stack>& loot,
                                  int& xp,bool survival,bool player_credit,int looting) {
    append_hostile_armor(target,loot);
    if(!survival||target.kind()==Hostile_Kind::StoneBorer)return;
    if(target.kind()==Hostile_Kind::StormRider){
        if(player_credit){xp=5;loot.push_back({Block_Types::Glow_Shard,1});}
        return;
    }
    xp=target.kind()==Hostile_Kind::MineSpinner?roll(2,4):roll(4,7);
    auto regular=[&](Block_Types item){
        const int n=Classic_Hostile_Loot::count(roll,looting);
        if(n>0)loot.push_back({item,n});
    };
    switch(target.kind()){
        case Hostile_Kind::MineSpinner:
        case Hostile_Kind::Spider:
            regular(Block_Types::Woven_Cord);
            if(player_credit){
                const int eyes=Spider_Eye_Loot::count(roll,looting);
                if(eyes>0)loot.push_back({Block_Types::Spider_Eye,eyes});
            }
            break;
        case Hostile_Kind::RimeArcher:
        case Hostile_Kind::Skeleton:
            regular(Block_Types::Arrow);
            regular(Block_Types::Bone);
            break;
        case Hostile_Kind::EmberScrapper:
            regular(Block_Types::Rotten_Flesh);break;
        case Hostile_Kind::DuneWorn:
        case Hostile_Kind::Zombie:
            regular(Block_Types::Rotten_Flesh);
            if(const auto rare=Classic_Hostile_Loot::zombie_rare(roll,looting,player_credit);
               rare!=Block_Types::Air)loot.push_back({rare,1});
            break;
        default:break;
    }
    if(survival){Block_Types item=Block_Types::Air;switch(target.kind()){
        case Hostile_Kind::SporeCrawler:item=Block_Types::Gunpowder;break;
        case Hostile_Kind::RiftScarab:item=Block_Types::Rift_Crystal;break;
        case Hostile_Kind::Witch:item=roll(1,3)==1?Block_Types::Potion_Slowness:Block_Types::Sugar;break;
        case Hostile_Kind::Slime:if(target.slime_tier()==0)item=Block_Types::Slimeball;break;
        case Hostile_Kind::Emberback:
            item=Block_Types::Scoria;
            if(target.watch_post()&&player_credit)
                loot.push_back({Block_Types::Nether_Ember,Nether_Watch::embers(roll,looting)});
            break;
        case Hostile_Kind::BloodrootFang:item=Block_Types::Bloodroot_Soil;break;
        case Hostile_Kind::AzurePhantom:item=Block_Types::Glow_Shard;break;
        case Hostile_Kind::EchoWailer:item=Block_Types::Nether_Fossil;break;
        case Hostile_Kind::BasaltHopper:item=Block_Types::Blackglass;break;
        case Hostile_Kind::HeathwatchWeaver:if(player_credit)item=Block_Types::Glowstone_Dust;break;
        default:break;}
        if(item!=Block_Types::Air){const int count=roll(0,2+looting);if(count>0)loot.push_back(Item_Stack{item,count});}}
}
// The writer and prepared publication belong to the simulation thread, never
// to the parallel hostile update. A rejected drop leaves the mob alive.
template<class Apply>
bool with_hostile_armor(Hostile_Mob& mob,Dropped_Item_Manager& drops,Apply&& apply) {
    if(!mob.has_recoverable_armor())return apply(Death_Admission{});
    std::function<void()> publish;
    auto admit=[&] {
        try {
            std::vector<Item_Stack> loot;
            append_hostile_armor(mob,loot);
            return drops.prepare_mob_rewards(mob.get_position(),loot,0,publish);
        } catch(const std::bad_alloc&) {return false;}
    };
    const bool died=apply(Death_Admission::from(admit));
    if(died&&publish)publish();
    return died;
}
// Owner-thread drop. Pending dead horses are retained and saved if the
// allocation/reservation fails. No other death route emits this item.
void drop_pending_barding(Horse& horse,Dropped_Item_Manager& drops) {
    if(!horse.is_dying()||horse.barding()==Block_Types::Air)return;
    std::function<void()> publish;
    if(!drops.prepare_mob_drop(horse.get_position(),Item_Stack{horse.barding(),1},publish)||!publish)return;
    horse.clear_barding();
    publish();
}
void drop_pending_pack(Horse& horse,Dropped_Item_Manager& drops) {
    const auto& cargo=horse.pack_cargo();
    if(!horse.is_dying()||!cargo||cargo->slots.size()!=Block_Entity_Slots::pack_donkey)return;
    try {
        // The chest and every stack publish together or remain in the dead
        // animal's persistent escrow. No transient second owner on failure.
        std::array<Item_Stack,Block_Entity_Slots::pack_donkey+1> items{};
        items[0]={Block_Types::Chest,1};
        std::copy(cargo->slots.begin(),cargo->slots.end(),items.begin()+1);
        std::function<void()> publish;
        if(!drops.prepare_mob_rewards(horse.get_position(),items,0,publish)||!publish)return;
        horse.clear_pack_cargo();
        publish();
    }catch(const std::bad_alloc&){}
}
Record wild_record(const Pig& m){
    auto r=common_wild(m,Group::Pig);r.yaw=m.wild_yaw();r.breeding=m.breeding();r.leash=m.leash;
    if(m.saddled()){
        r.pig_saddle=m.is_dying()?Pig_Saddle::Pending_Drop:Pig_Saddle::Worn;
        if(m.is_dying())r.hp=0.f;
    }
    return r;
}
Record wild_record(const Passive_Animal& m){auto r=common_wild(m,Group::Passive);r.kind=unsigned(m.kind());r.yaw=m.wild_yaw();r.breeding=m.breeding();r.wool=m.has_wool();r.fleece_color=m.fleece_color();r.wool_timer=m.wool_time();r.egg_timer=m.egg_time();r.leash=m.leash;r.compound_id=m.raid_id();return r;}
Record wild_record(const Horse& m){auto r=common_wild(m,Group::Horse);r.kind=unsigned(m.equine_kind());r.yaw=m.get_yaw_degrees();r.breeding=m.breeding();r.last_food=unsigned(m.get_last_food());r.parent_a=unsigned(m.get_parent_food_a());r.parent_b=unsigned(m.get_parent_food_b());return r;}
Record wild_record(const Hostile_Mob& m){auto r=common_wild(m,Group::Hostile);r.kind=unsigned(m.kind());r.tier=m.slime_tier();r.yaw=m.wild_yaw();r.skeleton_rest=uint8_t(m.saved_skeleton_rest());r.compound_id=m.compound_id();
    if (const Mob_Equipment* eq = m.equipment()) Wild_Mob_Save::capture_equipment(r,*eq);
    return r;}
Record wild_record(const Aquatic::Creature& m){auto r=common_wild(m,Group::Fauna);r.kind=unsigned(m.kind);r.yaw=m.yaw;r.pet=m.pet;r.trusted=m.trusted;return r;}
}

namespace {
    // Группы мобов с разными правилами появления.
    enum class Spawn_Group { Animal, Horse, Hostile };

    // Биомы, где появляются мобы. Вода, небо, солнечные острова и подземелья исключены: мобы
    // появляются только на земле. Список правится здесь.
    bool biome_allows(Spawn_Group group, Biome_Id biome) {
        switch (group) {
            case Spawn_Group::Animal:
                switch (biome) {
                    case Biome_Id::Plains:
                    case Biome_Id::Forest:
                    case Biome_Id::Birch_Forest:
                    case Biome_Id::Taiga:
                    case Biome_Id::Jungle:
                    case Biome_Id::Savanna:
                    case Biome_Id::Steppe:
                    case Biome_Id::Temperate_Rainforest:
                    case Biome_Id::Swamp:
                    case Biome_Id::Mangrove_Swamp:
                    case Biome_Id::Cherry_Grove:
                    case Biome_Id::Beech_Forest:
                    case Biome_Id::Aspen_Grove:
                    case Biome_Id::Meadow:
                    case Biome_Id::Shrubland:
                    case Biome_Id::Snowy_Taiga:
                    case Biome_Id::Alpine_Meadow:
                    case Biome_Id::Mushroom_Fields:
                    case Biome_Id::Badlands:
                    case Biome_Id::Cold_Desert:
                        return true;
                    default:
                        return false;
                }
            case Spawn_Group::Horse:
                return biome == Biome_Id::Plains || biome == Biome_Id::Steppe ||
                       biome == Biome_Id::Savanna || biome == Biome_Id::Meadow ||
                       biome == Biome_Id::Shrubland;
            case Spawn_Group::Hostile:
                switch (biome) {
                    case Biome_Id::Ocean:
                    case Biome_Id::Shallow_Water:
                    case Biome_Id::Cold_Ocean:
                    case Biome_Id::Warm_Ocean:
                    case Biome_Id::Coral_Reef:
                    case Biome_Id::Sky:
                    case Biome_Id::Solar:
                    case Biome_Id::Underground:
                    case Biome_Id::Deep_Underground:
                    case Biome_Id::Flooded_Underground:
                        return false;
                    default:
                        return true;
                }
        }
        return false;
    }

    // Точка на поверхности земли в кольце [rmin, rmax] вокруг center. Нужны: твёрдый блок
    // (для животных и лошадей — трава), два свободных блока над ним не в воде и подходящий биом.
    // Незагруженный чанк, вода, неподходящий биом — пустой результат, попробуем в другой раз.
    struct Ground_Spawn_Site {Biome_Id biome=Biome_Id::Plains;int terrain_y=0;};
    std::optional<glm::vec3> find_ground_spawn(const glm::vec3& center, float rmin, float rmax,
                                               Spawn_Group group, bool grass_only, float height_above_ground,
                                               Chunk_Manager& chunks, std::mt19937& rng, Ground_Spawn_Site* site=nullptr) {
        std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
        std::uniform_real_distribution<float> radius_dist(rmin, rmax);
        const float angle = angle_dist(rng);
        const float radius = radius_dist(rng);
        const float x = center.x + std::cos(angle) * radius;
        const float z = center.z + std::sin(angle) * radius;

        const int bx = static_cast<int>(std::floor(x));
        const int bz = static_cast<int>(std::floor(z));
        const int player_y = static_cast<int>(std::floor(center.y));
        const World_Generator* generator = chunks.world_generator();
        int surface_y;
        { OC_ZONE("Mob spawn::surface height");
          surface_y = generator ? generator->get_height(bx, bz) : player_y; }
        // При полёте ищем поверхность, если она далеко ниже игрока.
        const int search_y = surface_y < player_y - 24 ? surface_y : player_y;
        const int top = std::min(Config::world_max_y - 2, search_y + 12);
        const int bottom = std::max(Config::world_min_y, search_y - 24);
        for (int y = top; y >= bottom; --y) {
            const auto chunk = chunks.get_chunk_coords_for_world(bx, y, bz);
            const auto head_chunk = chunks.get_chunk_coords_for_world(bx, y + 2, bz);
            if (!chunks.is_chunk_loaded(chunk.x, chunk.y, chunk.z) ||
                !chunks.is_chunk_loaded(head_chunk.x, head_chunk.y, head_chunk.z)) continue;
            const Block_Types ground = chunks.get_block_world(bx, y, bz);
            if (grass_only ? ground != Block_Types::Grass : !get_block_props(ground).is_solid) continue;
            const Block_Properties& above1 = get_block_props(chunks.get_block_world(bx, y + 1, bz));
            const Block_Properties& above2 = get_block_props(chunks.get_block_world(bx, y + 2, bz));
            if (above1.is_solid || above2.is_solid ||
                above1.state == Block_State::Liquid || above2.state == Block_State::Liquid) continue;
            { OC_ZONE("Mob spawn::biome");
              const auto biome = generator ? generator->try_biome_id(bx, y, bz)
                                           : std::optional<Biome_Id>{Biome_Id::Plains};
              if (!biome) {
                  // A cold cave region may take hundreds of milliseconds. Prepare it on
                  // the generation workers and retry naturally on a later spawn attempt.
                  chunks.request_generation_region(chunk.x, chunk.z);
                  return std::nullopt;
              }
              if (!biome_allows(group, *biome)) return std::nullopt;
              if(site)*site={*biome,surface_y}; }
            const glm::vec3 position(x, static_cast<float>(y) + height_above_ground, z);
            // Не создавать животных там, где они сразу уснут из-за высоты игрока.
            if (group != Spawn_Group::Hostile && std::abs(position.y - center.y) > 96.f) return std::nullopt;
            return position;
        }
        return std::nullopt;
    }

    // Сколько раз за один вызов пробуем найти место (каждая проба — поиск по столбу и биому).
    constexpr int k_spawn_attempts = 4;

    // Пересечение луча с AABB (slab-метод). Возвращает расстояние до входа в коробку или -1.
    float ray_aabb_distance(const glm::vec3& origin, const glm::vec3& dir,
                            const glm::vec3& box_min, const glm::vec3& box_max, float max_distance) {
        float t_min = 0.0f;
        float t_max = max_distance;
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(dir[axis]) < 1e-6f) {
                if (origin[axis] < box_min[axis] || origin[axis] > box_max[axis]) return -1.0f;
                continue;
            }
            float t1 = (box_min[axis] - origin[axis]) / dir[axis];
            float t2 = (box_max[axis] - origin[axis]) / dir[axis];
            if (t1 > t2) std::swap(t1, t2);
            t_min = std::max(t_min, t1);
            t_max = std::min(t_max, t2);
            if (t_min > t_max) return -1.0f;
        }
        return t_min;
    }

    // Видно ли точку to из точки from: луч не должен пересекать непрозрачные блоки.
    // Exact crossed-cell traversal; no procedural fallback on missing chunks.
    bool has_line_of_sight(const Chunk_Manager& chunks, const glm::vec3& from, const glm::vec3& to) {
        glm::ivec3 section{0}; const Chunk* resident=nullptr; bool initialized=false;
        return Mob_Vision::clear({from.x,from.y,from.z},{to.x,to.y,to.z},[&](int x,int y,int z){
            if(y<Config::world_min_y || y>Config::world_max_y) return true;
            const auto key=chunks.get_chunk_coords_for_world(x,y,z);
            if(!initialized || key!=section) {section=key;resident=chunks.get_chunk(key.x,key.y,key.z);initialized=true;}
            if(!resident) return true;
            return get_block_props(resident->get_block(x-key.x*Config::chunk_size,y-key.y*Config::chunk_height,z-key.z*Config::chunk_size)).is_solid;
        });
    }
    // Общая логика размножения для любого вида (Pig/Passive_Animal/Horse имеют breeding(), get_position(),
    // seek_towards() и is_dying()/kill()). Возвращает пары, у которых родился детёныш.
    template <class Animal>
    std::vector<std::pair<Animal*, Animal*>> find_breeding_pairs(std::vector<std::unique_ptr<Animal>>& animals,const glm::vec3* active_center=nullptr,const Animal* ignored=nullptr) {
        std::vector<std::pair<Animal*, Animal*>> born;
        Mob_Spatial_Bins lovers;
        auto active=[&](const Animal& a){if(&a==ignored||a.is_dying()||!a.breeding().in_love())return false;if(!active_center)return true;const auto d=a.get_position()-*active_center;return glm::dot(d,d)<=72.f*72.f;};
        for(size_t i=0;i<animals.size();++i)if(active(*animals[i])){const auto p=animals[i]->get_position();lovers.add(p.x,p.z,i);}
        lovers.finish();
        for (size_t i = 0; i < animals.size(); ++i) {
            Animal& a = *animals[i];
            if (!active(a)) continue;

            // Ближайший влюблённый партнёр того же вида в радиусе поиска.
            Animal* partner = nullptr;
            float best = Config::animal_breed_search_radius;
            lovers.visit(a.get_position().x,a.get_position().z,Config::animal_breed_search_radius,[&](size_t j){
                if (i == j) return false;
                Animal& b = *animals[j];
                if constexpr(std::is_same_v<Animal,Horse>)
                    if(!Equine::offspring(a.breeding_parent(),b.breeding_parent()))return false;
                const float d = glm::length(glm::vec2(b.get_position().x - a.get_position().x,
                                                      b.get_position().z - a.get_position().z));
                if (d < best) { best = d; partner = &b; }
                return false;
            });
            if (!partner) continue;

            a.seek_towards(partner->get_position());
            // Пара считается один раз (индекс i < индекса партнёра).
            if (best < 1.6f && std::less<Animal*>{}(&a,partner)) born.emplace_back(&a, partner);
        }
        return born;
    }
bool web_region_resident(const glm::vec3& p,const Chunk_Manager& chunks) {
    const auto lo=glm::ivec3(glm::floor(p+glm::vec3(-1.06f,0,-1.06f)));
    const auto hi=glm::ivec3(glm::floor(p+glm::vec3(1.06f,2.09f,1.06f)));
    const auto a=chunks.get_chunk_coords_for_world(lo.x,lo.y,lo.z);
    const auto b=chunks.get_chunk_coords_for_world(hi.x,hi.y,hi.z);
    for(int y=a.y;y<=b.y;++y)for(int z=a.z;z<=b.z;++z)for(int x=a.x;x<=b.x;++x)
        if(!chunks.is_chunk_loaded(x,y,z))return false;
    return true;
}

    int index_of(Passive_Kind kind) { return static_cast<int>(kind); }
    int index_of(Hostile_Kind kind) { return static_cast<int>(kind); }
}

// --- Жизненный цикл ---------------------------------------------------------------------------

void Mobs_Update::clear() {
    m_village_watch={};m_village_watch_ready=false;m_village_watch_probe=0;
    m_marsh_huts.clear();m_marsh_huts_ready=false;m_marsh_hut_probe=0;
    m_target_cold=nullptr;m_cold_families.clear();
    open_storm_raid(false,0,{});
    m_sleeping_wild.clear();m_wild_restore_grace=0;open_web_riders(false,0,-1);open_bird_raids(false,0,-1);
    m_aquatic.clear(); m_ridden_slime=nullptr; m_target_aquatic=nullptr; m_aquatic_spawn_ticks=0; m_aquatic_kind_cursor=0; m_reef_restock_ticks=0; m_reef_pressure_ticks=0; m_aquatic_school=0; m_pet_tick=0; m_pet_catch_cursor=0; m_fauna_positions.clear();m_fauna_bins.clear();
    m_navigation.clear();
    m_solar_blast_proposer=nullptr;
    m_rift_watch_victory=false;
    m_bosses.clear();
    m_knights.clear();
    m_target_boss = nullptr;
    m_target_knight = nullptr;
    m_pigs.clear();
    m_cows.clear();
    m_sheep.clear();
    m_chickens.clear();
    release_caravan_from(0);
    m_horses.clear();
    m_hostiles.clear();
    m_ridden_horse = nullptr;
    m_ridden_pig = nullptr;
    m_ride_input = Horse_Ride_Input{};
    m_dismount_requested = false;
    m_herd_update_timer = 0.0f;
    m_horse_herd_timer = 0.0f;
    m_target_kind = Target_Kind::None;
    m_target_boss_part = -1;
    m_target_pig = nullptr;
    m_target_passive = nullptr;
    m_target_horse = nullptr;
    m_target_hostile = nullptr;
    m_target_boss = nullptr;
    m_target_knight = nullptr;
}

void Mobs_Update::shutdown() {
    clear();
    // Mob::load() кэширует Mob_Model в статической мапе. Очистка списков не убивает модель, пока
    // жив кэш, поэтому кэш сбрасывается здесь, пока GL-контекст ещё жив (см. Mob.h::clear_model_cache).
    Mob::clear_model_cache();
}

void Mobs_Update::reset_timers() {
    m_attack_cooldown = 0;
    m_pig_respawn_cooldown = 0.0f;
    m_passive_respawn_cooldown = {};
    m_hostile_respawn_cooldown.fill(0.f);
    m_dungeon_spawner_ticks=0;
    m_cave_skeleton_ticks=0;
    m_nether_watch_probe=0; m_nether_restock={};
    m_horse_respawn_cooldown = 0.0f;
}

void Mobs_Update::set_hostiles_enabled(bool enabled) {
    m_hostiles_enabled = enabled;
    if (!enabled) {
        m_storm_omen.reset();
        for(auto& bird:m_chickens)if(bird->raid_id())unlink_bird_raid(bird->raid_id(),"hostiles disabled");
        m_sleeping_wild.clear_compounds(Wild_Mob_Save::Compound_Family::Bird);
        m_sleeping_wild.remove_if([](const Record& r){return Wild_Mob_Save::hostile_record(r);});
        std::erase_if(m_hostiles,[&](const auto& actor){
            return !actor->marsh_home()||sleep_marsh_resident(*actor);
        });
        m_target_hostile = nullptr;
        if (m_target_kind == Target_Kind::Hostile) m_target_kind = Target_Kind::None;
    }
}

std::vector<std::unique_ptr<Passive_Animal>>& Mobs_Update::passive_list(Passive_Kind kind) {
    return kind == Passive_Kind::Chicken ? m_chickens : kind == Passive_Kind::Sheep ? m_sheep : m_cows;
}

// --- Тики ------------------------------------------------------------------------------------

void Mobs_Update::set_celestial_reward(Boss& boss,bool player_credit,bool award_xp) {
    const bool sun=boss.kind()==Boss_Kind::Sun_Princess;
    const bool moon=boss.kind()==Boss_Kind::Moon_Princess;
    if (!sun&&!moon) {
        if (player_credit) m_celestial_progress.note_player_win(false,false);
        return;
    }
    if (boss.pending_reward()) return;
    static thread_local std::mt19937 reward_rng{std::random_device{}()};
    const auto roll=[](int lo,int hi){return std::uniform_int_distribution<int>(lo,hi)(reward_rng);};
    Boss::Reward_Plan plan;
    if (sun) {
        plan.items[plan.count++]={Celestial_Progress::halo,1};
    } else {
        const bool both=boss.moon_prior_sun().value_or(m_celestial_progress.sun_defeated);
        const bool amulet=both||roll(1,100)<=5+2*int(m_celestial_progress.other_wins);
        if (both||!amulet||roll(1,2)==1) plan.items[plan.count++]={Celestial_Progress::mantle,1};
        if (amulet) plan.items[plan.count++]={Celestial_Progress::amulet,1};
    }
    if (award_xp) plan.xp=roll(30,50);
    boss.pending_reward()=std::move(plan);
    if (player_credit) m_celestial_progress.note_player_win(sun,moon);
    else if (sun) m_celestial_progress.sun_defeated=true;
}

void Mobs_Update::publish_celestial_rewards(Dropped_Item_Manager& drops) {
    for (auto& boss:m_bosses) {
        auto& plan=boss->pending_reward();
        if (!plan||!boss->death_loot_ready()) continue;
        std::function<void()> publish;
        if (!drops.prepare_mob_rewards(boss->get_position(),{plan->items.data(),plan->count},plan->xp,publish))
            continue; // До следующего тика или снимка план остаётся у босса.
        publish();
        plan.reset();
    }
}
void Mobs_Update::confirm_solar_blast() noexcept {
    if (m_solar_blast_proposer) m_solar_blast_proposer->confirm_solar_blast();
    m_solar_blast_proposer=nullptr;
}

Mob_Result Mobs_Update::update_tick(float dt, const Mob_Player_View& player, Chunk_Manager& chunks, Dropped_Item_Manager& drops) {
    Mob_Result result;
    m_solar_blast_proposer=nullptr;
    m_spawn_radius = std::clamp(player.spawn_radius,1.f,96.f); // local wild simulation, independent of visual distance
    m_difficulty = player.difficulty;
    m_night = player.night;
    const float limit = m_spawn_radius * 1.5f;
    const auto far = [&](const auto& mob) {
        const auto p=mob->get_position();const auto d=p-player.position;
        if(d.x*d.x+d.z*d.z>limit*limit||std::abs(d.y)>128.f)return true;
        return !aquatic_block(chunks,int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z))).has_value();
    };
    // Сброс прицела до удаления объектов, на которые он может указывать.
    m_target_kind = Target_Kind::None;
    m_target_boss_part = -1;
    m_target_pig = nullptr; m_target_passive = nullptr;
    m_target_horse = nullptr; m_target_hostile = nullptr;
    const auto prune = [&](auto& list) {
        std::erase_if(list,[&](const auto& mob){if(!far(mob)||(mob->is_dying()&&mob->leash))return false;if(!mob->is_dying())m_sleeping_wild.add(wild_record(*mob));return true;});
    };
    std::erase_if(m_pigs,[&](const auto& pig){
        if(pig.get()==m_ridden_pig||!far(pig))return false;
        if(pig->is_dying()&&pig->leash&&!pig->saddled())return false; // existing lead owner
        try{
            if(!pig->is_dying()||pig->saddled()){
                const auto r=wild_record(*pig);
                if(!Wild_Mob_Save::valid(r))return false;
                m_sleeping_wild.add(r);
            }
        }catch(const std::bad_alloc&){return false;}
        return true;
    });
    prune(m_cows); prune(m_sheep);
    reap_bird_raids();
    if(m_bird_raids)sleep_bird_raid(player.position,limit,chunks);
    std::erase_if(m_chickens,[&](const auto& bird){
        if(bird->raid_id()||!far(bird)||(bird->is_dying()&&bird->leash))return false;
        if(!bird->is_dying())m_sleeping_wild.add(wild_record(*bird));return true;
    });
    // Drop borrowed attachment state before accepting its record for hibernation.
    reap_web_riders();
    if(m_web_riders){
        for(std::size_t i=0;i<m_hostiles.size();++i){
            const auto& mount=m_hostiles[i];
            if(!mount->compound_id()||mount->kind()!=Hostile_Kind::Spider)continue;
            const auto id=mount->compound_id();
            for(std::size_t j=0;j<m_hostiles.size();++j){
                const auto& rider=m_hostiles[j];
                if(rider->compound_id()!=id||rider->kind()!=Hostile_Kind::Skeleton)continue;
                if(!far(mount)&&!far(rider)&&web_region_resident(mount->get_position(),chunks))break;
                try{
                    if(m_sleeping_wild.add_compound_pair(wild_record(*mount),wild_record(*rider))){
                        if(std::getenv("OPTICRAFT_WEB_RIDER_TRACE"))try{
                            LOG_INFO("[WebRider] Sleep id="+std::to_string(id));
                        }catch(...){}
                        m_hostiles.erase(m_hostiles.begin()+std::max(i,j));
                        m_hostiles.erase(m_hostiles.begin()+std::min(i,j));
                    }
                }catch(const std::bad_alloc&){}
                // The gameplay admission cap is one linked encounter.
                break;
            }
            break;
        }
    }
    // Pending slime offspring must not disappear on ordinary streaming eviction.
    std::erase_if(m_hostiles,[&](const auto& mob){
        if(mob->village_rally())return false; // separately owned, never converted into ambient sleepers
        if(const auto home=mob->marsh_home()){
            const auto p=glm::ivec3(glm::floor(mob->get_position()));
            if(!m_hostiles_enabled||
               Marsh_Hut::horizontal_squared(Marsh_Hut::feet(*home),player.position)>
                    Marsh_Hut::sleep_radius*Marsh_Hut::sleep_radius||
               std::abs(player.position.y-float(home->y))>48.f||
               !aquatic_block(chunks,p.x,p.y,p.z))
                return sleep_marsh_resident(*mob);
            return false;
        }
        if(mob->compound_id()||!far(mob))return false;
        if(mob->splits_on_death()){
            if(!mob->is_removable())return false;
            auto r=Wild_Mob_Save::pending_split(mob->get_position(),mob->slime_tier());
            if(!Wild_Mob_Save::valid(r))return false;
            try {m_sleeping_wild.add(std::move(r));} catch(const std::bad_alloc&){return false;}
            return true;
        }
        // Do not unwind erase_if after moving previously accepted owners.
        try {if(!mob->is_dying())m_sleeping_wild.add(wild_record(*mob));}
        catch(const std::bad_alloc&){return false;}
        return true;
    });
    { OC_ZONE("Mobs tick::navigation snapshots"); m_navigation.tick(chunks,player.position); }
    m_horses.erase(std::remove_if(m_horses.begin(), m_horses.end(),
        [&](const auto& horse) { if(horse.get()==m_ridden_horse||horse->is_tamed()||!far(horse))return false; if(!horse->is_dying())m_sleeping_wild.add(wild_record(*horse));return true; }), m_horses.end());
    m_target_aquatic=nullptr;m_target_cold=nullptr;
    if(m_wild_restore_grace)--m_wild_restore_grace;
    { OC_ZONE("Mobs tick::wake wild"); wake_wild(player,chunks,drops); }
    // Hibernation and wake-up above compact/append to m_hostiles. The
    // previous tick's indices (including the horse phase's spider-only
    // view) cannot be consumed by aquatic/pet threat queries.
    rebuild_mob_bins(m_hostile_bins,m_hostiles,[](const auto&){return true;});
    { OC_ZONE("Mobs tick::aquatic"); update_aquatic(dt,player,chunks,result,drops); }
    if(m_storm_raid)update_storm_raid(dt,player,chunks,result);
    { OC_ZONE("Mobs tick::hostiles"); update_hostiles(dt,player,chunks,drops,result); }
    if(m_cold_families.enabled())
        m_cold_families.tick(dt,player,chunks,result,remaining_wild_spawn_slots()>=2);
    if (!m_knights.empty()) {
        OC_ZONE("Mobs tick::knights");
        Knight_Player_View knight_view;
        knight_view.position = player.position;
        knight_view.velocity = player.velocity;
        knight_view.forward = player.forward;
        knight_view.eye_height = player.eye_height;
        knight_view.body_height = player.body_height;
        knight_view.alive = player.alive;
        knight_view.visibility_factor = player.visibility_factor;
        knight_view.armor=player.armor;
        for (auto& knight : m_knights) {
            const auto prev=knight->get_state();const auto oldPhase=knight->get_phase();
            const auto r=knight->update(dt,knight_view,chunks,&m_navigation);
            result.add_player_hit(Celestial_Progress::incoming_damage(r.player_damage,player.horizontal_speed,
                Config::player_move_speed*Config::player_sprint_speed_multiplier),r.contact_source);
            if(knight->get_state()!=prev){auto state=knight->get_state();if(state==Knight_State::Windup)result.sound(Audio::Sound::Metal,knight->get_position(),.95f,3);
                else if(state==Knight_State::Attacking||state==Knight_State::Jumping)result.sound(Audio::Sound::Throw,knight->get_position(),.95f,3);
                else if(state==Knight_State::Recovery&&prev==Knight_State::Jumping)result.sound(Audio::Sound::Boom,knight->get_position(),.85f,3);}
            if(oldPhase!=knight->get_phase())result.sound(Audio::Sound::Colossus,knight->get_position(),1.f,4);
        }
        m_knights.erase(std::remove_if(m_knights.begin(), m_knights.end(),
                           [this](const std::unique_ptr<Knight_Ai>& knight) {
                               if (!knight->is_removable()) return false;
                               if (m_target_knight == knight.get()) {
                                   m_target_knight = nullptr;
                                   if (m_target_kind == Target_Kind::Knight) m_target_kind = Target_Kind::None;
                               }
                               return true;
                           }),
                        m_knights.end());
    }
    if (!m_bosses.empty()) {
        OC_ZONE("Mobs tick::bosses");
        Boss_Player_View boss_view;
        boss_view.position = player.position;
        boss_view.forward = player.forward;
        boss_view.alive = player.alive;
        boss_view.body_height = player.body_height;
        boss_view.visibility_factor = player.visibility_factor;
        boss_view.armor=player.armor;
        boss_view.eye_height=player.eye_height;
        boss_view.night=player.night;
        boss_view.wears_moon_amulet=player.wears_moon_amulet;
        boss_view.prior_sun_defeated=m_celestial_progress.sun_defeated;
        for (auto& boss : m_bosses) {
            if (boss->is_dying() && boss->kind()==Boss_Kind::Moon_Princess &&
                !boss->death_loot_ready()) {
                // После загрузки чанки приходят асинхронно. Незагруженную
                // землю нельзя считать пустотой и пролетать сквозь неё.
                const glm::ivec3 cell=glm::floor(boss->get_position());
                const int bottom=std::max(Config::world_min_y,cell.y-3);
                if (cell.y>=Config::world_min_y && cell.y<=Config::world_max_y &&
                    (!Environment_Damage::resident_block(chunks,cell.x,cell.y,cell.z) ||
                     !Environment_Damage::resident_block(chunks,cell.x,bottom,cell.z))) continue;
            }
            const auto before=boss->rift_watch_tell();
            const auto r=boss->update(dt,boss_view,&chunks,&m_navigation);
            if(const auto mark=boss->rift_watch_tell();mark&&(!before||mark->impact!=before->impact)){
                result.sound(mark->impact?Audio::Sound::Boom:Audio::Sound::Crystal,mark->center,.70f,3);
                if(std::getenv("OPTICRAFT_CMDFILE"))try{
                    LOG_INFO(mark->impact?(r.player_damage>0?"[Rift Watch] Impact hit":"[Rift Watch] Impact avoided"):"[Rift Watch] Warning");
                }catch(const std::bad_alloc&){}
            }
            result.add_player_hit(Celestial_Progress::incoming_damage(r.player_damage,player.horizontal_speed,
                Config::player_move_speed*Config::player_sprint_speed_multiplier),r.contact_source);
            if (r.sun_fire_impact&&result.sun_fire_count<result.sun_fire_impacts.size())
                result.sun_fire_impacts[result.sun_fire_count++]=*r.sun_fire_impact;
            if (const auto& blast=r.solar_death_blast) {
                const auto& center=blast->center;
                if (Environment_Damage::resident_block(chunks,center.x,center.y,center.z)) {
                    result.solar_death_blast=blast;
                    m_solar_blast_proposer=boss.get();
                    boss_view.allow_solar_blast=false;
                }
            }
            if(r.player_damage>0)result.sound(Audio::Sound::Boom,boss->get_position(),.85f,3);
        }
        publish_celestial_rewards(drops);
        m_bosses.erase(std::remove_if(m_bosses.begin(), m_bosses.end(),
                       [this](const std::unique_ptr<Boss>& boss) {
                           if (!boss->is_removable()||boss->pending_reward()) return false;
                           if (m_target_boss == boss.get()) {
                               m_target_boss = nullptr;
                               if (m_target_kind == Target_Kind::Boss) m_target_kind = Target_Kind::None;
                           }
                           return true;
                       }),
                       m_bosses.end());
    }
    const auto update_leads=[&](auto& list){for(auto& mob:list){
        if(!mob->leash)continue;
        using Mode=Animal_Lead::Mode;
        const auto p=mob->get_position();
        glm::vec3 goal=player.position;
        bool broken=mob->is_dying()||(mob->leash.mode==Mode::Held&&!player.alive);
        if(!broken&&mob->leash.mode==Mode::Fence){
            const auto a=mob->leash.anchor;
            const auto type=aquatic_block(chunks,a.x,a.y,a.z);
            if(!type){mob->lead_goal(p);continue;}
            broken=get_block_props(*type).shape!=Block_Shape::Fence;
            goal=Animal_Lead::post(a)-glm::vec3(0,.7f,0);
        }
        if(broken||Animal_Lead::snapped(p,goal)){
            if(release_lead(mob->leash,p,drops))mob->lead_goal({});
        }else mob->lead_goal(goal);
    }};
    update_leads(m_pigs);update_leads(m_cows);update_leads(m_sheep);update_leads(m_chickens);
    m_pig_respawn_cooldown = std::max(0.0f, m_pig_respawn_cooldown - dt);
    { OC_ZONE("Mobs tick::spawn pigs"); if(player.overworld&&!m_wild_restore_grace)spawn_missing_pigs(player.position, chunks); }
    { OC_ZONE("Mobs tick::update pigs");
        Tick::parallel_for(m_pigs.size(), 8, [&](std::size_t i) {
            if(m_pigs[i].get()!=m_ridden_pig)m_pigs[i]->update(dt, chunks, &m_navigation);
        });
    }

    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep, Passive_Kind::Chicken}) {
        const int i = index_of(kind);
        m_passive_respawn_cooldown[i] = std::max(0.0f, m_passive_respawn_cooldown[i] - dt);
        { OC_ZONE("Mobs tick::spawn passive"); if(player.overworld&&!m_wild_restore_grace)spawn_missing_passive(kind, player.position, chunks); }
        { OC_ZONE("Mobs tick::update passive");
            auto& animals = passive_list(kind);
            Tick::parallel_for(animals.size(), 8, [&](std::size_t index) { animals[index]->update(dt, chunks, &m_navigation); });
        }
}

    // The movement jobs above have finished. Block edits and ownership of
    // a grass patch are committed in order, never on the worker threads.
    for(auto& sheep:m_sheep)if(sheep->tick_grazing(dt,chunks))
        result.sound(Audio::Sound::Eat,sheep->get_position(),.48f,1);

    for(auto& chicken:m_chickens) if(chicken->egg_ready()) {
        std::function<void()> publish;
        if (!drops.prepare_mob_drop(chicken->get_position(),Item_Stack{Block_Types::Egg,1},publish)) continue;
        publish();
        chicken->commit_egg();
        result.sound(Audio::Sound::Chicken,chicken->get_position(),.6f,1);
    }
    { OC_ZONE("Mobs tick::herds"); update_herds(dt); }
    { OC_ZONE("Mobs tick::breeding"); update_breeding(player.position,chunks); }

    // Убитые животные исчезают, когда доиграна анимация падения (мясо выпало ещё в момент удара).
    for(auto& pig:m_pigs)
        if(pig->is_dying()&&pig->saddled()&&publish_pig_saddle(pig->get_position(),nullptr,drops))
            pig->set_saddled(false);
    std::erase_if(m_pigs,[&](const auto& pig){
        return pig.get()!=m_ridden_pig&&pig->is_removable()&&!pig->leash&&!pig->saddled();
    });

    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep, Passive_Kind::Chicken}) {
        auto& list = passive_list(kind);
        list.erase(std::remove_if(list.begin(), list.end(),
        [](const std::unique_ptr<Passive_Animal>& animal) { return animal->is_removable()&&!animal->leash; }),
        list.end());
    }
    return result;
}

// --- Враги -----------------------------------------------------------------------------------

void Mobs_Update::update_hostiles(float dt, const Mob_Player_View& player, Chunk_Manager& chunks,Dropped_Item_Manager& drops,Mob_Result& result) {
    OC_ZONE("Mobs::update_hostiles");
    const auto* worldgen=chunks.world_generator();
    const bool nether=worldgen && worldgen->get_dimension_id()==Dimension_Id::Nether;
    if(m_marsh_huts_ready)update_marsh_hut(player,chunks);
    for(auto& ticks:m_nether_restock)if(ticks)--ticks;
    if(m_nether_watch_probe)--m_nether_watch_probe;
    if(nether&&m_hostiles_enabled&&player.alive&&!m_wild_restore_grace&&m_nether_watch_probe==0
       &&m_hostiles.size()<128u){
        using namespace Nether_Watch;
        m_nether_watch_probe=40;
        const auto p=glm::ivec3(glm::floor(player.position));
        if(const auto watch=worldgen->nether_watch_origin(p.x,p.y,p.z)){
            const auto posts=watch->second?bastion:citadel;
            for(unsigned index=0;index<posts.size();++index){
                const auto& post=posts[index];const auto at=watch->first+post.offset;
                const auto position=feet(at);
                const auto kind=post.ranged?Hostile_Kind::EchoWailer:Hostile_Kind::Emberback;
                bool occupied=false;
                Hostile_Mob* incumbent=nullptr;
                float nearest=32.f;
                for(auto& foe:m_hostiles){
                    if(foe->is_dying()||foe->kind()!=kind)continue;
                    if(foe->watch_post()){
                        if(glm::distance(*foe->watch_post(),position)<.5f){occupied=true;break;}
                    }else if(in_bounds(position,foe->get_position(),pursuit)){
                        const float d=glm::distance(position,foe->get_position());
                        if(d<nearest){nearest=d;incumbent=foe.get();}
                    }
                }
                if(occupied||m_nether_restock[index])continue;
                // Wild records do not contain runtime patrol metadata.
                // Reattach the nearest restored occupant rather than creating another.
                if(incumbent){incumbent->set_watch_post(position);continue;}
                const auto delta=position-player.position;
                const float d2=glm::dot(delta,delta);
                if(d2<9.f*9.f||d2>42.f*42.f)continue;
                const auto support=aquatic_block(chunks,at.x,at.y-1,at.z);
                if(!support||*support!=floor(watch->second))continue;
                // Keep the original hall geometry. Stand only where the
                // current (possibly player-edited) resident chunk permits.
                auto mob=std::make_unique<Hostile_Mob>(kind,hostile_stats(kind).label,position,2,false);
                mob->set_watch_post(position);
                const auto body=Liquid_Physics::sample(chunks,position,mob->stats().height);
                if(!mob->fits_at(position,chunks)||body.body_in_liquid||body.head_in_liquid||!mob->load_model())continue;
                const bool overlap=std::any_of(m_hostiles.begin(),m_hostiles.end(),[&](const auto& foe){
                    return !foe->is_dying()&&glm::distance(foe->get_position(),position)<1.55f;
                });
                if(!overlap)m_hostiles.push_back(std::move(mob));
            }
        }
    }
    for (unsigned index=0;index<unsigned(Hostile_Kind::Count);++index) {
        if(!Wild_Mob_Save::valid_hostile_kind(index)||index==Wild_Mob_Save::heathwatch_weaver_kind_id||
           index==Wild_Mob_Save::stone_borer_kind_id)continue;
        const auto kind=Hostile_Kind(index);
        m_hostile_respawn_cooldown[index] = std::max(0.0f, m_hostile_respawn_cooldown[index] - dt);
        // Native Nether species only occur there; older Overworld mobs remain available
        // in the Overworld and to commands/spawners, but no longer fill Nether biomes.
        const bool natural=kind!=Hostile_Kind::DuneWorn&&kind!=Hostile_Kind::RimeArcher&&kind!=Hostile_Kind::MineSpinner&&kind!=Hostile_Kind::EmberScrapper&&kind!=Hostile_Kind::StormRider &&
            (nether ? Nether_Fauna::is_native(kind) : (!Nether_Fauna::is_native(kind) &&
                                     (player.overworld || kind<Hostile_Kind::SporeCrawler)));
        if (!m_wild_restore_grace && m_hostiles_enabled && natural) {
            OC_ZONE("Mobs tick::spawn hostiles");
            spawn_missing_hostiles(kind, player.position, chunks, player.sky_brightness, player.night_light_floor);
        }
    }
    // Рунические клетки просматриваем редко и только около игрока. Нет обхода всех
    // блоков мира, нет обращений к выгруженным чанкам и отдельного потока спавнеров.
    if (m_hostiles_enabled && player.overworld && !m_wild_restore_grace &&
        (++m_dungeon_spawner_ticks % 100u)==0u) {
        spawn_mine_spinner(player,chunks,result);
        if (const auto* generator=chunks.world_generator()) {
            const int px=int(std::floor(player.position.x)),pz=int(std::floor(player.position.z));
            auto sites=generator->nearby_dungeon_spawners(px,pz,26);
            const std::size_t dungeon_count=sites.size();
            if(generator->heathwatch_landmarks_enabled()&&m_hostiles.size()<128u){
                const auto guards=generator->nearby_heathwatch_spawners(px,int(std::floor(player.position.y)),pz,26);
                sites.insert(sites.end(),guards.begin(),guards.end());
            }
            for(std::size_t i=0;i<sites.size();++i) {
                const auto& site=sites[i];
                const bool heathwatch=i>=dungeon_count;
                if(heathwatch&&m_hostiles.size()>=128u)continue;
                const auto delta=player.position-glm::vec3(site);
                const float distance2=delta.x*delta.x+delta.z*delta.z;
                if(distance2<36.f || distance2>24.f*24.f || std::abs(delta.y)>14.f)continue;
                const auto key=chunks.get_chunk_coords_for_world(site.x,site.y,site.z);
                if(!chunks.is_chunk_loaded(key.x,key.y,key.z) ||
                   chunks.get_block_world(site.x,site.y,site.z)!=Block_Types::Dungeon_Spawner)continue;
                const unsigned limit=heathwatch?2u:4u;
                unsigned nearby=0;
                for(const auto& enemy:m_hostiles) {
                    if(enemy->is_dying())continue;
                    const auto d=enemy->get_position()-glm::vec3(site);
                    if(glm::dot(d,d)<10.f*10.f)++nearby;
                    if(nearby>=limit)break;
                }
                if(nearby>=limit)continue;
                if(heathwatch&&std::any_of(m_hostiles.begin(),m_hostiles.end(),[&](const auto& enemy){
                    const auto d=enemy->get_position()-glm::vec3(site);
                    return enemy->kind()==Hostile_Kind::HeathwatchWeaver&&!enemy->is_dying()&&glm::dot(d,d)<100.f;
                }))continue;
                constexpr std::array<glm::ivec3,4> offsets={
                    glm::ivec3{2,0,0},glm::ivec3{-2,0,0},glm::ivec3{0,0,2},glm::ivec3{0,0,-2}
                };
                const auto off=offsets[(m_dungeon_spawner_ticks/100u+unsigned(site.x^site.z))%offsets.size()];
                const glm::ivec3 feet=site+off;
                const auto c=chunks.get_chunk_coords_for_world(feet.x,feet.y,feet.z);
                if(!chunks.is_chunk_loaded(c.x,c.y,c.z))continue;
                const auto light=chunks.get_packed_light_world(feet.x,feet.y,feet.z);
                if((light&15u)>7u || ((light>>4)&15u)>7u)continue;
                const auto type=heathwatch?Hostile_Kind::HeathwatchWeaver:
                    (((m_dungeon_spawner_ticks/100u+unsigned(site.x))&1u)?Hostile_Kind::Zombie:Hostile_Kind::Skeleton);
                auto mob=std::make_unique<Hostile_Mob>(type,heathwatch?"Heathwatch Weaver":"Dungeon guardian",
                    glm::vec3(feet)+glm::vec3(.5f,.02f,.5f));
                if(!mob->fits_at(mob->get_position(),chunks))continue;
                if(heathwatch){
                    const auto support=aquatic_block(chunks,feet.x,feet.y-1,feet.z);
                    if(!support||!get_block_props(*support).is_solid)continue;
                    const auto water=Liquid_Physics::sample(chunks,mob->get_position(),mob->stats().height);
                    if(water.body_in_liquid||water.head_in_liquid)continue;
                    if(std::any_of(m_hostiles.begin(),m_hostiles.end(),[&](const auto& existing){
                        const auto d=existing->get_position()-mob->get_position();
                        return !existing->is_dying()&&glm::dot(d,d)<2.25f;
                    }))continue;
                }
                if(!mob->load_model())continue;
                if(type==Hostile_Kind::Skeleton&&!heathwatch){
                    const float yaw=float(unsigned(site.x^site.z)&3u)*90.f;
                    const auto rest=(unsigned(site.x)&2u)?Skeleton_Wake::Rest::Lying:Skeleton_Wake::Rest::Seated;
                    if(!mob->settle_skeleton(rest,yaw,chunks)&&rest==Skeleton_Wake::Rest::Lying)
                        mob->settle_skeleton(Skeleton_Wake::Rest::Seated,yaw,chunks);
                }
                if(heathwatch&&std::getenv("OPTICRAFT_CMDFILE"))
                    LOG_INFO("[Heathwatch] Weaver spawned "+std::to_string(feet.x)+" "+std::to_string(feet.y)+" "+std::to_string(feet.z));
                m_hostiles.push_back(std::move(mob));
            }
        }
    }
    // Small dedicated cave pass. General surface spawners deliberately
    // reject cave biomes, and may not read terrain from an absent chunk.
    if(m_hostiles_enabled&&player.overworld&&player.alive&&worldgen&&!m_wild_restore_grace&&
       (++m_cave_skeleton_ticks%100u)==0u&&m_hostiles.size()<128u){
        const auto foot=glm::ivec3(glm::floor(player.position));
        const auto here=worldgen->try_biome_id(foot.x,foot.y,foot.z);
        const auto dry_cave=[](std::optional<Biome_Id> h){
            return h&&(h==Biome_Id::Underground||h==Biome_Id::Deep_Underground);
        };
        if(dry_cave(here)){
            unsigned nearby=0;
            for(const auto& other:m_hostiles){
                if(other->kind()!=Hostile_Kind::Skeleton||other->is_dying())continue;
                const auto d=other->get_position()-player.position;
                if(glm::dot(d,d)<24.f*24.f&&++nearby>=2)break;
            }
            if(nearby<2){
                constexpr std::array<glm::ivec2,8> offsets{{
                    {0,11},{-8,8},{-11,0},{-8,-8},{0,-11},{8,-8},{11,0},{8,8}}};
                const auto sample=m_cave_skeleton_ticks/100u;
                bool placed=false;
                for(unsigned attempt=0;attempt<2&&!placed;++attempt){
                    const auto off=offsets[(sample+attempt*3u)%offsets.size()];
                    for(int dy:{0,-1,1,-2,2,-3,3,-4,4}){
                        const auto b=foot+glm::ivec3(off.x,dy,off.y);
                        const auto p=glm::vec3(b)+glm::vec3(.5f,.02f,.5f);
                        const auto air=aquatic_block(chunks,b.x,b.y,b.z);
                        const auto floor=aquatic_block(chunks,b.x,b.y-1,b.z);
                        if(!air||*air!=Block_Types::Air||!floor||!get_block_props(*floor).is_solid)continue;
                        const auto light=chunks.get_packed_light_world(b.x,b.y,b.z);
                        if((light>>4)!=0u||(light&15u)>7u||!dry_cave(worldgen->try_biome_id(b.x,b.y,b.z)))continue;
                        auto mob=std::make_unique<Hostile_Mob>(Hostile_Kind::Skeleton,"Skeleton",p,2,false);
                        if(!mob->fits_at(p,chunks)||!mob->load_model())continue;
                        const float yaw=float(sample&3u)*90.f;
                        if(!mob->settle_skeleton((sample&1u)?Skeleton_Wake::Rest::Lying:Skeleton_Wake::Rest::Seated,yaw,chunks)
                           &&!mob->settle_skeleton(Skeleton_Wake::Rest::Seated,yaw+90.f,chunks))continue;
                        m_hostiles.push_back(std::move(mob));placed=true;break;
                    }
                }
            }
        }
    }
    if(m_web_riders&&!m_wild_restore_grace&&m_hostiles_enabled)spawn_web_rider(player,chunks);
    if(m_bird_raids&&!m_wild_restore_grace&&m_hostiles_enabled)spawn_bird_raid(player,chunks);
    if (m_hostiles.empty()) return;
    const auto pair=m_web_riders?web_pair(chunks):std::optional<Web_Pair>{};
    const auto bird=m_bird_raids?bird_pair(chunks):std::optional<Bird_Pair>{};

    // 1) Кто видит игрока: дистанция (вдвое меньше, если он крадётся) и луч через блоки.
    //    Пауки игрока видят только ночью.
    const glm::vec3 player_eye = player.position + glm::vec3(0.0f, player.eye_height, 0.0f);
    m_seen.assign(m_hostiles.size(), 0);
    auto& seen=m_seen;
    const bool enhanced=std::any_of(m_hostiles.begin(),m_hostiles.end(),[](const auto& h){return !h->is_dying()&&h->effects().has(Status_Effect::Night_Vision);});
    float target_light=1.f;
    if(enhanced){
        const auto pos=glm::ivec3(glm::floor(player_eye));
        const auto key=chunks.get_chunk_coords_for_world(pos.x,pos.y,pos.z);
        if(chunks.get_chunk(key.x,key.y,key.z))target_light=Effect_Perception::effective_light(chunks.get_packed_light_world(pos.x,pos.y,pos.z),player.sky_brightness,player.night_light_floor);
    }
    Tick::parallel_for(m_hostiles.size(), 8, [&](std::size_t i) {
        const Hostile_Mob& hostile = *m_hostiles[i];
        if (hostile.is_dying() || hostile.skeleton_resting() || !player.alive) return;
        if(hostile.watch_post()&&!Nether_Watch::in_bounds(*hostile.watch_post(),player.position))return;
        if(const auto street=hostile.village_rally();street&&(!player.survival||!player.night||
           !Village_Watch::within(*street,player.position,Village_Watch::territory,12.f)))return;
        if(hostile.marsh_home()&&(!player.survival||!m_hostiles_enabled||
           !Marsh_Hut::watches(*hostile.marsh_home(),player.position,player.night)))return;
        if (hostile.kind() == Hostile_Kind::Spider && !player.night) return;
        const float night_floor=hostile.effects().night_vision_floor();
        // Sample once outside the parallel loop; no generation, no light changes.
        const float range = Effect_Perception::range(hostile.stats().detect_range * (player.sneaking ? .5f : 1.f),player.visibility_factor,night_floor,target_light);
        const glm::vec3 d = player.position - hostile.get_position();
        const float horizontal_sq = d.x*d.x+d.z*d.z;
        if (horizontal_sq > range*range || std::abs(d.y) > range * 0.5f) return;
        if(Nether_Fauna::territorial(hostile.kind())&&!hostile.is_aggro()&&horizontal_sq>8.0f*8.0f)return;
        if(hostile.kind()==Hostile_Kind::RiftScarab&&!hostile.is_aggro()){
            const auto to=hostile.get_position()-player.position;
            if(!Hostile_Rules::territorial(glm::dot(to,to)))return;
        }
        seen[i] = has_line_of_sight(chunks, hostile.get_eye(), player_eye);
    });
    // One alert per recipient; repeating the same alert from every witness has no effect.
    m_witness_bins.clear(); m_witness_bins.reserve(m_hostiles.size());
    m_hostile_bins.clear(); m_hostile_bins.reserve(m_hostiles.size());
    for (size_t i=0;i<seen.size();++i) {
        if(m_hostiles[i]->is_dying()) continue;
        const auto p=m_hostiles[i]->get_position();
        if(seen[i]) m_witness_bins.add(p.x,p.z,i);
        m_hostile_bins.add(p.x,p.z,i);
    }
    m_witness_bins.finish(); m_hostile_bins.finish();
    constexpr float alert_sq = Config::hostile_alert_radius * Config::hostile_alert_radius;
    for (size_t j=0; j<m_hostiles.size(); ++j) {
        if (seen[j] || m_hostiles[j]->is_dying() || m_hostiles[j]->skeleton_resting() || !player.alive || player.visibility_factor<1.f || m_hostiles[j]->kind()==Hostile_Kind::RiftScarab ||
            (Nether_Fauna::territorial(m_hostiles[j]->kind())&&!m_hostiles[j]->is_aggro()) ||
            (m_hostiles[j]->kind()==Hostile_Kind::Spider && !player.night)) continue;
        if(m_hostiles[j]->watch_post()&&!Nether_Watch::in_bounds(*m_hostiles[j]->watch_post(),player.position))continue;
        if(m_hostiles[j]->marsh_home()||m_hostiles[j]->village_rally())continue; // not triggered by distant ambient witnesses
        const auto pos = m_hostiles[j]->get_position();
        if (m_witness_bins.visit(pos.x,pos.z,Config::hostile_alert_radius,[&](size_t i){
            const auto d=m_hostiles[i]->get_position()-pos;
            return d.x*d.x+d.z*d.z<=alert_sq && std::abs(d.y)<=8.f;
        })) m_hostiles[j]->alert(player.position);
    }

    // Local prey acquisition; stable index tie break independent of cell order.
    m_horse_bins.clear(); m_horse_bins.reserve(m_horses.size());
    for(size_t i=0;i<m_horses.size();++i) if(!m_horses[i]->is_dying()) {
        const auto p=m_horses[i]->get_position(); m_horse_bins.add(p.x,p.z,i);
    }
    m_horse_bins.finish();
    m_spider_prey.assign(m_hostiles.size(),nullptr);
    auto& spider_prey=m_spider_prey;
    for(size_t i=0;i<m_hostiles.size();++i) {
        const auto& h=*m_hostiles[i];
        if(h.is_dying() || h.kind()!=Hostile_Kind::Spider || h.web_mount()) continue;
        const auto pos=h.get_position();
        float best=h.stats().detect_range*h.stats().detect_range; size_t best_index=m_horses.size();
        m_horse_bins.visit(pos.x,pos.z,h.stats().detect_range,[&](size_t j){
            const auto d=m_horses[j]->get_position()-pos;
            const float d2=d.x*d.x+d.z*d.z;
            const float prey_range=Effect_Perception::range(h.stats().detect_range,m_horses[j]->effects().visibility_factor());
            if(d2>prey_range*prey_range)return false;
            if(std::abs(d.y)<=prey_range*.5f && (d2<best || (d2==best && j<best_index))) {best=d2;best_index=j;}
            return false;
        });
        if(best_index<m_horses.size()) spider_prey[i]=m_horses[best_index].get();
    }

    // 4) Обновление: погоня, удар в упор, блуждание. Удар по лошади — отдельно от удара по игроку.
    Hostile_Context context;
    context.player_position = player.position;
    context.player_alive = player.alive;
    context.player_speed = player.horizontal_speed;
    m_hostile_contexts.resize(m_hostiles.size());
    m_hostile_results.resize(m_hostiles.size());
    auto& contexts=m_hostile_contexts;
    auto& results=m_hostile_results;
    for (size_t i = 0; i < m_hostiles.size(); ++i) {
        Hostile_Mob& hostile = *m_hostiles[i];
        context.player_seen = seen[i];
        context.wake_requested = false;
        context.web_carried = pair&&i==pair->rider;
        if(hostile.skeleton_dormant()&&!hostile.is_dying()&&player.alive){
            const auto wake=player.position-hostile.get_position();
            context.wake_requested=Skeleton_Wake::can_approach(glm::dot(wake,wake),wake.y,true)&&
                has_line_of_sight(chunks,hostile.get_eye(),player_eye);
        }
        context.player_targetable = (hostile.kind() != Hostile_Kind::Spider || player.night) && ((hostile.kind()!=Hostile_Kind::SporeCrawler&&hostile.kind()!=Hostile_Kind::HeathwatchWeaver&&
            hostile.kind()!=Hostile_Kind::StoneBorer&&hostile.kind()!=Hostile_Kind::DuneWorn&&hostile.kind()!=Hostile_Kind::MineSpinner)||player.survival);
        if(hostile.web_mount()||context.web_carried||hostile.kind()==Hostile_Kind::EmberScrapper||
           hostile.kind()==Hostile_Kind::StormRider)
            context.player_targetable &= player.survival;
        if(const auto street=hostile.village_rally())
            context.player_targetable &= player.survival&&player.night&&
                Village_Watch::within(*street,player.position,Village_Watch::territory,12.f);
        if(const auto h=hostile.marsh_home())
            context.player_targetable &= player.survival&&m_hostiles_enabled&&
                Marsh_Hut::watches(*h,player.position,player.night);
        if (Nether_Fauna::territorial(hostile.kind()) && !hostile.is_aggro()) {
            const auto d=player.position-hostile.get_position();
            context.player_seen = context.player_seen && (d.x*d.x+d.z*d.z <= 8.0f*8.0f);
        }
        context.allow_daylight_burning = player.overworld;
        context.daylight_strength = player.sky_brightness;
        Horse* prey = spider_prey[i];
        context.prey_valid = prey != nullptr;
        context.prey_seen = false;
        context.prey_token = reinterpret_cast<std::uintptr_t>(prey);
        context.separation = glm::vec3(0.f);
        const auto pos=hostile.get_position();
        unsigned neighbors=0;
        if(!hostile.is_dying()) m_hostile_bins.visit(pos.x,pos.z,2.f,[&](size_t j){
            if(j==i||(hostile.compound_id()&&hostile.compound_id()==m_hostiles[j]->compound_id()))return false;
            auto d=pos-m_hostiles[j]->get_position();
            if(std::abs(d.y)>1.6f) return false;
            d.y=0.f;
            const float d2=glm::dot(d,d);
            if(d2>=4.f) return false;
            if(d2<.0001f) d=glm::vec3(i<j?-1.f:1.f,0.f,0.f);
            else d*=1.f/std::sqrt(d2);
            context.separation+=d*(1.f-std::sqrt(d2)*.5f);
            return ++neighbors>=8;
        });
        if(neighbors) context.separation/=static_cast<float>(neighbors);
        if (prey) {
            context.prey_min = prey->get_hitbox_min();
            context.prey_max = prey->get_hitbox_max();
            context.prey_position = 0.5f * (context.prey_min + context.prey_max);
            const auto d=context.prey_position-pos;
            const float reach=hostile.stats().attack_reach+2.f;
            if(d.x*d.x+d.z*d.z<=reach*reach)
                context.prey_seen=has_line_of_sight(chunks,hostile.get_eye(),context.prey_position);
        }
        contexts[i] = context;
    }
    Tick::parallel_for(m_hostiles.size(), 8, [&](std::size_t i) {
        if(pair&&i==pair->rider){results[i]={};return;}
        if(!m_hostiles[i]->has_recoverable_armor())
            results[i] = m_hostiles[i]->update(dt,chunks,contexts[i],&m_navigation);
    });
    for(std::size_t i=0;i<m_hostiles.size();++i){
        if(pair&&i==pair->rider)continue;
        auto& mob=*m_hostiles[i];
        if(mob.has_recoverable_armor())with_hostile_armor(mob,drops,[&](Death_Admission admission){
            results[i]=mob.update(dt,chunks,contexts[i],&m_navigation,admission);
            return mob.is_dying();
        });
    }
    if(pair){
        auto& carrier=*m_hostiles[pair->spider];
        auto& archer=*m_hostiles[pair->rider];
        auto ctx=contexts[pair->rider];
        if(!carrier.is_dying()&&web_seat_valid(carrier,archer,chunks)){
            const auto seat=Skeleton_Riding_Pose::anchor(carrier.get_position(),carrier.wild_yaw());
            archer.place_web_rider(seat);
            // The LOS and distance used by the shot are from the current seat,
            // not from the previous tick before the mount moved.
            const float range=Effect_Perception::range(archer.stats().detect_range*(player.sneaking?.5f:1.f),
                player.visibility_factor,archer.effects().night_vision_floor(),target_light);
            const auto delta=player.position-seat;
            ctx.player_seen=ctx.player_targetable&&player.alive&&delta.x*delta.x+delta.z*delta.z<=range*range&&
                std::abs(delta.y)<=range*.5f&&has_line_of_sight(chunks,archer.get_eye(),player_eye);
        }else{
            unlink_web_pair(archer.compound_id(),carrier.is_dying()?"death":"blocked seat");
            ctx.web_carried=false;
            // Do not release a stored windup after a seat became invalid.
            ctx.player_seen=false;
        }
        if(archer.has_recoverable_armor())with_hostile_armor(archer,drops,[&](Death_Admission admission){
            results[pair->rider]=archer.update(dt,chunks,ctx,nullptr,admission);
            return archer.is_dying();
        });
        else results[pair->rider]=archer.update(dt,chunks,ctx,nullptr);
    }
    if(bird){
        auto& rider=*m_hostiles[bird->rider];
        auto& mount=*bird->bird;
        const auto at=Bird_Raid::bird_at(rider.get_position(),rider.wild_yaw());
        if(rider.is_dying()||mount.is_dying()||!bird_seat_valid(mount,rider,at,chunks)){
            unlink_bird_raid(rider.compound_id(),rider.is_dying()||mount.is_dying()?"death":"blocked or wet seat");
        }else{
            const auto delta=mount.get_position()-at;
            mount.place_raid_bird(at,rider.wild_yaw(),delta.x*delta.x+delta.z*delta.z>.001f);
        }
    }
    for (std::size_t i=0; i<m_hostiles.size(); ++i) {
        auto& hostile = *m_hostiles[i];
        auto* prey = spider_prey[i];
        const auto& r = results[i];
        if(r.spore_charge)result.sound(Audio::Sound::SporeCrawler,hostile.get_position(),1.f,4);
        if(r.teleport)result.sound(Audio::Sound::RiftScarab,hostile.get_position(),.9f,3);
        if(r.hop)result.sound(Audio::Sound::Slime,hostile.get_position(),.6f,2);
        if(r.rune!=Heathwatch_Weaver::Event::None){
            using Heathwatch_Weaver::Event;
            const auto p=hostile.heathwatch_cast().center;
            if(r.rune==Event::Marked)result.sound(Audio::Sound::Enchant,p,.75f,4);
            else result.sound(Audio::Sound::Crystal,p,.55f,3);
            if(std::getenv("OPTICRAFT_CMDFILE"))
                LOG_INFO(std::string("[Heathwatch] Rune ")+(r.rune==Event::Marked?"marked":r.rune==Event::Hit?"hit":"missed")
                    +" "+std::to_string(p.x)+" "+std::to_string(p.y)+" "+std::to_string(p.z));
        }
        if(r.throw_potion&&player.survival){
            marsh_trace("cast",hostile);
            const auto from=hostile.get_eye(),to=player.position+glm::vec3(0,player.eye_height*.55f,0);
            const auto kind=hostile.kind();
            const bool arrow=skeleton_archer(kind)||kind==Hostile_Kind::EchoWailer;
            const auto mark=kind==Hostile_Kind::RimeArcher?Rime_Archer::Arrow_Mark::Rime:Rime_Archer::Arrow_Mark::None;
            result.witch_throws.push_back({from,Hostile_Extras::launch_velocity(from,to,Config::mob_gravity),
                                          arrow?Block_Types::Arrow:Block_Types::Potion_Slowness,mark});
            result.sound(arrow?Audio::Sound::Throw:Audio::Sound::Witch,from,.8f,3);
            if(hostile.web_riding()&&std::getenv("OPTICRAFT_WEB_RIDER_TRACE"))
                LOG_INFO("[WebRider] Fire id="+std::to_string(hostile.compound_id()));
        }
        if(r.explode&&!result.hostile_explosion&&!hostile.is_dying()){
            result.hostile_explosion=glm::ivec3(glm::floor(hostile.get_position()));hostile.kill();
            m_hostile_respawn_cooldown[index_of(hostile.kind())]=Config::hostile_respawn_delay;
        }
        if(hostile.village_rally()&&r.body_melee&&r.player_damage>0)
            village_watch_trace("swing",m_village_watch.day,{},&hostile);
        const auto affliction=hostile.kind()==Hostile_Kind::DuneWorn?Melee_Affliction::Dune_Hunger:
            hostile.kind()==Hostile_Kind::MineSpinner?Melee_Affliction::Mine_Poison:Melee_Affliction::None;
        result.add_player_hit(r.player_damage,hostile.get_position(),affliction,
                              r.body_melee?hostile.contact_identity():0u);
        if(r.player_damage>0||r.hit_horse)result.sound(Audio::Sound::Hit,hostile.get_position(),.7f,2);
        if(r.player_damage>0&&hostile.kind()==Hostile_Kind::StormRider&&std::getenv("OPTICRAFT_STORM_RAID_TRACE"))
            LOG_INFO("[StormRaid] Melee damage="+std::to_string(r.player_damage));
        if(r.player_damage>0&&hostile.bird_riding()&&std::getenv("OPTICRAFT_BIRD_RAID_TRACE"))
            LOG_INFO("[BirdRaid] Melee id="+std::to_string(hostile.compound_id())+" damage="+std::to_string(r.player_damage));
        if (r.hit_horse && prey && !prey->is_dying()) {
            const glm::vec3 pos = prey->get_position();
            const float before = prey->get_health();
            if (prey->take_damage(r.horse_damage, hostile.get_position())) {
                m_horse_respawn_cooldown = Config::horse_respawn_delay;
            }
            if (prey->get_health() < before) notify_peaceful_mobs(pos, hostile.get_position(), prey->is_dying());
        }
    }

    // Per-parent transaction: reserve publication before removing the dead owner.
    const auto parents=m_hostiles.size();
    for(std::size_t j=0;j<parents;++j){
        auto* parent=m_hostiles[j].get(); // stable even if vector reallocates
        if(!parent->is_removable()||!parent->splits_on_death())continue;
        const bool committed=publish_slime_split(m_hostiles,parent->slime_tier(),parent->get_position(),player.position,chunks);
        if(committed)parent->finish_split();
    }
    reap_web_riders();reap_bird_raids();
    std::erase_if(m_hostiles,[&](const auto& hostile){
        if(!hostile->is_removable()||hostile->splits_on_death())return false;
        marsh_trace("defeat",*hostile);
        if(hostile->village_rally())village_watch_trace("defeat",m_village_watch.day,{},hostile.get());
        return true;
    });
}

int Mobs_Update::caravan_index(const Horse* animal)const noexcept {
    if(animal)for(std::size_t i=0;i<m_caravan_count;++i)
        if(m_caravan[i].animal==animal)return static_cast<int>(i);
    return -1;
}

void Mobs_Update::release_caravan_from(std::size_t keep) noexcept {
    while(m_caravan_count>keep)m_caravan[--m_caravan_count]={};
    if(!m_caravan_count)m_caravan_guided_on_foot=false;
}

bool Mobs_Update::update_caravan(const Mob_Player_View& player,const Chunk_Manager& chunks) {
    if(!m_caravan_count)return false;
    auto break_from=[&](std::size_t keep){
        release_caravan_from(keep);
        caravan_trace("Broke");
        return true;
    };
    if(!player.alive||!player.survival||!caravan_loaded(chunks,player.position)||
       (is_riding()&&m_ridden_horse!=m_caravan[0].animal))return break_from(0);
    const std::size_t limit=Pack_Caravan::clamp_limit(player.caravan_limit);
    bool trimmed=false;
    if(m_caravan_count>limit){release_caravan_from(limit);trimmed=true;}
    const bool ridden=m_ridden_horse==m_caravan[0].animal;
    m_caravan_guided_on_foot=!ridden&&player.caravan_guide;
    const bool directing=ridden||m_caravan_guided_on_foot;
    for(std::size_t i=0;i<m_caravan_count;++i){
        auto& link=m_caravan[i];auto& animal=*link.animal;
        const auto p=animal.get_position();
        const auto before=i?m_caravan[i-1].animal->get_position():player.position;
        const auto delta=p-before;
        const auto run=animal.get_ai().get_state();
        if(!eligible_caravan_pack(animal)||!caravan_loaded(chunks,p)||
           glm::dot(delta,delta)>Pack_Caravan::break_distance*Pack_Caravan::break_distance||
           (i>0&&animal.has_rider())||run==Horse_State::Flee||run==Horse_State::Scared)
            return break_from(i);
        link.goal.reset();
        if(i==0&&!m_caravan_guided_on_foot){
            link.trail.clear(); // The ridden head has ordinary rider control; a parked one brakes.
            link.ground_anchor.reset();
            continue;
        }
        if(!directing)continue;
        // Don't add airborne positions to a ground trail. Follow prior
        // footprints while a predecessor jumps; a large landing gap releases
        // the suffix. Only already resident terrain can authorize a goal.
        if(caravan_has_ground(chunks,before)){
            if(!link.trail.sample(before))return break_from(i);
            link.ground_anchor=before;
        }
        if(!link.ground_anchor)continue;
        auto goal=link.trail.target(p,*link.ground_anchor);
        if(goal&&caravan_loaded(chunks,*goal))link.goal=*goal;
    }
    if(trimmed)caravan_trace("Broke");
    return trimmed;
}

Mobs_Update::Pig_Boost_Start Mobs_Update::try_pig_boost(const Mob_Player_View& view,const Chunk_Manager& chunks,Inventory& inventory){
    using Result=Pig_Boost_Start;
    using B=Block_Types;
    if(!m_ridden_pig||m_dismount_requested||!view.alive||!view.survival||!view.can_mount_pig||
       !view.pig_guidance||inventory.get_mode()!=Game_Mode::Survival||
       !inventory.has_selected_resource(B::Root_Guide)||
       !(glm::length(view.position-m_last_seat_position)<=3.f))return Result::Refused;
    auto& pig=*m_ridden_pig;
    if(pig.ride_boost_active())return Result::Busy;
    const auto heading=Pig_Ride::guidance({true,view.pig_guidance,view.forward});
    if(glm::dot(heading,heading)<=0.f||!pig.ready_ride_boost(chunks))return Result::Refused;
    // Current main-hand Guide and a spare carrot are both owned by this
    // simulation tick. Commit the Pig pulse first; inventory then removes
    // exactly one plain food stack unit, not the Guide or the saddle.
    return inventory.use_plain_fuel_after_commit(B::Root_Guide,B::Carrot,[&]()noexcept{
        return pig.start_ride_boost();
    })?Result::Accepted:Result::Need_Carrot;
}

// --- По кадрам: лошади и езда (КОМПРОМИСС) ---------------------------------------------------

Mob_Result Mobs_Update::update_frame(float dt, const Mob_Player_View& player, const Mob_Blocked_Fn& blocked,
                                     Chunk_Manager& chunks,Dropped_Item_Manager* drops) {
    OC_ZONE("Mobs::update_frame");
    Mob_Result result;
    Mob_Player_View current = player;
    if(m_ridden_pig){
        const auto p=glm::ivec3(glm::floor(m_ridden_pig->get_position()));
        if(!player.alive || m_ridden_pig->is_dying() || !m_ridden_pig->saddled() ||
           glm::length(player.position-m_last_seat_position)>3.f ||
           !aquatic_block(chunks,p.x,p.y,p.z)){
            result=dismount(false,player,blocked);
        }else{
            if(m_dismount_requested)result=dismount(true,player,blocked,&chunks);
            if(m_ridden_pig){
                auto& pig=*m_ridden_pig;
                // Pig has no throttle input; only the live guide and view steer it.
                pig.update(dt,chunks,nullptr,{true,player.pig_guidance,player.forward});
                if(pig.is_dying())result=dismount(false,player,blocked);
                else{
                    m_last_seat_position=pig.get_seat_position();
                    result.set_player_position=true;result.player_position=m_last_seat_position;
                }
            }
        }
    }

    if(m_ridden_slime){
        if(!current.alive || m_ridden_slime->is_dying() || glm::length(current.position-m_last_seat_position)>3.f)
            result=dismount(false,current,blocked);
        else if(m_dismount_requested) result=dismount(true,current,blocked);
    }
    if (m_ridden_horse) {
        // Игрока унесло с седла без нашего ведома (/tp, респавн после смерти, смена мира) или
        // лошадь погибла — слезаем там, где он оказался.
        if (!current.alive || m_ridden_horse->is_dying() ||
            glm::length(current.position - m_last_seat_position) > 3.0f) {
            result = dismount(false, current, blocked);
        } else if (m_dismount_requested) {
            result = dismount(true, current, blocked);
        }
    }
    m_dismount_requested = false;
    if (result.set_player_position) current.position = result.player_position;

    if(current.overworld&&!m_wild_restore_grace)spawn_missing_horses(current.position, chunks);

    bool caravan_broke=update_caravan(current,chunks);
    rebuild_mob_bins(m_hostile_bins,m_hostiles,[](const auto& m){return m.kind()==Hostile_Kind::Spider;});
    const auto nearest_spider=[&](const glm::vec3& pos) -> Hostile_Mob* {
        float best=Config::horse_hunt_range*Config::horse_hunt_range; size_t index=m_hostiles.size();
        m_hostile_bins.visit(pos.x,pos.z,Config::horse_hunt_range,[&](size_t i){
            if(m_hostiles[i]->is_dying()) return false;
            const auto d=m_hostiles[i]->get_position()-pos; const float d2=glm::dot(d,d);
            const float range=Effect_Perception::range(Config::horse_hunt_range,m_hostiles[i]->effects().visibility_factor());
            if(d2>range*range)return false;
            if(d2<best || (d2==best && i<index)) {best=d2;index=i;}
            return false;
        });
        return index<m_hostiles.size()?m_hostiles[index].get():nullptr;
    };
    m_horse_herd_timer -= dt;
    if (m_horse_herd_timer <= 0.0f) {
        m_horse_herd_timer = 0.65f;
        m_horse_bins.clear(); m_horse_bins.reserve(m_horses.size());
        for(size_t i=0;i<m_horses.size();++i) if(!m_horses[i]->is_dying()) {
            const auto p=m_horses[i]->get_position();m_horse_bins.add(p.x,p.z,i);
        }
        m_horse_bins.finish();
        for (auto& horse : m_horses) {
            const Horse_State state = horse->get_ai().get_state();
            if (horse->is_dying() || horse->has_rider() || horse->is_tamed() || horse->breeding().in_love() ||
                state == Horse_State::Flee || state == Horse_State::Scared ||
                state == Horse_State::Taming || state == Horse_State::Ridden) continue;
            // Keep spider hunting above herd cohesion in the original horse AI.
            if(nearest_spider(horse->get_position())) continue;
            float nearest_dist = 100.0f;
            const Horse* nearest = nullptr;
            const auto pos=horse->get_position();
            m_horse_bins.visit(pos.x,pos.z,10.f,[&](size_t j){
                const auto& other=m_horses[j];
                if(horse.get()==other.get()) return false;
                const auto d=other->get_position()-pos;
                const float r2=d.x*d.x+d.z*d.z;
                if(std::abs(d.y)<3.f && r2<nearest_dist) {nearest_dist=r2;nearest=other.get();}
                return false;
            });
            if (nearest && nearest_dist > 4.0f * 4.0f) horse->seek_towards(nearest->get_position());
        }
    }

    Horse_Context context;
    context.player_position = current.position;
    context.player_sneaking = current.sneaking;
    context.player_alive = current.alive;
    const Horse_Ride_Input no_input{};

    // Событие «нажали Ctrl» (sprint_toggle) действует один кадр: забираем его и сбрасываем.
    const Horse_Ride_Input ride = m_ride_input;
    m_ride_input.sprint_toggle = false;
    m_ride_input.jump = false;

    // Лошади бьют пауков, которые рядом (и без всадника). Удар применяется здесь же.
    for (auto& horse : m_horses) {
        if(horse.get()!=m_ridden_horse && horse->is_tamed()) {
            const auto p=horse->get_position();const auto d=p-current.position;
            if(glm::dot(d,d)>72.f*72.f)continue;
            const auto c=chunks.get_chunk_coords_for_world(int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));
            if(!chunks.is_chunk_loaded(c.x,c.y,c.z))continue;
        }
        Horse_Context horse_context = context;
        const int caravan_link=caravan_index(horse.get());
        if(caravan_link>=0){
            horse_context.caravan_active=true;
            horse_context.caravan_goal=m_caravan[static_cast<std::size_t>(caravan_link)].goal;
            if(caravan_link==0&&m_caravan_count>1&&horse.get()==m_ridden_horse)
                horse_context.caravan_ride_cap=3.9f;
        }
        Hostile_Mob* prey = nullptr;
        if(!horse->is_dying()&&!horse->is_pack_animal())prey=nearest_spider(horse->get_position());
        if (prey) {
            horse_context.prey_valid = true;
            horse_context.prey_min = prey->get_hitbox_min();
            horse_context.prey_max = prey->get_hitbox_max();
        }
        horse->update(dt, chunks, horse_context, horse.get() == m_ridden_horse ? ride : no_input, &m_navigation);
        if(drops){drop_pending_barding(*horse,*drops);drop_pending_pack(*horse,*drops);}
        const Horse_Attack_Result hit = horse->consume_attack();
        if (!horse->is_dying() && hit.hit && prey && !prey->is_dying() && has_line_of_sight(chunks,horse->get_position()+glm::vec3(0,1,0),prey->get_eye()) && prey->take_damage(hit.damage, horse->get_position())) {
            m_hostile_respawn_cooldown[index_of(Hostile_Kind::Spider)] = Config::hostile_respawn_delay;
        }
    }

    if (m_ridden_horse) {
        if (m_ridden_horse->is_dying()) {
            result = dismount(false, current, blocked);
        } else if (m_ridden_horse->consume_throw_request()) {
            // Дикая лошадь сбросила всадника.
            result = dismount(true, current, blocked);
        } else {
            // Седло тянет игрока за собой: позиция всадника = позиция седла.
            m_last_seat_position = m_ridden_horse->get_seat_position();
            result.set_player_position = true;
            result.player_position = m_last_seat_position;
        }
    }

    // Invalidate borrowed links before this frame can retire a dead animal.
    for(std::size_t i=0;i<m_caravan_count;++i)if(m_caravan[i].animal->is_dying()){
        release_caravan_from(i);
        caravan_trace("Broke");
        caravan_broke=true;
        break;
    }
    result.caravan_broken=caravan_broke;
    // Убитые лошади исчезают, когда доиграна анимация падения.
    m_horses.erase(std::remove_if(m_horses.begin(), m_horses.end(),
                       [this](const std::unique_ptr<Horse>& horse) {
                           if (!horse->is_removable()) return false;
                           if (horse.get() == m_ridden_horse) m_ridden_horse = nullptr;
                           if (horse.get() == m_target_horse) {m_target_horse=nullptr;m_target_kind=Target_Kind::None;}
                           return true;
                       }),
                   m_horses.end());
    m_horse_respawn_cooldown = std::max(0.0f, m_horse_respawn_cooldown - dt);
    return result;
}

Mob_Result Mobs_Update::dismount(bool place_beside, const Mob_Player_View& player, const Mob_Blocked_Fn& blocked,
                              const Chunk_Manager* chunks) {
    Mob_Result result;
    if(m_ridden_pig){
        const auto at=place_beside&&chunks?pig_dismount_position(*m_ridden_pig,player.body_height,blocked,*chunks):std::optional<glm::vec3>{};
        if(place_beside&&!at){pig_ride_trace("No safe dismount");return result;}
        m_ridden_pig->stop_ride_boost();
        m_ridden_pig=nullptr;m_ride_input={};
        result.set_riding=true;result.riding=false;
        if(at){result.set_player_position=true;result.player_position=*at;}
        pig_ride_trace("Dismounted");
        return result;
    }
    if(m_ridden_slime){
        const auto seat=m_ridden_slime->seat();
        if(place_beside && blocked && blocked(seat))return result;
        m_ridden_slime=nullptr;m_ride_input={};
        result.set_riding=true;result.riding=false;
        result.set_player_position=place_beside;result.player_position=seat;
        return result;
    }
    Horse* horse = m_ridden_horse;
    if (!horse) return result;
    m_ridden_horse = nullptr;

    glm::vec3 position = player.position;
    if (place_beside) {
        // Ставим рядом с лошадью на свободное место: слева, справа, сзади, спереди.
        const glm::vec3 horse_position = horse->get_position();
        const float yaw = glm::radians(horse->get_yaw_degrees());
        const glm::vec3 forward(std::sin(yaw), 0.0f, std::cos(yaw));
        const glm::vec3 left(std::cos(yaw), 0.0f, -std::sin(yaw));
        const glm::vec3 offsets[] = { left * 1.3f, -left * 1.3f, -forward * 1.6f, forward * 1.6f };

        bool found = false;
        for (const glm::vec3& offset : offsets) {
            const glm::vec3 candidate = horse_position + offset + glm::vec3(0.0f, 0.05f, 0.0f);
            if (!blocked(candidate)) {
                position = candidate;
                found = true;
                break;
            }
        }
        if (!found) position = horse_position + glm::vec3(0.0f, Config::horse_height + 0.1f, 0.0f);
    }

    horse->dismount(position);
    m_ride_input = Horse_Ride_Input{};
    result.set_player_position = true;
    result.player_position = position;
    result.set_riding = true;
    result.riding = false;
    return result;
}

Mob_Result Mobs_Update::mount(Horse& horse, const Mob_Player_View& player) {
    Mob_Result result;
    if (is_riding() || !player.alive) return result;
    if (!horse.mount()) return result;

    m_ridden_horse = &horse;
    m_last_seat_position = horse.get_seat_position();
    m_dismount_requested = false;

    result.set_riding = true;
    result.riding = true;
    result.cancel_block_actions = true;
    result.set_player_position = true;
    result.player_position = m_last_seat_position;
    return result;
}

// --- Отладка (F3+F4) -------------------------------------------------------------------------

Mobs_Update::Mob_Debug_Counts Mobs_Update::debug_counts() const {
    const auto alive = [](const auto& list) {
        int n = 0;
        for (const auto& mob : list) {
            if (!mob->is_dying()) ++n;
        }
        return n;
    };
    Mob_Debug_Counts counts;
    counts.hostile = alive(m_hostiles) + alive(m_bosses) + alive(m_knights);
    counts.passive = alive(m_aquatic) + alive(m_pigs) + alive(m_cows) + alive(m_sheep) + alive(m_chickens) + alive(m_horses);
    return counts;
}

namespace {

std::string format_float(const char* fmt, float value) {
    char buffer[96];
    std::snprintf(buffer, sizeof(buffer), fmt, value);
    return buffer;
}

std::string describe_breeding(const Breeding_State& breeding) {
    if (breeding.is_baby()) return "baby, grows up in " + format_float("%.0f", breeding.grow_left) + " s";
    std::string text = "adult";
    if (breeding.in_love()) text += ", in love (" + format_float("%.0f", breeding.love_left) + " s)";
    if (breeding.cooldown_left > 0.0f) text += ", breeding cooldown " + format_float("%.0f", breeding.cooldown_left) + " s";
    return text;
}

std::string describe_hunger(int hunger) {
    if (hunger >= 50) return "hungry";
    if (hunger <= 10) return "full";
    return "satisfied";
}

const char* passive_kind_name(Passive_Kind kind) {
    return passive_stats(kind).label;
}

const char* hostile_kind_name(Hostile_Kind kind) {
    switch (kind) {
        case Hostile_Kind::Zombie: return "Zombie";
        case Hostile_Kind::Skeleton: return "Skeleton";
        case Hostile_Kind::Spider: return "Spider";
        case Hostile_Kind::SporeCrawler:return "Spore Crawler";
        case Hostile_Kind::RiftScarab:return "Rift Scarab";
        case Hostile_Kind::Witch:return "Witch";
        case Hostile_Kind::Slime:return "Slime";
        case Hostile_Kind::DuskHarrow:return "Dusk Harrow";
        case Hostile_Kind::Emberback:return "Emberback";
        case Hostile_Kind::BloodrootFang:return "Bloodroot Fang";
        case Hostile_Kind::AzurePhantom:return "Azure Phantom";
        case Hostile_Kind::EchoWailer:return "Echo Wailer";
        case Hostile_Kind::BasaltHopper:return "Basalt Hopper";
        case Hostile_Kind::HeathwatchWeaver:return "Heathwatch Weaver";
        case Hostile_Kind::StoneBorer:return "Stone Borer";
        case Hostile_Kind::DuneWorn:return "Dune Worn";
        case Hostile_Kind::RimeArcher:return "Rime Archer";
        case Hostile_Kind::MineSpinner:return "Mine Spinner";
    }
    return "Hostile";
}

const char* knight_state_name(Knight_State state) {
    switch (state) {
        case Knight_State::Dormant: return "Dormant";
        case Knight_State::Chase: return "Chase";
        case Knight_State::Windup: return "Windup";
        case Knight_State::Attacking: return "Attacking";
        case Knight_State::Jumping: return "Jumping";
        case Knight_State::Recovery: return "Recovery";
        case Knight_State::Returning: return "Returning";
        case Knight_State::Dead: return "Dead";
    }
    return "Unknown";
}

const char* knight_attack_name(Knight_Attack attack) {
    switch (attack) {
        case Knight_Attack::None: return "None";
        case Knight_Attack::Swipe: return "Swipe";
        case Knight_Attack::Double_Swipe: return "Double Swipe";
        case Knight_Attack::Ground_Slam: return "Ground Slam";
        case Knight_Attack::Charge: return "Charge";
        case Knight_Attack::Leap_Strike: return "Leap Strike";
        case Knight_Attack::Shockwave: return "Shockwave";
        case Knight_Attack::Spin_Attack: return "Spin Attack";
        case Knight_Attack::Rage_Strike: return "Rage Strike";
        case Knight_Attack::Count: break;
    }
    return "Unknown";
}

const char* knight_pattern_name(Knight_Player_Pattern pattern) {
    switch (pattern) {
        case Knight_Player_Pattern::None: return "Learning";
        case Knight_Player_Pattern::Rear_Flank: return "Rear flank";
        case Knight_Player_Pattern::Orbit_Left: return "Orbit left";
        case Knight_Player_Pattern::Orbit_Right: return "Orbit right";
        case Knight_Player_Pattern::Kiting: return "Kiting";
        case Knight_Player_Pattern::Repeated_Jump: return "Jump spam";
        case Knight_Player_Pattern::Melee_Spam: return "Melee spam";
        case Knight_Player_Pattern::Straight_Rush: return "Straight rush";
        case Knight_Player_Pattern::Count: break;
    }
    return "Unknown";
}

}  // namespace

std::vector<std::string> Mobs_Update::debug_target_lines() const {
    std::vector<std::string> lines;
    if (m_target_kind == Target_Kind::None) {
        lines.emplace_back("Target: none (look at an animal or monster)");
        return lines;
    }

    const Status_Effects* effects=nullptr;
    if(m_target_pig)effects=&m_target_pig->effects();else if(m_target_passive)effects=&m_target_passive->effects();else if(m_target_horse)effects=&m_target_horse->effects();else if(m_target_hostile)effects=&m_target_hostile->effects();else if(m_target_boss)effects=&m_target_boss->effects();else if(m_target_knight)effects=&m_target_knight->effects();else if(m_target_aquatic)effects=&m_target_aquatic->effects();
    if(effects)for(const auto& e:effects->slots())lines.push_back(std::string(effect_name(e.effect))+" "+std::to_string(e.amplifier+1)+" ("+std::to_string(int(std::ceil(e.remaining)))+"s)");
    lines.push_back(std::string("Hit zone: ") + mob_hit_zone_name(m_target_hit_zone) +
                    "  multiplier: " + format_float("%.2f", mob_hit_zone_damage_multiplier(m_target_hit_zone)));
    switch (m_target_kind) {
        case Target_Kind::Pig: {
            const Pig& pig = *m_target_pig;
            const Pig_AI& ai = pig.get_ai();
            lines.push_back("Target: Pig \"" + ai.get_name() + "\"");
            lines.push_back("HP: " + format_float("%.1f", pig.get_health()) + " / " + format_float("%.1f", Config::pig_max_health));
            lines.push_back("State: " + ai.get_state_name());
            lines.push_back("Hunger: " + std::to_string(ai.get_hunger()) + " (" + describe_hunger(ai.get_hunger()) + ")"
                            + "  Energy: " + std::to_string(ai.get_energy())
                            + "  Happiness: " + std::to_string(ai.get_happiness()));
            lines.push_back("Age: " + describe_breeding(m_target_pig->breeding()));
            if (pig.is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Passive: {
            const Passive_Animal& animal = *m_target_passive;
            lines.push_back(std::string("Target: ") + passive_kind_name(animal.kind()));
            lines.push_back("HP: " + format_float("%.1f", animal.get_health()) + " / " + format_float("%.1f", animal.stats().max_health));
            lines.push_back(std::string("Panicking: ") + (animal.is_panicking() ? "yes" : "no"));
            lines.push_back("Age: " + describe_breeding(m_target_passive->breeding()));
            if (animal.is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Horse: {
            const Horse& horse = *m_target_horse;
            const Horse_AI& ai = horse.get_ai();
            lines.emplace_back("Target: Horse \"" + ai.get_name() + "\"");
            lines.push_back("HP: " + format_float("%.1f", horse.get_health()) + " / " + format_float("%.1f", Config::horse_max_health));
            lines.push_back("State: " + ai.get_state_name());
            lines.push_back("Hunger: " + format_float("%.0f", static_cast<float>(ai.get_hunger())) + " (" + describe_hunger(static_cast<int>(ai.get_hunger())) + ")"
                            + "  Energy: " + format_float("%.0f", ai.get_energy())
                            + "  Fear: " + format_float("%.0f", ai.get_fear()));
            lines.push_back(std::string("Tamed: ") + (horse.is_tamed() ? "yes" : "no")
                            + (horse.is_tamed() ? "" : " (progress " + format_float("%.0f", horse.get_taming_progress() * 100.0f) + "%)")
                            + "  Rider: " + (horse.has_rider() ? "yes" : "no"));
            lines.push_back("Age: " + describe_breeding(m_target_horse->breeding()));
            if (horse.is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Hostile: {
            const Hostile_Mob& hostile = *m_target_hostile;
            const auto kind=hostile.kind();
            lines.push_back(std::string("Target: ") +
                (hostile.web_riding()?tr("mob.silkwatch_archer"):
                 hostile.web_mount()?tr("mob.web_courser"):
                 kind==Hostile_Kind::HeathwatchWeaver?tr("mob.heathwatch_weaver"):
                 kind==Hostile_Kind::StoneBorer?tr("mob.stone_borer"):
                 kind==Hostile_Kind::DuneWorn?tr("mob.dune_worn"):
                 kind==Hostile_Kind::RimeArcher?tr("mob.rime_archer"):
                 kind==Hostile_Kind::MineSpinner?tr("mob.mine_spinner"):
                 kind==Hostile_Kind::EmberScrapper?tr("mob.ember_scrapper"):
                 kind==Hostile_Kind::StormRider?tr("mob.storm_rider"):hostile_kind_name(kind)));
            lines.push_back("HP: " + format_float("%.1f", hostile.get_health()) + " / " + format_float("%.1f", hostile.stats().max_health));
            lines.push_back(std::string("Aggro: ") + (hostile.is_aggro() ? "yes" : "no")
                            + "  Attack cooldown: " + format_float("%.1f", hostile.get_attack_cooldown()) + " s");
            if (hostile.is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Knight: {
            if (!m_target_knight) break;
            lines.emplace_back("Target: Knight " + m_target_knight->name());
            lines.push_back("HP: " + format_float("%.1f", m_target_knight->get_health()) + " / " + format_float("%.1f", Knight_Ai::MAX_HEALTH));
            lines.push_back("Phase: " + std::to_string(m_target_knight->get_phase()));
            lines.push_back(std::string("AI state: ") + knight_state_name(m_target_knight->get_state())
                            + "  Attack: " + knight_attack_name(m_target_knight->get_current_attack()));
            lines.push_back(std::string("Learned tactic: ") + knight_pattern_name(m_target_knight->get_learned_pattern())
                            + "  Confidence: " + format_float("%.0f", m_target_knight->get_learning_confidence() * 100.0f)
                            + "%  Evidence: " + format_float("%.1f", m_target_knight->get_pattern_evidence()));
            lines.push_back(std::string("Next move (forecast): ")+knight_attack_name(m_target_knight->planned_followup())+
                            "  Combat observations: "+std::to_string(m_target_knight->tactical_observations()));
            if (m_target_knight->last_completed_attack()!=Knight_Attack::None)
                lines.push_back(std::string("Last contact: ")+knight_attack_name(m_target_knight->last_completed_attack())+
                                (m_target_knight->last_attack_connected()?" — hit":" — miss"));
            if (const auto& equipment=m_target_knight->visible_armor();equipment) {
                std::string seen="Seen armor: ";
                for (std::size_t i=0;i<equipment->size();++i) {
                    if (i) seen+=" / ";
                    const auto item=(*equipment)[i];
                    seen+=item==Block_Types::Air?"-":get_block_props(item).name;
                }
                lines.push_back(std::move(seen));
            }
            if (m_target_knight->is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Boss: {
            if (!m_target_boss) break;
            lines.push_back(std::string("Target: ") + boss_stats(m_target_boss->kind()).label);
            lines.push_back("HP: " + format_float("%.1f", m_target_boss->get_health()) + " / " + format_float("%.1f", boss_stats(m_target_boss->kind()).max_health));
            if (const auto& equipment=m_target_boss->visible_armor();equipment) {
                std::string seen="Seen armor: ";
                for (std::size_t i=0;i<equipment->size();++i) {
                    if (i) seen+=" / ";
                    const auto item=(*equipment)[i];
                    seen+=item==Block_Types::Air?"-":get_block_props(item).name;
                }
                lines.push_back(std::move(seen));
            }
            if (m_target_boss->is_dying()) lines.emplace_back("Dying");
            break;
        }
        case Target_Kind::Aquatic:
            if(m_target_aquatic) {
                lines.push_back(std::string("Target: ")+(m_target_aquatic->kind==Aquatic::Kind::Sporeback?
                    tr("mob.sporeback"):Aquatic::get(m_target_aquatic->kind).name));
                lines.push_back("HP: "+format_float("%.1f",m_target_aquatic->health));
                if(m_target_aquatic->pet.tamed)lines.push_back(m_target_aquatic->pet.sitting?"Pet: stay":"Pet: follow");
                if(m_target_aquatic->pet.baby)lines.push_back("Age: juvenile");
                const auto habitat=Aquatic::get(m_target_aquatic->kind).habitat;
                lines.push_back(m_target_aquatic->panic>0?"State: fleeing":
                    habitat==Aquatic::Habitat::Water?"State: swimming":
                    habitat==Aquatic::Habitat::Land?"State: walking":
                    m_target_aquatic->pet.sitting?"State: waiting":"State: flying");
            }
            break;
        case Target_Kind::ColdFamily:
            if(m_target_cold){
                const auto& a=*m_target_cold;
                const auto state=m_cold_families.mode(a.family_id);
                lines.push_back(tr(a.calf?"mob.snow_aurochs_calf":"mob.snow_aurochs"));
                lines.push_back("Family #"+std::to_string(a.family_id)+" HP "+format_float("%.1f",a.get_health())+
                    " State: "+(state==Cold_Family::Mode::Calm?"Calm":state==Cold_Family::Mode::Warning?"Warning":"Guard"));
            }
            break;
        case Target_Kind::None:
            break;
    }
    return lines;
}

// --- Взаимодействие игрока (по кадрам) -------------------------------------------------------


float Mobs_Update::aim(const glm::vec3& eye, const glm::vec3& look_dir,float reach) {
    m_target_aquatic=nullptr;m_target_cold=nullptr;
    m_target_boss_part=-1;
    m_target_kind = Target_Kind::None;
    m_target_pig = nullptr;
    m_target_passive = nullptr;
    m_target_horse = nullptr;
    m_target_hostile = nullptr;
    m_target_boss = nullptr;
    m_target_knight = nullptr;
    float best = -1.0f;
    m_target_hit_zone = Mob_Hit_Zone::Torso;
    const auto consider = [&](Mob_Hit_Result hit, Target_Kind kind, Pig* pig, Passive_Animal* passive,
                              Horse* horse, Hostile_Mob* hostile) {
        if (hit && (best < 0.0f || hit.distance < best)) {
            best = hit.distance;
            m_target_hit_zone = hit.zone;
            m_target_kind = kind;
            m_target_pig = pig;
            m_target_passive = passive;
            m_target_horse = horse;
            m_target_hostile = hostile;
            m_target_boss=nullptr;m_target_knight=nullptr;m_target_aquatic=nullptr;
        }
    };

    for (auto& pig : m_pigs) {
        if (pig.get()==m_ridden_pig||pig->is_dying()||glm::distance(eye,pig->get_position())>reach+4.f) continue;
        const Mob_Hit_Result d = pig->raycast_body_part(eye, look_dir, reach);
        consider(d, Target_Kind::Pig, pig.get(), nullptr, nullptr, nullptr);
    }
    for (auto* list : {&m_cows, &m_sheep, &m_chickens}) {
        for (auto& animal : *list) {
            if (animal->is_dying()||glm::distance(eye,animal->get_position())>reach+4.f) continue;
            const Mob_Hit_Result d = animal->raycast_body_part(eye, look_dir, reach);
            consider(d, Target_Kind::Passive, nullptr, animal.get(), nullptr, nullptr);
        }
    }
    // Лошадь, на которой сидим, не целим — хитбокс вокруг камеры мешал бы.
    for (auto& horse : m_horses) {
        if (horse->is_dying() || glm::distance(eye,horse->get_position())>reach+5.f || horse.get() == m_ridden_horse) continue;
        const Mob_Hit_Result d = horse->raycast_body_part(eye, look_dir, reach);
        consider(d, Target_Kind::Horse, nullptr, nullptr, horse.get(), nullptr);
    }
    for (auto& hostile : m_hostiles) {
        if (hostile->is_dying()||glm::distance(eye,hostile->get_position())>reach+4.f) continue;
        const Mob_Hit_Result d = hostile->raycast_body_part(eye, look_dir, reach);
        consider(d, Target_Kind::Hostile, nullptr, nullptr, nullptr, hostile.get());
    }
    for (auto& boss : m_bosses) {
        if (boss->is_dying()||glm::distance(eye,boss->get_position())>reach+12.f) continue;
        const Mob_Hit_Result d = boss->raycast_body_part(eye, look_dir, reach);
        if (d && (best < 0.0f || d.distance < best)) {
            best = d.distance;
            m_target_hit_zone = d.zone;
            m_target_boss_part = d.subpart;
            m_target_kind = Target_Kind::Boss;
            m_target_pig = nullptr;
            m_target_passive = nullptr;
            m_target_horse = nullptr;
            m_target_hostile = nullptr;
            m_target_boss = boss.get();
        }
    }
    for (auto& knight : m_knights) {
        if (knight->is_dying()||glm::distance(eye,knight->get_position())>reach+12.f) continue;
        const Mob_Hit_Result d = knight->raycast_body_part(eye, look_dir, reach);
        if (d && (best < 0.0f || d.distance < best)) {
            best = d.distance;
            m_target_hit_zone = d.zone;
            m_target_kind = Target_Kind::Knight;
            m_target_pig = nullptr;
            m_target_passive = nullptr;
            m_target_horse = nullptr;
            m_target_hostile = nullptr;
            m_target_boss = nullptr;
            m_target_knight = knight.get();
        }
    }
    for(auto& a:m_aquatic) {
        if(a->is_dying()||glm::distance(eye,a->position)>reach+5.f||a.get()==m_ridden_slime)continue;
        auto d=a->model.raycast_body_part(eye,look_dir,reach);
        if(d && (best<0 || d.distance<best)) {
            best=d.distance;m_target_hit_zone=d.zone;m_target_kind=Target_Kind::Aquatic;
            m_target_pig=nullptr;m_target_passive=nullptr;m_target_horse=nullptr;
            m_target_hostile=nullptr;m_target_boss=nullptr;m_target_knight=nullptr;
            m_target_aquatic=a.get();
        }
    }
    m_cold_families.visit([&](Cold_Family::Animal& a){
        if(a.is_dying()||a.effects().has(Status_Effect::Invisibility)||glm::distance(eye,a.get_position())>reach+3.f)return;
        const auto d=a.visual.raycast_body_part(eye,look_dir,reach);
        if(!d||(best>=0.f&&d.distance>=best))return;
        best=d.distance;m_target_hit_zone=d.zone;m_target_kind=Target_Kind::ColdFamily;
        m_target_pig=nullptr;m_target_passive=nullptr;m_target_horse=nullptr;
        m_target_hostile=nullptr;m_target_boss=nullptr;m_target_knight=nullptr;m_target_aquatic=nullptr;
        m_target_cold=&a;
    });
    m_target_distance=best;
    return best;
}

std::optional<Mob_Name_Tag::Label> Mobs_Update::target_name_label() const {
    const auto land=[this](const auto* mob)->std::optional<Mob_Name_Tag::Label> {
        if(!mob||mob->is_dying()||mob->custom_name.empty())return {};
        glm::vec3 lo,hi;
        mob->compute_hitbox(lo,hi);
        return Mob_Name_Tag::Label{{mob->get_position().x,hi.y+.18f,mob->get_position().z},mob->custom_name,m_target_distance};
    };
    switch(m_target_kind){
    case Target_Kind::Pig:return land(m_target_pig);
    case Target_Kind::Passive:return land(m_target_passive);
    case Target_Kind::Horse:return land(m_target_horse);
    case Target_Kind::Hostile:return land(m_target_hostile);
    case Target_Kind::Aquatic:
        if(m_target_aquatic&&!m_target_aquatic->is_dying()&&!m_target_aquatic->custom_name.empty()){
            const auto& m=*m_target_aquatic;
            const float height=Aquatic::get(m.kind).height*(m.pet.baby?.6f:1.f);
            return Mob_Name_Tag::Label{m.position+glm::vec3(0,height+.18f,0),m.custom_name,m_target_distance};
        }
        break;
    default:break;
    }
    return {};
}

bool Mobs_Update::release_lead(Animal_Lead::State& s,glm::vec3 pos,Dropped_Item_Manager& drops){
    try{
        std::function<void()> commit;
        if(!Animal_Lead::release(s,[&]{return drops.prepare_mob_drop(pos,{Animal_Lead::item,1},commit);}))return false;
        if(commit)commit();
        return true;
    }catch(const std::bad_alloc&){return false;}
}

bool Mobs_Update::has_held_leads()const {
    const auto held=[](const auto& list){return std::any_of(list.begin(),list.end(),[](const auto& a){
        return a->leash.mode==Animal_Lead::Mode::Held&&!a->is_dying();
    });};
    return held(m_pigs)||held(m_cows)||held(m_sheep)||held(m_chickens);
}

bool Mobs_Update::use_lead_post(glm::ivec3 cell){
    const auto post=Animal_Lead::post(cell);
    bool changed=false;
    const auto take=[&](const auto& list){for(const auto& a:list){
        if(a->is_dying()||a->leash.mode!=Animal_Lead::Mode::Held)continue;
        if(Animal_Lead::snapped(a->get_position(),post))continue;
        a->leash.mode=Animal_Lead::Mode::Fence;a->leash.anchor=cell;
        changed=true;
    }};
    take(m_pigs);take(m_cows);take(m_sheep);take(m_chickens);
    return changed;
}

void Mobs_Update::append_leads(glm::vec3 player,glm::vec3 look,Chunk_Manager& chunks,std::vector<Animal_Lead::Visual>& out) const{
    const glm::vec3 flat{look.x,0,look.z};
    const auto forward=glm::dot(flat,flat)>.001f?glm::normalize(flat):glm::vec3(0,0,-1);
    const auto hand=player+glm::vec3(0,.76f,0)+forward*.32f+glm::cross(forward,glm::vec3(0,1,0))*.39f;
    const auto push=[&](const auto& list){for(const auto& a:list)if(a->leash&&!a->is_dying()){
        const auto p=a->get_position();const auto d=p-player;
        if(glm::dot(d,d)>36.f*36.f)continue;
        const auto q=glm::ivec3(glm::floor(p+glm::vec3(0,.65f,0)));
        const auto anchor=a->leash.mode==Animal_Lead::Mode::Held?hand:Animal_Lead::post(a->leash.anchor);
        out.push_back({p+glm::vec3(0,.6f,0),anchor,float(chunks.get_packed_light_world(q.x,q.y,q.z))});
    }};
    push(m_pigs);push(m_cows);push(m_sheep);push(m_chickens);
    // Drawing shares the old lead geometry and never emits a rope through
    // terrain (the walking actors still follow their independent trails).
    for(std::size_t i=0;i<m_caravan_count;++i){
        if(i==0&&!m_caravan_guided_on_foot)continue;
        const auto& animal=*m_caravan[i].animal;
        if(animal.is_dying())break;
        const auto p=animal.get_position();
        const auto d=p-player;
        if(glm::dot(d,d)>36.f*36.f)continue;
        const auto neck=p+glm::vec3(0,1.04f,0);
        const auto end=i?m_caravan[i-1].animal->get_position()+glm::vec3(0,1.02f,0):hand;
        if(!caravan_loaded(chunks,neck)||!caravan_loaded(chunks,end)||!has_line_of_sight(chunks,neck,end))continue;
        const auto q=glm::ivec3(glm::floor(neck));
        out.push_back({neck,end,float(chunks.get_packed_light_world(q.x,q.y,q.z))});
    }
}

void Mobs_Update::append_horse_barding(glm::vec3 player,const Chunk_Manager& chunks,
                                      std::vector<Horse_Barding_Visual::Pose>& out) const{
    for(const auto& horse:m_horses){
        if((horse->barding()==Block_Types::Air&&!horse->pack_cargo())||horse->is_dying())continue;
        const auto pos=horse->get_position(),delta=pos-player;
        if(glm::dot(delta,delta)>64.f*64.f)continue;
        const auto light=glm::ivec3(glm::floor(pos+glm::vec3(0,1.25f,0)));
        const auto cc=chunks.get_chunk_coords_for_world(light.x,light.y,light.z);
        if(!chunks.is_chunk_loaded(cc.x,cc.y,cc.z))continue;
        out.push_back({horse->barding_before(),pos,horse->get_yaw_degrees(),horse->barding(),
                       float(chunks.get_packed_light_world(light.x,light.y,light.z)),horse->barding_roll(),bool(horse->pack_cargo())});
    }
}

Mobs_Update::Shear_Result Mobs_Update::shear_at_dispenser(glm::ivec3 cell,Item_Stack& tool,Dropped_Item_Manager& drops) {
    const int limit=effective_max_durability(tool);
    if(tool.type!=Block_Types::Shears||tool.is_empty()||limit<=0||tool.damage>=limit)return Shear_Result::No_Target;
    const glm::vec3 low(cell);
    const glm::vec3 high=low+glm::vec3(1.f);
    for(const auto& sheep:m_sheep){
        if(sheep->is_dying()||sheep->is_baby()||!sheep->has_wool())continue;
        const auto p=sheep->get_position();
        if(glm::any(glm::greaterThan(glm::abs(p-(low+glm::vec3(.5f))),glm::vec3(2.f))))continue;
        glm::vec3 lo,hi;
        sheep->compute_hitbox(lo,hi);
        if(glm::any(glm::lessThanEqual(hi,low))||glm::any(glm::greaterThanEqual(lo,high)))continue;
        try{
            static std::mt19937 wool_rng(std::random_device{}());
            auto rng=wool_rng;
            const int amount=std::uniform_int_distribution<int>(1,3)(rng);
            std::function<void()> publish;
            if(!drops.prepare_mob_drop(p,Item_Stack{sheep->fleece_item(),amount},publish)||!publish)return Shear_Result::Retry;
            if(!sheep->shear())continue;
            publish();
            wool_rng=rng;
            if(++tool.damage>=limit)tool={};
            return Shear_Result::Applied;
        }catch(const std::bad_alloc&){return Shear_Result::Retry;}
    }
    return Shear_Result::No_Target;
}

std::shared_ptr<Block_Entity> Mobs_Update::ridden_pack_cargo()const{
    return m_ridden_horse&&!m_ridden_horse->is_dying()?m_ridden_horse->pack_cargo():nullptr;
}

bool Mobs_Update::pack_cargo_reachable(const std::shared_ptr<Block_Entity>& cargo,glm::vec3 player,const Chunk_Manager& chunks)const{
    if(!cargo||cargo->type!=Block_Entity_Type::Pack_Donkey||cargo->slots.size()!=Block_Entity_Slots::pack_donkey)return false;
    for(const auto& horse:m_horses){
        if(horse->pack_cargo()!=cargo||horse->is_dying())continue;
        const auto p=horse->get_position(),d=p-player;
        if(glm::dot(d,d)>64.f)return false;
        const auto q=glm::ivec3(glm::floor(p));
        const auto c=chunks.get_chunk_coords_for_world(q.x,q.y,q.z);
        return chunks.is_chunk_loaded(c.x,c.y,c.z);
    }
    return false;
}

Mob_Result Mobs_Update::interact(const Mob_Interact_Input& input, Dropped_Item_Manager& drops) {
    Mob_Result result;


    if (!input.block_targets_entity || m_target_kind == Target_Kind::None) return result;
    const bool survival = input.survival;

    // ПКМ: изменение моба и списание принадлежат одному владельцу симуляции.
    // Чат/аудио не участвуют в принятии транзакции.
    if (input.right_click) {
        if (!input.player.alive || (survival && (!input.inventory ||
            input.inventory->get_selected_block()!=input.held_block ||
            (input.held_block!=Block_Types::Air && !input.inventory->has_selected_resource(input.held_block))))) {
            result.cancel_block_actions=true;
            return result;
        }
        const auto use_item=[&](auto&& edit) {
            try {
                if (!survival) return edit();
                return input.inventory && input.inventory->use_selected_after_commit(input.held_block,edit);
            } catch(const std::bad_alloc&) { return false; }
        };
        const auto feedback=[&](auto&& make_text) noexcept {
            try { if(input.chat) input.chat(make_text()); } catch(...) { /* игровое состояние уже принято */ }
        };
        if(m_target_kind==Target_Kind::Pig&&m_target_pig){
            auto& pig=*m_target_pig;
            using B=Block_Types;
            const auto explain=[&](const char* key,const char* trace){
                feedback([&]{return tr(key);});
                pig_ride_trace(trace);
            };
            if(input.held_block==B::Trail_Saddle){
                result.cancel_block_actions=true;
                if(!input.player.can_mount_pig||!survival||is_riding())return result;
                if(pig.saddled()){explain("pig_ride.already_saddled","Already saddled");return result;}
                if(pig.is_baby()||pig.is_dying()||pig.leash){
                    explain("pig_ride.adult_required","Adult required");return result;
                }
                // The fitted model owns one plain saddle, never converting or
                // erasing custom names or other attached inventory metadata.
                if(input.held_stack.count!=1||!Item_Stack_Transfer::same(input.held_stack,trail_saddle())){
                    explain("pig_ride.plain_required","Modified saddle refused");return result;
                }
                if(use_item([&]{pig.set_saddled(true);return true;})){
                    result.sound(Audio::Sound::Cloth,pig.get_position(),.65f,2);
                    explain("pig_ride.saddled","Saddled");
                }
                return result;
            }
            if(pig.saddled()&&!pig.is_dying()&&!is_riding()&&
               (input.held_block==B::Air||input.held_block==B::Root_Guide)){
                result.cancel_block_actions=true;
                if(!input.player.can_mount_pig||!survival)return result;
                if(input.player.sneaking){
                    if(input.held_block!=B::Air||!input.inventory)return result;
                    if(input.inventory->try_add_stack_exact(trail_saddle())){
                        pig.set_saddled(false);
                        result.sound(Audio::Sound::Cloth,pig.get_position(),.65f,2);
                        explain("pig_ride.saddle_returned","Saddle returned");
                    }else explain("pig_ride.no_room","No room for saddle");
                    return result;
                }
                if(pig.leash)return result;
                const auto seat=pig.get_seat_position();
                if(!input.world||!input.blocked||input.blocked(seat)||!pig.rider_clear_at(pig.get_position(),*input.world)){
                    explain("pig_ride.no_clearance","Seat blocked");return result;
                }
                pig.stop_ride_boost();
                m_ridden_pig=&pig;m_last_seat_position=seat;m_dismount_requested=false;m_ride_input={};
                result.set_riding=true;result.riding=true;result.set_player_position=true;result.player_position=seat;
                explain("pig_ride.guide_hint","Mounted");
                return result;
            }
        }
        if(m_target_kind==Target_Kind::Horse && m_target_horse){
            auto& horse=*m_target_horse;
            if(horse.is_pack_animal()&&input.player.sneaking&&input.held_block==Animal_Lead::item){
                result.cancel_block_actions=true;
                const auto explain=[&](const char* key,const char* trace,int count=0){
                    feedback([&]{return tr(key);});
                    caravan_trace(trace,count);
                };
                if(!survival||is_riding()||!input.player.caravan_guide||!input.world)return result;
                const int index=caravan_index(&horse);
                if(index>=0){
                    release_caravan_from(static_cast<std::size_t>(index));
                    result.sound(Audio::Sound::Cloth,horse.get_position(),.65f,2);
                    if(index==0)explain("pack_caravan.dismissed","Disbanded");
                    else explain("pack_caravan.tail_released","Tail released");
                    return result;
                }
                if(!eligible_caravan_pack(horse)||horse.has_rider()||!caravan_loaded(*input.world,horse.get_position())){
                    explain("pack_caravan.need_pack","Invalid pack");return result;
                }
                if(m_caravan_count>=static_cast<std::size_t>(Pack_Caravan::clamp_limit(input.player.caravan_limit))){
                    explain("pack_caravan.full","Limit");return result;
                }
                const auto from=horse.get_position()+glm::vec3(0,1,0);
                const auto end=m_caravan_count?m_caravan[m_caravan_count-1].animal->get_position()+glm::vec3(0,1,0):
                    input.player.position+glm::vec3(0,1,0);
                const auto d=end-from;
                if(glm::dot(d,d)>Pack_Caravan::join_distance*Pack_Caravan::join_distance||std::abs(d.y)>2.2f||
                   !caravan_loaded(*input.world,end)||!has_line_of_sight(*input.world,from,end)){
                    explain("pack_caravan.too_far","Too far");return result;
                }
                auto& link=m_caravan[m_caravan_count];
                link={};link.animal=&horse;
                ++m_caravan_count;
                result.sound(Audio::Sound::Cloth,horse.get_position(),.65f,2);
                if(m_caravan_count==1)explain("pack_caravan.started","Started");
                else explain("pack_caravan.added","Linked",static_cast<int>(m_caravan_count));
                return result;
            }
            if(horse.is_mule()&&Horse::accepts_food(input.held_block)){
                result.cancel_block_actions=true;
                feedback([]{return tr("pack_mule.sterile");});
                if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Pack Mule] Breeding food refused");}catch(...){}
                return result;
            }
            if(horse.is_pack_animal()&&input.held_block==Block_Types::Chest){
                result.cancel_block_actions=true;
                if(horse.pack_cargo()){
                    feedback([]{return tr("pack_donkey.already_loaded");});
                    return result;
                }
                if(!horse.can_attach_pack()||is_riding()){
                    feedback([]{return tr("pack_donkey.requires_adult");});
                    return result;
                }
                if(survival&&!Item_Stack_Transfer::same(input.held_stack,Item_Stack{Block_Types::Chest,1}))return result;
                if(use_item([&]{return horse.attach_pack();})){
                    result.sound(Audio::Sound::Chest,horse.get_position(),.7f,2);
                    feedback([]{return tr("pack_donkey.attached");});
                    if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Pack Donkey] Panniers attached");}catch(...){}
                }
                return result;
            }
            if(horse.is_pack_animal()&&input.player.sneaking&&input.held_block==Block_Types::Air&&
               horse.is_tamed()&&!horse.is_baby()&&!horse.is_dying()&&!horse.has_rider()&&!is_riding()){
                result.cancel_block_actions=true;
                if(horse.pack_cargo())result.pack_cargo=horse.pack_cargo();
                else feedback([]{return tr("pack_donkey.attach_first");});
                return result;
            }
            if(Horse_Barding::is(input.held_block)){
                result.cancel_block_actions=true;
                if(horse.is_pack_animal()||!horse.is_tamed()||horse.is_baby()||horse.is_dying()||horse.has_rider()||is_riding()){
                    feedback([]{return tr("horse.barding.tame_required");});
                    return result;
                }
                if(horse.barding()!=Block_Types::Air){
                    feedback([]{return tr("horse.barding.occupied");});
                    return result;
                }
                // Slots hold a tier only. Never discard unexpected stack metadata.
                if(survival&&(input.held_stack.count!=1||
                   !Item_Stack_Transfer::same(input.held_stack,Item_Stack{input.held_block,1})))return result;
                if(use_item([&]{return horse.equip_barding(input.held_block);})){
                    result.sound(Audio::Sound::Cloth,horse.get_position(),.65f,2);
                    feedback([]{return tr("horse.barding.equipped");});
                    if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Horse Barding] Equipped");}catch(...){}
                }
                return result;
            }
            if(input.player.sneaking&&input.held_block==Block_Types::Air&&
               horse.barding()!=Block_Types::Air&&!horse.is_dying()&&!horse.has_rider()&&!is_riding()){
                result.cancel_block_actions=true;
                bool returned=false;
                try {returned=input.inventory&&input.inventory->try_add_stack_exact({horse.barding(),1});}
                catch(const std::bad_alloc&) {}
                if(returned){
                    horse.clear_barding();
                    result.sound(Audio::Sound::Cloth,horse.get_position(),.65f,2);
                    feedback([]{return tr("horse.barding.removed");});
                    if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Horse Barding] Removed");}catch(...){}
                }else feedback([]{return tr("horse.barding.no_room");});
                return result;
            }
        }
        if(input.held_block==Animal_Lead::item||input.held_block==Block_Types::Air){
            const auto apply=[&](auto* mob){
                if(!mob||mob->is_dying())return false;
                if constexpr(requires{mob->bird_carried();})if(mob->bird_carried())return input.held_block==Animal_Lead::item;
                if(mob->leash){
                    if(release_lead(mob->leash,mob->get_position(),drops)){
                        mob->lead_goal({});
                        result.sound(Audio::Sound::Cloth,mob->get_position(),.6f,2);
                        feedback([]{return tr("lead.removed");});
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Lead] Released");
                    }
                    return true;
                }
                if(input.held_block!=Animal_Lead::item)return false;
                if(use_item([&]{mob->leash={Animal_Lead::Mode::Held,survival,{}};return true;})){
                    result.sound(Audio::Sound::Cloth,mob->get_position(),.6f,2);
                    feedback([]{return tr("lead.attached");});
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Lead] Attached");
                }
                return true;
            };
            if((m_target_kind==Target_Kind::Pig&&apply(m_target_pig))||(m_target_kind==Target_Kind::Passive&&apply(m_target_passive))){
                result.cancel_block_actions=true;return result;
            }
        }
        if(input.held_block==Block_Types::Iron_Bucket && m_target_passive &&
           Milk_Use::can_milk(m_target_passive->kind()==Passive_Kind::Cow,
                              !m_target_passive->is_baby(),!m_target_passive->is_dying())) {
            result.cancel_block_actions=true;
            if(input.inventory&&Milk_Use::fill_bucket(*input.inventory))
                result.sound(Audio::Sound::Splash,m_target_passive->get_position(),.5f,2);
            return result;
        }
        // Ordinary nearest-body right-click: never searches for fungal mobs
        // behind the nearest actor or an opaque block hit by the same ray.
        if(input.held_block==Block_Types::Wooden_Bowl&&m_target_kind==Target_Kind::Aquatic&&
           m_target_aquatic&&m_target_aquatic->kind==Aquatic::Kind::Sporeback){
            const auto& spore=*m_target_aquatic;
            result.cancel_block_actions=true;
            if(input.inventory&&!spore.effects().has(Status_Effect::Invisibility)&&
               Sporeback_Provision::fill_bowl(*input.inventory,true,!spore.pet.baby,!spore.is_dying(),survival)){
                result.sound(Audio::Sound::Splash,spore.position,.5f,2);
                if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Sporeback] Filled mushroom stew");}catch(...){}
            }
            return result;
        }
        if(input.held_block==Block_Types::Mob_Name_Tag){
            result.cancel_block_actions=true;
            std::string* name=nullptr;
            glm::vec3 pos{};
            const auto select=[&](auto* mob){
                if(mob&&!mob->is_dying()){name=&mob->custom_name;pos=mob->get_position();}
            };
            switch(m_target_kind){
            case Target_Kind::Pig:select(m_target_pig);break;
            case Target_Kind::Passive:select(m_target_passive);break;
            case Target_Kind::Horse:select(m_target_horse);break;
            case Target_Kind::Hostile:select(m_target_hostile);break;
            case Target_Kind::Aquatic:select(m_target_aquatic);break;
            default:break; // bosses use their fixed encounter titles
            }
            // Apply the selected physical stack, not just a matching item ID.
            const auto apply=[&]{
                return Mob_Name_Tag::apply(name,input.held_stack,use_item);
            };
            try {
                if(apply()) result.sound(Audio::Sound::Click,pos,.65f,2);
            } catch(const std::bad_alloc&) {}
            return result;
        }
        if(m_target_aquatic && !m_target_aquatic->is_dying()){
            auto& a=*m_target_aquatic;auto& pet=a.pet;
            const bool tameable=Aquatic::tamable(a.kind);
            // Оцелот может доверять игроку, но не превращается в домашнего кота.
            if(a.kind==Aquatic::Kind::Ocelot&&!a.trusted&&Fish_Food::raw(input.held_block)){
                result.cancel_block_actions=true;
                if(use_item([&]{
                    if(!survival||std::uniform_int_distribution<int>(0,2)(m_aquatic_rng)==0){
                        a.trusted=true;a.owned=true;a.panic=0;a.think=0;
                    } return true; // неудачная попытка тоже расходует корм
                })) {
                    feedback([&]{return a.trusted?"Ocelot now trusts you":"Ocelot is still wary";});
                    result.sound(Audio::Sound::Cat,a.position,.85f,2);
                } return result;
            }
            const auto action=Pets::action(tameable,Aquatic::tame_food(a.kind,input.held_block),Aquatic::breed_food(a.kind,input.held_block),pet,a.health<Aquatic::get(a.kind).hp);
            const auto cue=a.kind==Aquatic::Kind::Dog?Audio::Sound::Dog:a.kind==Aquatic::Kind::Cat?Audio::Sound::Cat:
                           a.kind==Aquatic::Kind::CrestedWhistler?Audio::Sound::Bird:Audio::Sound::Eat;
            if(action!=Pets::Feed::None){
                result.cancel_block_actions=true;
                if(use_item([&]{
                    if(action==Pets::Feed::Tame){
                        if(!survival||std::uniform_int_distribution<int>(0,2)(m_aquatic_rng)==0){pet.tamed=true;a.owned=true;a.panic=0;a.think=0;}
                    }else if(action==Pets::Feed::Heal)a.health=std::min(Aquatic::get(a.kind).hp,a.health+4.f);
                    else pet.love=Pets::love_ticks;
                    return true;
                })){
                    if(action==Pets::Feed::Tame)feedback([&]{return pet.tamed?"Pet tamed! Right click with empty hand: sit/follow":"Not tamed yet";});
                    else if(action==Pets::Feed::Breed)feedback([]{return "Ready to breed";});
                    result.sound(cue,a.position,.85f,2);
                } return result;
            }
            if(pet.tamed&&input.held_block==Block_Types::Air){pet.sitting=!pet.sitting;a.velocity=a.desired=glm::vec3(0);a.think=0;result.cancel_block_actions=true;result.sound(cue,a.position);feedback([&]{return pet.sitting?"Pet: stay":"Pet: follow";});return result;}
            if((tameable&&Aquatic::tame_food(a.kind,input.held_block))||Aquatic::breed_food(a.kind,input.held_block)){result.cancel_block_actions=true;return result;}
        }
        if(m_target_aquatic && !m_target_aquatic->is_dying() && m_target_aquatic->kind==Aquatic::Kind::SlimeJellyfish){
            auto& a=*m_target_aquatic;
            result.cancel_block_actions=true;
            if(input.held_block==Block_Types::Chest){
                if(use_item([&]{
                    auto cargo=a.cargo ? a.cargo : std::make_shared<Block_Entity>();
                    if(!Aquatic::attach_chest(*cargo))return false;
                    a.cargo=std::move(cargo);a.owned=true;return true;
                }))result.sound(Audio::Sound::Chest,a.position);
                feedback([&]{return "Cargo chests: "+std::to_string(a.cargo?a.cargo->slots.size()/27:0)+" / 3";});
            }else if(!is_riding() && (!input.blocked||!input.blocked(a.seat()))){
                m_ridden_slime=&a;a.owned=true;m_last_seat_position=a.seat();m_dismount_requested=false;
                result.set_riding=true;result.riding=true;result.set_player_position=true;result.player_position=a.seat();
            }
            return result;
        }
        if(m_target_passive&&m_target_passive->kind()==Passive_Kind::Sheep){
            const int color=Sheep_Fleece::dye_color(input.held_block);
            if(color>=0){
                result.cancel_block_actions=true;
                auto& sheep=*m_target_passive;
                if(use_item([&]{return sheep.dye_fleece(uint8_t(color));})){
                    result.sound(Audio::Sound::Cloth,sheep.get_position(),.6f,2);
                    if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Sheep] Dyed");}catch(...){}
                }
                return result;
            }
        }
        // Стрижка: сначала готовим дроп, затем меняем овцу и публикуем шерсть.
        if (m_target_passive && m_target_passive->kind() == Passive_Kind::Sheep && input.held_block == Block_Types::Shears) {
            result.cancel_block_actions=true;
            auto& sheep=*m_target_passive;
            if(sheep.is_dying()||sheep.is_baby()||!sheep.has_wool())return result;
            try {
                if(survival){
                    const auto tool=input.inventory->get_selected_stack();
                    const int max=effective_max_durability(tool);
                    if(max<=0 || tool.damage>=max)return result;
                }
                static std::mt19937 wool_rng(std::random_device{}());
                auto rng=wool_rng;
                const int amount=std::uniform_int_distribution<int>(1,3)(rng);
                std::function<void()> publish;
                if(!drops.prepare_mob_drop(sheep.get_position(),Item_Stack{sheep.fleece_item(),amount},publish)||!publish||!sheep.shear())return result;
                publish();wool_rng=rng;
                if(survival && input.inventory->damage_selected_tool(1))result.sound(Audio::Sound::ToolBreak,input.player.position,.8f,3);
                feedback([&]{return "Sheep sheared: +"+std::to_string(amount)+" "+get_block_props(sheep.fleece_item()).name;});
            }catch(const std::bad_alloc&) { /* подготовка дропа/визуального состояния отказала */ }
            return result;
        }
        bool fed = false;
        if (m_target_pig && !m_target_pig->is_dying() && Pig::accepts_food(input.held_block) && m_target_pig->breeding().can_be_fed()) {
            result.cancel_block_actions=true;
            fed=use_item([&]{m_target_pig->breeding().start_love();return true;});
        } else if (m_target_passive && !m_target_passive->is_dying() && m_target_passive->accepts_food(input.held_block) && m_target_passive->breeding().can_be_fed()) {
            result.cancel_block_actions=true;
            fed=use_item([&]{m_target_passive->breeding().start_love();return true;});
        } else if (m_target_horse && !m_target_horse->is_dying() && Horse::accepts_food(input.held_block) &&
                   (!m_target_horse->is_pack_donkey()||input.held_block!=Block_Types::Raw_Horse_Meat)) {
            if(m_target_horse->breeding().can_be_fed()){
                result.cancel_block_actions=true;
                fed=use_item([&]{return m_target_horse->feed(input.held_block);});
                if(fed&&std::getenv("OPTICRAFT_CMDFILE"))try{
                    LOG_INFO(std::string("[Equine] Fed ")+Equine::name(m_target_horse->equine_kind())+
                             " "+std::to_string(unsigned(input.held_block)));
                }catch(...){}
                if(fed&&!m_target_horse->is_pack_donkey())feedback([&]{return std::string("Horse ate: ")+get_block_props(input.held_block).name;});
                return result;
            }
        }
        if (fed || result.cancel_block_actions) return result;
        if(m_target_horse && !m_target_horse->is_dying() && !is_riding() && !m_target_horse->is_baby()) {
            if(caravan_index(m_target_horse)>0){
                result.cancel_block_actions=true;
                feedback([]{return tr("pack_caravan.leader_only");});
                caravan_trace("Leader only");
                return result;
            }
            result=mount(*m_target_horse,input.player);
        }
    }

    // --- Удар (ЛКМ) -------------------------------------------------------------------------
    if (input.left_click && (input.projectile_damage>0.f||m_attack_cooldown == 0)) {
        // Оружие/инструмент в руке задаёт свою перезарядку и свой коэффициент скорости; кулак — по Config.
        const Block_Properties* held_props = nullptr;
        if (survival && !input.held_stack.is_empty()) held_props = &get_block_props(input.held_stack.type);
        const bool armed = held_props && held_props->attack_damage > 0.0f;

        if(input.projectile_damage<=0.f)m_attack_cooldown = std::max(1u, Tick::cooldown_ticks((armed && held_props->attack_cooldown >= 0.0f)
            ? held_props->attack_cooldown : Config::player_attack_cooldown));
        if(input.projectile_damage<=0.f)result.exhaustion += Config::exhaustion_attack;

        // Урон: в Creative — с одного удара; в Survival — кулак или оружие/инструмент в руке.
        float damage = Config::player_fist_damage;
        if (armed) damage = std::max(damage, held_props->attack_damage) + 0.75f * input.held_stack.enchant_sharpness;
        const auto specialty=m_target_hostile?
            Melee_Specialty::for_swing(Melee_Specialty::family(m_target_hostile->kind()),input.held_stack,
                armed&&survival&&input.player.alive&&input.block_targets_entity&&
                input.projectile_damage<=0.f&&!input.uncredited_projectile&&!input.projectile_effect&&
                input.held_stack.type==input.held_block):Melee_Specialty::Strike{};
        damage+=specialty.extra_damage(); // same speed, Might, part, armor and admission as a normal swing
        // Скорость игрока добавляет урону сверх ходьбы; потолка нет. Коэффициент — у оружия.
        const float speed_scale = armed ? held_props->speed_damage_scale : 1.0f;
        const float over_walk = std::max(0.0f, input.player.horizontal_speed - Config::player_move_speed);
        damage *= 1.0f + over_walk * Config::melee_speed_bonus_per_speed * speed_scale;
        // Creative mode stays instant-kill; only survival damage is regional.
        if(input.projectile_damage>0.f)damage=input.projectile_damage;
        else if(survival){
            damage=std::max(0.f,damage+input.player.melee_strength);
            if(damage==0.f)return result;
        }
        damage *= mob_hit_zone_damage_multiplier(m_target_hit_zone);

        static std::mt19937 s_drop_rng(std::random_device{}());
        bool hit = false;
        float health_before = 0.0f;
        glm::vec3 attacked_position(0.0f);
        // Admission is invoked only for effective lethal damage, after armor and shields.
        const auto strike_at = [&](glm::vec3 position,auto&& damage_target,auto&& build_reward,
                                   bool repay_in_creative,bool& occurred) {
            std::function<void()> publish;
            bool rejected = false;
            auto admit = [&]() {
                if(!survival&&!repay_in_creative)return true;
                try {
                    auto rng = s_drop_rng;
                    const auto roll = [&](int lo,int hi) { return std::uniform_int_distribution<int>(lo,hi)(rng); };
                    std::vector<Item_Stack> loot;
                    int xp = 0;
                    build_reward(roll,loot,xp);
                    if (drops.prepare_mob_rewards(position,loot,xp,publish)) {
                        s_drop_rng = rng;
                        return true;
                    }
                } catch (const std::bad_alloc&) {}
                rejected = true;
                return false;
            };
            const bool killed = damage_target(Death_Admission::from(admit));
            if (killed && publish) publish();
            if (rejected) occurred = false;
            return killed;
        };
        const auto strike=[&](auto&& damage_target,auto&& build_reward,bool repay_in_creative=false){
            return strike_at(attacked_position,damage_target,build_reward,repay_in_creative,hit);
        };
        bool tip_physical_landed=false;
        const auto hit_with_tip=[&](auto& target,Death_Admission gate,auto&& physical) {
            const float before=target.get_health();
            if(physical(gate))return true;
            if(!input.projectile_effect||!input.projectile_effect->instant()||target.is_dying()||
               target.get_health()>=before)return false;
            tip_physical_landed=true;
            const int delta=instant_health_delta(*input.projectile_effect,potion_undead(target));
            return instant_potion_hp(target,delta,input.player.position,&drops,&gate,survival&&!input.uncredited_projectile);
        };
        const int looting = std::clamp(input.held_stack.enchant_looting,0,3);
        // Direct and swept ordinary hostiles use the same admission/loot
        // path. A rejected death on one secondary must not cancel the main hit.
        const auto strike_hostile=[&](Hostile_Mob& target,float amount,bool& occurred){
            if(strike_at(target.get_position(),[&](Death_Admission gate){
                return hit_with_tip(target,gate,[&](Death_Admission a){return target.take_damage(amount,input.player.position,a);});
            },
                [&](auto roll,auto& loot,int& xp){
                    append_hostile_combat_reward(target,roll,loot,xp,survival,!input.uncredited_projectile,looting);
                },target.has_recoverable_armor(),occurred))note_hostile_death(target);
        };
        if(m_target_cold){
            auto& a=*m_target_cold;
            attacked_position=a.get_position();health_before=a.get_health();
            hit=true;
            const float dealt=survival||input.projectile_damage>0.f?damage:1000.f;
            hit_with_tip(a,{},[&](Death_Admission gate){return a.take_damage(dealt,input.player.position,gate);});
        }else if (m_target_aquatic) {
            auto& a=*m_target_aquatic;
            hit=true; health_before=a.health; attacked_position=a.position;
            if (strike([&](Death_Admission gate){
                return hit_with_tip(a,gate,[&](Death_Admission g){
                    return a.take_damage((survival||input.projectile_damage>0.f)?damage:1000.f,input.player.position,g);
                });
            },
                [&](auto roll,auto& loot,int& xp){
                if(a.kind==Aquatic::Kind::Rabbit){
                    const auto& st=Aquatic::get(a.kind);
                    const float scale=a.pet.baby?.6f:1.f;
                    const bool heated=input.world&&Environment_Damage::contact_body(
                        *input.world,a.position,st.radius*scale,st.height*scale,a.effects())>0;
                    const auto r=Rabbit_Loot::roll(roll,a.pet.baby,heated,!input.uncredited_projectile,looting);
                    xp=r.xp;
                    Rabbit_Loot::publish(r,[&](Block_Types b,int n){loot.push_back({b,n});});
                    return;
                }
                xp=roll(1,3);
                if(survival&&a.kind==Aquatic::Kind::Fish) loot.push_back(Item_Stack{Block_Types::Raw_Fish,1});
                if(survival&&a.kind==Aquatic::Kind::GiantJellyfish&&a.reef_post&&!input.uncredited_projectile){
                    Ocean_Jellies::loot(roll,looting,[&](Block_Types type,int n){loot.push_back({type,n});});
                    xp=4;
                }
                if(survival&&a.kind==Aquatic::Kind::Squid)
                    loot.push_back({Block_Types::Black_Dye,Classic_Hostile_Loot::count(roll,looting,1,3)});
                if(survival&&a.kind==Aquatic::Kind::Sporeback){
                    loot.push_back(Item_Stack{Block_Types::Mushroom,roll(1,2)});
                    if(roll(1,4)==1)loot.push_back(Item_Stack{Block_Types::Glow_Berry,1});
                }
                })) {
                    if(a.reef_post)m_reef_restock_ticks=900;
                    else m_aquatic_spawn_ticks=100;
                }
        } else if (m_target_pig) {
            health_before = m_target_pig->get_health();
            attacked_position = m_target_pig->get_position();
            const float d = (survival||input.projectile_damage>0.f) ? damage : Config::pig_max_health * 100.0f;
            hit = true;
            if (strike([&](Death_Admission gate){return hit_with_tip(*m_target_pig,gate,[&](Death_Admission a){
                    return m_target_pig->take_damage(d,input.player.position,a);
                });},
                [&](auto roll,auto& loot,int& xp){
                xp=roll(1,3);
                if (survival) {
                    loot.push_back(Item_Stack{Block_Types::Raw_Porkchop, roll(Config::pig_drop_min, Config::pig_drop_max + looting)});
                }
                })) {m_pig_respawn_cooldown = Config::pig_respawn_delay;}
        } else if (m_target_passive) {
            health_before = m_target_passive->get_health();
            attacked_position = m_target_passive->get_position();
            const Passive_Stats& st = m_target_passive->stats();
            const float d = (survival||input.projectile_damage>0.f) ? damage : st.max_health * 100.0f;
            hit = true;
            if (strike([&](Death_Admission gate){return hit_with_tip(*m_target_passive,gate,[&](Death_Admission a){
                    return m_target_passive->take_damage(d,input.player.position,a);
                });},
                [&](auto roll,auto& loot,int& xp){
                const bool is_sheep=m_target_passive->kind()==Passive_Kind::Sheep;
                xp=is_sheep&&(m_target_passive->is_baby()||input.uncredited_projectile)?0:roll(1,3);
                if(survival&&is_sheep){
                    const auto& sheep=*m_target_passive;
                    const float scale=sheep.breeding().size_factor();
                    const bool heated=input.world&&Environment_Damage::contact_body(*input.world,
                        attacked_position,st.width*.5f*scale,st.height*scale,sheep.effects())>0;
                    Sheep_Meat::publish(roll,sheep.is_baby(),heated,looting,
                        sheep.has_wool()?sheep.fleece_item():Block_Types::Air,
                        [&](Item_Stack item){loot.push_back(item);});
                }else if(survival&&st.drop_item!=Block_Types::Air){
                    loot.push_back({st.drop_item,roll(st.drop_min,st.drop_max+looting)});
                }
                if (survival && m_target_passive->kind() == Passive_Kind::Chicken)
                    loot.push_back(Item_Stack{Block_Types::Feather,roll(1,2)});
                if (survival && m_target_passive->kind() == Passive_Kind::Cow) {
                    loot.push_back(Item_Stack{Block_Types::Leather, roll(Config::cow_leather_min, Config::cow_leather_max)});
                }
                })) {if(!m_target_passive->raid_id())m_passive_respawn_cooldown[index_of(m_target_passive->kind())] = st.respawn_delay;}
            if(const auto id=m_target_passive->raid_id();id&&m_target_passive->get_health()<health_before){
                if(std::getenv("OPTICRAFT_BIRD_RAID_TRACE"))
                    LOG_INFO("[BirdRaid] Hit id="+std::to_string(id)+" role=bird before="+
                        std::to_string(health_before)+" after="+std::to_string(m_target_passive->get_health()));
                if(m_target_passive->is_dying())unlink_bird_raid(id,"death");
            }
        } else if (m_target_horse) {
            health_before = m_target_horse->get_health();
            attacked_position = m_target_horse->get_position();
            const float d = (survival||input.projectile_damage>0.f) ? damage : Config::horse_max_health * 100.0f;
            hit = true;
            if (strike([&](Death_Admission gate){return hit_with_tip(*m_target_horse,gate,[&](Death_Admission a){
                    return m_target_horse->take_damage(d,input.player.position,a);
                });},
                [&](auto roll,auto& loot,int& xp){
                xp=roll(1,3);
                if (survival) {
                    loot.push_back(Item_Stack{Block_Types::Raw_Horse_Meat, roll(Config::horse_drop_min, Config::horse_drop_max + looting)});
                    loot.push_back(Item_Stack{Block_Types::Leather, roll(Config::horse_leather_min, Config::horse_leather_max)});
                }
                })) {
                    m_horse_respawn_cooldown = Config::horse_respawn_delay;
                    drop_pending_barding(*m_target_horse,drops);
                    drop_pending_pack(*m_target_horse,drops);
                }
        } else if (m_target_hostile) {
            auto& primary=*m_target_hostile;
            health_before=primary.get_health();
            attacked_position=primary.get_position();
            const float raw=(survival||input.projectile_damage>0.f)?damage:primary.stats().max_health*100.f;
            hit=true;
            const auto linked=primary.compound_id();
            strike_hostile(primary,raw,hit);
            if(specialty&&hit&&primary.get_health()<health_before)try{
                const float slow=specialty.slow_seconds(true,!primary.is_dying());
                if(slow>0.f)primary.effects().apply(Status_Effect::Slowness,slow,Melee_Specialty::slow_amplifier);
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(std::string("[Melee Specialty] kind=")+
                    (specialty.target==Melee_Specialty::Family::Undead?"dawn":"carapace")+
                    " rank="+std::to_string(specialty.rank)+" mob="+std::to_string(int(primary.kind()))+
                    " before="+std::to_string(health_before)+" after="+std::to_string(primary.get_health())+
                    " slow="+std::to_string(slow));
            }catch(const std::bad_alloc&){}
            if(primary.kind()==Hostile_Kind::StormRider&&primary.get_health()<health_before&&std::getenv("OPTICRAFT_STORM_RAID_TRACE")){
                const auto p=primary.get_position();
                LOG_INFO("[StormRaid] RiderHit pos="+std::to_string(p.x)+","+std::to_string(p.y)+","+std::to_string(p.z)+
                    " before="+std::to_string(health_before)+" after="+std::to_string(primary.get_health()));
            }
            if(linked&&primary.kind()==Hostile_Kind::EmberScrapper&&primary.get_health()<health_before&&std::getenv("OPTICRAFT_BIRD_RAID_TRACE"))
                LOG_INFO("[BirdRaid] Hit id="+std::to_string(linked)+" role=rider before="+
                    std::to_string(health_before)+" after="+std::to_string(primary.get_health()));
            if(linked&&primary.kind()!=Hostile_Kind::EmberScrapper&&primary.get_health()<health_before&&std::getenv("OPTICRAFT_WEB_RIDER_TRACE"))
                LOG_INFO("[WebRider] Hit id="+std::to_string(linked)+" role="+
                    (primary.kind()==Hostile_Kind::Spider?"spider":"rider")+" before="+
                    std::to_string(health_before)+" after="+std::to_string(primary.get_health()));
            if(primary.is_dying()&&linked){
                if(primary.kind()==Hostile_Kind::EmberScrapper)unlink_bird_raid(linked,"death");
                else unlink_web_pair(linked,"death");
            }
            if(hit&&primary.get_health()<health_before&&survival&&input.projectile_damage<=0.f&&
               !input.uncredited_projectile&&!input.projectile_effect&&input.sword_sweep_ready&&input.world&&
               input.player.alive&&armed&&held_props->tool_type==Tool_Type::Sword&&
               input.held_stack.type==input.held_block&&input.held_stack.count==1&&
               Sword_Sweep::steady_speed(input.player.horizontal_speed,Config::player_move_speed)){
                struct Candidate {Hostile_Mob* mob=nullptr;float rank=0.f;};
                std::array<Candidate,Sword_Sweep::max_targets> nearest{};
                std::size_t count=0;
                for(const auto& other:m_hostiles){
                    if(other.get()==&primary||other->is_dying())continue;
                    const auto rank=Sword_Sweep::distance_rank(input.player.position,input.look_dir,
                                                                attacked_position,other->get_position());
                    if(!rank)continue;
                    std::size_t at=0;
                    while(at<count&&nearest[at].rank<=*rank)++at;
                    if(at>=nearest.size())continue;
                    glm::vec3 low,high;
                    other->compute_hitbox(low,high);
                    if(!has_line_of_sight(*input.world,input.eye,(low+high)*.5f))continue;
                    for(std::size_t i=std::min(count,nearest.size()-1);i>at;--i)nearest[i]=nearest[i-1];
                    nearest[at]={other.get(),*rank};
                    count=std::min(count+1,nearest.size());
                }
                const auto secondary_damage=Sword_Sweep::damage(input.held_stack.enchant_sweep);
                for(std::size_t i=0;i<count;++i){
                    auto& victim=*nearest[i].mob;
                    const float previous=victim.get_health();
                    bool occurred=true;
                    strike_hostile(victim,secondary_damage,occurred);
                    if(occurred&&victim.get_health()<previous)++result.swept_hostiles;
                }
                if(result.swept_hostiles&&std::getenv("OPTICRAFT_CMDFILE"))try{
                    LOG_INFO("[Wide Swing] secondary="+std::to_string(result.swept_hostiles)+
                             " raw="+std::to_string(secondary_damage));
                }catch(...){}
            }
        } else if (m_target_boss) {
            health_before = m_target_boss->get_health();
            attacked_position = m_target_boss->get_position();
            // В креативе босс умирает от одного удара: иначе его нельзя проверить без выживания.
            const float d = (survival||input.projectile_damage>0.f) ? damage : boss_stats(m_target_boss->kind()).max_health * 100.0f;
            hit = true;
            const auto kind=m_target_boss->kind();
            if (kind==Boss_Kind::Sun_Princess||kind==Boss_Kind::Moon_Princess) {
                if(hit_with_tip(*m_target_boss,{},[&](Death_Admission a){
                    return m_target_boss->take_damage(d,input.player.position,m_target_boss_part,a);
                }))set_celestial_reward(*m_target_boss,input.projectile_damage<=0.f||survival,survival);
            } else if(kind==Boss_Kind::Rift_Watch){
                hit_with_tip(*m_target_boss,{},[&](Death_Admission){
                    return damage_rift_watch(*m_target_boss,d,input.player.position,&drops,survival&&!input.uncredited_projectile);
                });
            } else if (strike([&](Death_Admission gate){
                return hit_with_tip(*m_target_boss,gate,[&](Death_Admission a){
                    return m_target_boss->take_damage(d,input.player.position,m_target_boss_part,a);
                });
            },[](auto roll,auto&,int& xp){xp=roll(30,50);}))
                m_celestial_progress.note_player_win(false,false);
        } else if (m_target_knight) {
            health_before = m_target_knight->get_health();
            attacked_position = m_target_knight->get_position();
            const float d = (survival||input.projectile_damage>0.f) ? damage : Knight_Ai::MAX_HEALTH * 100.0f;
            hit = true;
            const bool defeated=strike([&](Death_Admission gate){return hit_with_tip(*m_target_knight,gate,[&](Death_Admission a){
                    return m_target_knight->take_damage(d,input.player.position,a);
                });},
                [survival](auto roll,auto& loot,int& xp){
                    loot.emplace_back(Thorn_Crown::item,1);
                    if (survival) xp=roll(30,50);
                },true);
            if(defeated)m_celestial_progress.note_player_win(false,false);
            if(hit&&!m_target_knight->is_dying())try {m_target_knight->observe_player_hit(input.player.position);}catch(const std::bad_alloc&){}
        }
        if (hit) {
            float health_after = health_before;
            bool killed = false;
            if(m_target_cold){health_after=m_target_cold->get_health();killed=m_target_cold->is_dying();}
            else if (m_target_aquatic) { health_after=m_target_aquatic->health; killed=m_target_aquatic->is_dying(); }
            else if (m_target_pig) { health_after = m_target_pig->get_health(); killed = m_target_pig->is_dying(); }
            else if (m_target_passive) { health_after = m_target_passive->get_health(); killed = m_target_passive->is_dying(); }
            else if (m_target_horse) { health_after = m_target_horse->get_health(); killed = m_target_horse->is_dying(); }
            else if (m_target_hostile) { health_after = m_target_hostile->get_health(); killed = m_target_hostile->is_dying(); }
            else if (m_target_boss) { health_after = m_target_boss->get_health(); killed = m_target_boss->is_dying(); }
            else if (m_target_knight) { health_after = m_target_knight->get_health(); killed = m_target_knight->is_dying(); }
            // Ignore swings blocked by temporary invulnerability.
            if (health_after < health_before||tip_physical_landed){
                const bool timed_tip=input.projectile_effect&&!input.projectile_effect->instant();
                const bool arrow_ember=input.projectile_ignition.world&&survival&&input.projectile_damage>0.f&&!input.uncredited_projectile;
                const bool melee_ember=input.melee_ignition.world&&
                    Melee_Ember::accepted(input.left_click,input.block_targets_entity,survival,
                        input.projectile_damage,input.uncredited_projectile,health_before,health_after,killed);
                // The secondary sweep above never reaches this single aimed target slot.
                const bool beacon_mark=Beacon_Arrow::landed(input.projectile_beacon_mark&&survival&&
                    input.projectile_damage>0.f&&!input.uncredited_projectile,health_before,health_after,killed);
                if(!killed&&(timed_tip||arrow_ember||melee_ember||beacon_mark)){
                    auto* effects=m_target_cold?&m_target_cold->effects():m_target_aquatic?&m_target_aquatic->effects():
                        m_target_pig?&m_target_pig->effects():m_target_passive?&m_target_passive->effects():
                        m_target_horse?&m_target_horse->effects():m_target_hostile?&m_target_hostile->effects():
                        m_target_boss?&m_target_boss->effects():m_target_knight?&m_target_knight->effects():nullptr;
                    if(effects&&beacon_mark){
                        effects->set_beacon_mark();
                        if(std::getenv("OPTICRAFT_CMDFILE"))try{
                            LOG_INFO("[Beacon Arrow] Marked seconds=10 before="+std::to_string(health_before)+
                                     " after="+std::to_string(health_after));
                        }catch(const std::bad_alloc&){}
                    }
                    if(effects&&timed_tip)try{
                        const auto& p=*input.projectile_effect;effects->apply(p.effect,p.duration,p.amplifier);
                    }catch(const std::bad_alloc&){}
                    if(effects&&(arrow_ember||melee_ember)){
                        float height=0.f;
                        if(m_target_cold)height=m_target_cold->height();
                        else if(m_target_aquatic)height=Aquatic::get(m_target_aquatic->kind).height*(m_target_aquatic->pet.baby?.6f:1.f);
                        else if(m_target_pig)height=Config::pig_height*m_target_pig->breeding().size_factor();
                        else if(m_target_passive)height=m_target_passive->stats().height*m_target_passive->breeding().size_factor();
                        else if(m_target_horse)height=Config::horse_height*m_target_horse->breeding().size_factor();
                        else if(m_target_hostile)height=m_target_hostile->stats().height;
                        else if(m_target_boss||m_target_knight){
                            glm::vec3 lo,hi;
                            if(m_target_boss)m_target_boss->compute_hitbox(lo,hi);
                            else m_target_knight->compute_hitbox(lo,hi);
                            height=hi.y-lo.y;
                        }
                        const bool innate=m_target_hostile&&m_target_hostile->innate_fire_immunity();
                        const auto& ignition=melee_ember?input.melee_ignition:input.projectile_ignition;
                        if(ignition.apply(*effects,attacked_position,height,innate)&&
                           std::getenv("OPTICRAFT_CMDFILE"))try{
                            if(melee_ember)LOG_INFO("[Blade Ember] Target lit pulses="+std::to_string(effects->ember_pulses_remaining()));
                            else LOG_INFO("[Ember Trail] Target lit");
                        }catch(...){}
                    }
                }
                try { notify_peaceful_mobs(attacked_position, input.player.position, killed); }
                catch(const std::bad_alloc&) { /* reward and hit already committed */ }
                result.sound(killed?Audio::Sound::Death:Audio::Sound::Hit,attacked_position,.85f,3);
            }else if(m_target_boss)result.sound(Audio::Sound::Metal,attacked_position,.65f,2);
        }
        if (hit && survival && input.projectile_damage<=0.f) result.damage_held_tool = true;
    }
    return result;
}

void Mobs_Update::note_hostile_death(const Hostile_Mob& target) noexcept {
    if(!target.marsh_home()&&!target.village_rally())
        m_hostile_respawn_cooldown[index_of(target.kind())]=Config::hostile_respawn_delay;
    if(target.watch_post())
        m_nether_restock[target.kind()==Hostile_Kind::EchoWailer?1:0]=Nether_Watch::restock_ticks;
}

std::optional<Mobs_Update::Retaliation> Mobs_Update::retaliate_body_melee(std::uint64_t contact,int damage,
                                                                       glm::vec3 player,Dropped_Item_Manager& drops) {
    if(!contact||damage<1||damage>Bristle_Ward::max_rank)return {};
    // The attack event handled by Game may be queued past a streaming or
    // death mutation. Never dereference a borrowed pointer or guess by pose.
    const auto it=std::find_if(m_hostiles.begin(),m_hostiles.end(),[contact](const auto& m){
        return m->contact_identity()==contact&&!m->is_dying();
    });
    if(it==m_hostiles.end())return {};
    auto& target=**it;
    const float before=target.get_health();
    std::function<void()> publish;
    auto admit=[&] {
        try{
            static std::mt19937 rng(std::random_device{}()); // separate from sword/arrow loot stream
            auto staged=rng;
            const auto roll=[&](int lo,int hi){return std::uniform_int_distribution<int>(lo,hi)(staged);};
            std::vector<Item_Stack> loot;
            int xp=0;
            append_hostile_combat_reward(target,roll,loot,xp,true,true,0);
            if(!drops.prepare_mob_rewards(target.get_position(),loot,xp,publish))return false;
            rng=staged;
            return true;
        }catch(const std::exception&){return false;}
    };
    // One ordinary direct outgoing damage call. This never enqueues another
    // incoming Combat_Damage, so there cannot be a reflected-hit recursion.
    const bool died=target.take_damage(float(damage),player,Death_Admission::from(admit));
    const float after=target.get_health();
    if(!(after<before))return {};
    if(died){
        if(publish)publish();
        note_hostile_death(target);
        if(const auto linked=target.compound_id()){
            if(target.kind()==Hostile_Kind::EmberScrapper)unlink_bird_raid(linked,"death");
            else unlink_web_pair(linked,"death");
        }
    }
    return Retaliation{before,after,died};
}

Rift_Watch::Admission Mobs_Update::begin_rift_watch(glm::vec3 player,glm::ivec3 ground,Chunk_Manager& chunks) noexcept {
    namespace R=Rift_Watch;
    using B=Block_Types;
    const auto* world=chunks.world_generator();
    if(!world||world->get_dimension_id()!=Dimension_Id::End||!Boss_State_Save::sane_position(player)||
       !Boss_State_Save::sane_position(glm::vec3(ground))||!R::spawn_near_level(player.y,float(ground.y)))
        return R::Admission::No_Arena;
    if(std::any_of(m_bosses.begin(),m_bosses.end(),[](const auto& b){return b->kind()==Boss_Kind::Rift_Watch;}))
        return R::Admission::Busy;
    const glm::vec2 direction{float(ground.x)+.5f-player.x,float(ground.z)+.5f-player.z};
    if(glm::dot(direction,direction)>R::reach*R::reach)return R::Admission::No_Arena;
    try{
        const auto tapped=aquatic_block(chunks,ground.x,ground.y,ground.z);
        if(!tapped||!R::ground(*tapped))return R::Admission::No_Arena;
        const glm::ivec3 center(glm::floor(player));
        for(int front:{1,0})for(int dy:{0,1,-1})for(int r:{7,8,6,5})
            for(int dz=-r;dz<=r;++dz)for(int dx=-r;dx<=r;++dx){
                if(std::max(std::abs(dx),std::abs(dz))!=r)continue;
                const int x=center.x+dx,y=ground.y+dy,z=center.z+dz;
                const glm::vec3 feet{float(x)+.5f,float(y)+1.f,float(z)+.5f};
                const glm::vec2 offset{feet.x-player.x,feet.z-player.z};
                if(!Boss_State_Save::sane_position(feet)||!R::spawn_near_level(player.y,float(y))||
                   !R::spawn_in_range(offset.x,offset.y)||front!=(glm::dot(offset,direction)>=0.f))continue;
                bool clear=true;
                for(int b=-1;b<=1&&clear;++b)for(int a=-1;a<=1&&clear;++a){
                    const auto floor=aquatic_block(chunks,x+a,y,z+b);
                    if(!floor||!R::ground(*floor)){clear=false;break;}
                    for(int h=1;h<=4;++h){
                        const auto voxel=aquatic_block(chunks,x+a,y+h,z+b);
                        if(!voxel||*voxel!=B::Air){clear=false;break;}
                    }
                }
                if(!clear||!has_line_of_sight(chunks,feet+glm::vec3(0.f,1.65f,0.f),player+glm::vec3(0.f,1.35f,0.f)))continue;
                auto boss=std::make_unique<Boss>(Boss_Kind::Rift_Watch,boss_stats(Boss_Kind::Rift_Watch).label,feet);
                if(!boss->load_model())return R::Admission::No_Arena;
                m_bosses.push_back(std::move(boss));return R::Admission::Started;
            }
    }catch(...){ /* No publication means the owner's selected sigil is untouched. */ }
    return R::Admission::No_Arena;
}

bool Mobs_Update::damage_rift_watch(Boss& boss,float damage,glm::vec3 source,Dropped_Item_Manager* drops,bool credit) noexcept {
    std::function<void()> publish;
    const auto loot=std::array{Item_Stack{Rift_Watch::trophy,1}};
    auto admit=[&]{return drops&&drops->prepare_mob_rewards(boss.get_position(),loot,credit?Rift_Watch::combat_xp:0,publish);};
    try{
        if(!boss.take_damage(damage,source,-1,Death_Admission::from(admit)))return false;
        // The prepared closure has reserved capacity. Dying is then visible
        // only together with the one trophy and ordinary achievement intent.
        if(publish)publish();
        m_rift_watch_victory=true;
        return true;
    }catch(const std::bad_alloc&){return false;}
}

// --- Команды ---------------------------------------------------------------------------------

bool Mobs_Update::summon_boss(Boss_Kind kind, const glm::vec3& around, Chunk_Manager& chunks) {
    static int s_boss_counter = 0;
    const std::string name = std::string(boss_stats(kind).label) + " #" + std::to_string(++s_boss_counter);
    glm::vec3 spawn = around + glm::vec3(6.0f, 0.0f, 0.0f);
    if (kind == Boss_Kind::Knight) {
        // У игрока позиция ног обычно находится выше поверхности на высоту его
        // собственного спавна/коллизии. Нельзя использовать её как floor_y арены:
        // иначе рыцарь мог зависнуть на этой высоте или появиться внутри склона.
        // Ищем реальную площадку и проверяем весь объём семиблочного рыцаря.
        static std::mt19937 knight_spawn_rng(std::random_device{}());
        bool found_spawn = false;
        std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
        std::uniform_real_distribution<float> radius_dist(5.0f, 8.0f);
        for (int attempt = 0; attempt < 36 && !found_spawn; ++attempt) {
            const float angle = angle_dist(knight_spawn_rng);
            const float radius = radius_dist(knight_spawn_rng);
            const float x = around.x + std::cos(angle) * radius;
            const float z = around.z + std::sin(angle) * radius;
            const int bx = static_cast<int>(std::floor(x));
            const int bz = static_cast<int>(std::floor(z));
            const int top = static_cast<int>(std::floor(around.y)) + 12;
            const int bottom = std::max(Config::world_min_y, static_cast<int>(std::floor(around.y)) - 24);

            for (int y = top; y >= bottom; --y) {
                const auto ground_chunk = chunks.get_chunk_coords_for_world(bx, y, bz);
                if (!chunks.is_chunk_loaded(ground_chunk.x, ground_chunk.y, ground_chunk.z)) continue;
                if (!get_block_props(chunks.get_block_world(bx,y,bz)).is_solid) continue;

                const glm::vec3 candidate(x, static_cast<float>(y + 1), z);
                const int x0=int(std::floor(x-Knight_Ai::BODY_HALF_X));
                const int x1=int(std::floor(x+Knight_Ai::BODY_HALF_X));
                const int z0=int(std::floor(z-Knight_Ai::BODY_HALF_Z));
                const int z1=int(std::floor(z+Knight_Ai::BODY_HALF_Z));
                const int y1=y+int(std::ceil(Knight_Ai::BODY_HEIGHT));
                if(y1>Config::world_max_y)continue;
                bool clear_volume=true;
                for(int dy=y+1;dy<=y1 && clear_volume;++dy)
                    for(int dz=z0;dz<=z1 && clear_volume;++dz)
                        for(int dx=x0;dx<=x1;++dx){
                            const auto cell=chunks.get_chunk_coords_for_world(dx,dy,dz);
                            if(!chunks.is_chunk_loaded(cell.x,cell.y,cell.z)){
                                clear_volume=false;
                                break;
                            }
                            const auto& prop=get_block_props(chunks.get_block_world(dx,dy,dz));
                            if(prop.is_solid || prop.state==Block_State::Liquid){clear_volume=false;break;}
                        }
                if(!clear_volume)continue;

                // /boss призывает рыцаря для немедленного боя: выбираем не только
                // свободную площадку, но и точку с чистой линией обзора к игроку.
                // Сам ИИ всё равно перепроверяет видимость каждый тик и каждый удар.
                const glm::vec3 knight_eye = candidate + glm::vec3(0.0f, Knight_Ai::BODY_HEIGHT*.72f, 0.0f);
                const glm::vec3 player_eye = around + glm::vec3(0.0f, 1.35f, 0.0f);
                if (!has_line_of_sight(chunks, knight_eye, player_eye)) continue;

                spawn = candidate;
                found_spawn = true;
                break;
            }
        }

        if (!found_spawn) {
            LOG_ERROR("summon_boss: could not find a clear, grounded spawn position for Knight_Ai near the player");
            return false;
        }

        auto knight = std::make_unique<Knight_Ai>(name, spawn);
        knight->face_towards(around);
        if (!knight->load_model()) {
            LOG_ERROR(std::string("summon_boss: required Knight model failed to load: ") + Knight_Ai::MODEL_PATH);
            return false;
        }
        m_knights.push_back(std::move(knight));
        // Diagnostics cannot turn a published boss into a failed egg transaction.
        try { LOG_INFO("Summoned Knight_Ai at (" + std::to_string(spawn.x) + ", " +
                 std::to_string(spawn.y) + ", " + std::to_string(spawn.z) + ")"); }
        catch (...) {}
        return true;
    }

    if (kind == Boss_Kind::Moon_Princess || kind == Boss_Kind::Sun_Princess) spawn.y += 3.0f;
    auto boss = std::make_unique<Boss>(kind, name, spawn);
    if (!boss->load_model()) {
        LOG_ERROR(std::string("summon_boss: failed to load ") + boss_stats(kind).model_path);
        return false;
    }
    m_bosses.push_back(std::move(boss));
    return true;
}

namespace {
bool damage_knight_with_crown(Knight_Ai&,float,glm::vec3,Dropped_Item_Manager&);
}

int Mobs_Update::kill_all(Dropped_Item_Manager* drops) {
    int killed = static_cast<int>(std::min<size_t>(m_sleeping_wild.count(),1000000000));
    killed+=m_cold_families.kill_all();
    for(auto& [home,row]:m_marsh_huts)if(row){row.reset();++killed;}
    if(m_village_watch.count){
        killed+=int(m_village_watch.count);
        m_village_watch.count=0;m_village_watch.left=0;m_village_watch.street={};
    }
    if(m_target_kind==Target_Kind::ColdFamily)m_target_kind=Target_Kind::None;
    m_target_cold=nullptr;
    m_sleeping_wild.clear();m_wild_restore_grace=0;
    for(auto& a:m_aquatic) if(a->kill()) ++killed;
    m_aquatic_spawn_ticks=500;
    for (auto& boss : m_bosses) {
        if (boss->kill()) {
            set_celestial_reward(*boss,false,false);
            ++killed;
        }
    }
    for (auto& knight : m_knights) {
        if (drops?damage_knight_with_crown(*knight,1e6f,knight->get_position(),*drops):knight->kill())
            ++killed;
    }
    for (auto& pig : m_pigs) {
        if (pig->kill()) ++killed;
    }
    // Иначе spawn_missing_pigs тут же досоздаст новых — команда выглядела бы бесполезной.
    if (killed > 0) m_pig_respawn_cooldown = Config::pig_respawn_delay;

    int killed_horses = 0;
    for (auto& horse : m_horses) {
        if (horse->kill()) ++killed_horses;
    }
    if (killed_horses > 0) m_horse_respawn_cooldown = Config::horse_respawn_delay;
    int killed_passive = 0;
    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep, Passive_Kind::Chicken}) {
        int count = 0;
        for (auto& animal : passive_list(kind)) {
            if (animal->kill()) ++count;
        }
        if (count > 0) m_passive_respawn_cooldown[index_of(kind)] = passive_stats(kind).respawn_delay;
        killed_passive += count;
    }

    int killed_hostiles = 0;
    for (auto& hostile : m_hostiles) {
        if (hostile->kill()) ++killed_hostiles;
    }
    if (killed_hostiles > 0) {
        m_hostile_respawn_cooldown.fill(Config::hostile_respawn_delay);
    }
    return killed + killed_horses + killed_passive + killed_hostiles;
}
int Mobs_Update::summon_passive(Passive_Kind kind, int count, const glm::vec3& around) {
    static int s_summon_counter = 0;
    static std::mt19937 s_rng(std::random_device{}());
    std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
    std::uniform_real_distribution<float> radius_dist(2.0f, 5.0f);

    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const float angle = angle_dist(s_rng);
        const float radius = radius_dist(s_rng);
        const glm::vec3 pos = around + glm::vec3(std::cos(angle) * radius, 1.0f, std::sin(angle) * radius);
        auto animal = std::make_unique<Passive_Animal>(kind,
        std::string("Summoned ") + passive_stats(kind).label + " #" + std::to_string(++s_summon_counter), pos);
        if (!animal->load_model()) break;
        passive_list(kind).push_back(std::move(animal));
        ++spawned;
    }
    return spawned;
}
int Mobs_Update::summon_hostile(Hostile_Kind kind, int count, const glm::vec3& around) {
    if(!Wild_Mob_Save::valid_hostile_kind(unsigned(kind))||kind==Hostile_Kind::StoneBorer||kind==Hostile_Kind::MineSpinner)return 0;
    static int s_summon_counter = 0;
    static std::mt19937 s_rng(std::random_device{}());
    std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
    std::uniform_real_distribution<float> radius_dist(8.0f, 14.0f);

    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const float angle = angle_dist(s_rng);
        const float radius = radius_dist(s_rng);
        const glm::vec3 pos = around + glm::vec3(std::cos(angle) * radius, 1.0f, std::sin(angle) * radius);
        auto hostile = std::make_unique<Hostile_Mob>(kind,
        std::string("Summoned ") + hostile_stats(kind).label + " #" + std::to_string(++s_summon_counter), pos);
        if (!hostile->load_model()) break;
        m_hostiles.push_back(std::move(hostile));
        ++spawned;
    }
    return spawned;}

bool Mobs_Update::is_spawn_egg(Block_Types type) {
    switch (type) {
        case Block_Types::Pig_Spawn_Egg: case Block_Types::Cow_Spawn_Egg:
        case Block_Types::Chicken_Spawn_Egg: case Block_Types::Sheep_Spawn_Egg: case Block_Types::Horse_Spawn_Egg:
        case Block_Types::Pack_Donkey_Spawn_Egg:
        case Block_Types::Zombie_Spawn_Egg: case Block_Types::Skeleton_Spawn_Egg:
        case Block_Types::Spider_Spawn_Egg: case Block_Types::SporeCrawler_Spawn_Egg: case Block_Types::RiftScarab_Spawn_Egg: case Block_Types::Witch_Spawn_Egg: case Block_Types::Slime_Spawn_Egg: case Block_Types::Stone_Colossus_Spawn_Egg:
        case Block_Types::Shadow_Stalker_Spawn_Egg: case Block_Types::Knight_Spawn_Egg:
        case Block_Types::Moon_Princess_Spawn_Egg: case Block_Types::Sun_Princess_Spawn_Egg:
        case Block_Types::Crested_Whistler_Spawn_Egg:
            return true;
        default: return false;
    }
}

void Mobs_Update::spawn_mine_spinner(const Mob_Player_View& player,Chunk_Manager& chunks,Mob_Result& result) {
    using namespace Mine_Spinner;
    constexpr auto kind=Hostile_Kind::MineSpinner;
    constexpr auto kind_id=unsigned(kind);
    const auto* gen=chunks.world_generator();
    if(!gen||!gen->mine_broods_enabled()||!player.alive||m_hostiles.size()>=max_hostiles||
       m_hostile_respawn_cooldown[kind_id]>0.f)return;
    if(std::count_if(m_hostiles.begin(),m_hostiles.end(),[](const auto& mob){
        return mob->kind()==kind&&!mob->is_dying();
    })>=max_active)return;
    const auto p=player.position;
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||
       std::max(std::abs(p.x),std::abs(p.z))>16000000.f||p.y<2.f||p.y>120.f)return;
    const glm::ivec3 eye_cell(glm::floor(p));
    constexpr glm::vec3 center_offset{.5f,0.f,.5f};
    constexpr glm::ivec3 up{0,1,0};
    constexpr std::array<glm::ivec3,12> approaches{{
        {1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{1,0,1},{-1,0,1},{1,0,-1},{-1,0,-1},
        {2,0,0},{-2,0,0},{0,0,2},{0,0,-2}
    }};
    const auto& stats=hostile_stats(kind);
    for(const auto& web:gen->nearby_mine_broods(eye_cell.x,eye_cell.y,eye_cell.z,query_radius)){
        const glm::vec3 nest=glm::vec3(web)+center_offset,d=nest-p;
        if(!near_observer(d.x*d.x+d.z*d.z,d.y))continue;
        const auto read=[&](glm::ivec3 q){return aquatic_block(chunks,q.x,q.y,q.z);};
        if(read(web)!=Web_Contact::block||read(web-up)!=Block_Types::Spruce_Planks||
           !dark_enough(chunks.get_packed_light_world(web.x,web.y,web.z)))continue;
        const auto nearby=[&](glm::vec3 at){
            const auto e=at-nest;
            return glm::dot(e,e)<local_radius*local_radius;
        };
        if(std::any_of(m_hostiles.begin(),m_hostiles.end(),[&](const auto& mob){
            return mob->kind()==kind&&!mob->is_dying()&&nearby(mob->get_position());
        }))continue;
        if(m_sleeping_wild.any_nearby(nest,local_radius,[&](const Record& r){
            return r.group==Group::Hostile&&r.kind==kind_id&&nearby(r.position);
        }))continue;

        for(auto offset:approaches) {
            const auto cell=web+offset;
            const auto floor=read(cell-up);
            if(!floor||read(cell)!=Block_Types::Air||read(cell+up)!=Block_Types::Air)continue;
            const auto& floor_props=get_block_props(*floor);
            if(!floor_props.is_solid||floor_props.shape!=Block_Shape::None||
               !dark_enough(chunks.get_packed_light_world(cell.x,cell.y,cell.z)))continue;
            const auto feet=glm::vec3(cell)+center_offset;
            if(std::any_of(m_hostiles.begin(),m_hostiles.end(),[&](const auto& other){
                if(other->is_dying())return false;
                const auto at=other->get_position()-feet;
                const auto& s=other->stats();
                const float gap=(s.width+stats.width)*.5f;
                return std::abs(at.x)<gap&&std::abs(at.z)<gap&&(at.y < stats.height)&&(at.y > -s.height);
            }))continue;
            try{
                auto mob=std::make_unique<Hostile_Mob>(kind,stats.label,feet,2,false);
                if(!mob->fits_at(feet,chunks))continue;
                const auto wet=Liquid_Physics::sample(chunks,feet,stats.height);
                if(wet.body_in_liquid||wet.head_in_liquid)continue;
                if(!mob->load_model()){m_hostile_respawn_cooldown[kind_id]=30.f;return;}
                m_hostiles.push_back(std::move(mob));
            }catch(const std::bad_alloc&){return;}
            result.sound(Audio::Sound::Spider,feet,.40f,1);
            if(std::getenv("OPTICRAFT_CMDFILE"))try {
                LOG_INFO("[Mine Spinner] Nest at "+std::to_string(web.x)+" "+std::to_string(web.y)+" "+std::to_string(web.z));
            }catch(const std::bad_alloc&){}
            return; // one attempt published for this rare scan
        }
    }
}

bool Mobs_Update::release_stone_borer(glm::ivec3 origin,Chunk_Manager& chunks) {
    using namespace Stone_Borer_Release;
    if(!m_hostiles_enabled||m_hostiles.size()>=active_hostile_cap)return true;
    const auto status=check_cell(origin,[&](glm::ivec3 p){return aquatic_block(chunks,p.x,p.y,p.z);},
        [](Block_Types block)->const Block_Properties&{return get_block_props(block);});
    if(status!=Cell_Status::Ready)return status==Cell_Status::Skip;

    const auto feet=glm::vec3(origin)+glm::vec3(.5f,0.f,.5f);
    unsigned local=0;
    for(const auto& mob:m_hostiles){
        if(mob->is_dying())continue;
        const auto delta=mob->get_position()-feet;
        const auto& other=mob->stats();
        const float reach=(other.width+hostile_stats(Hostile_Kind::StoneBorer).width)*.5f;
        if(std::abs(delta.x)<reach&&std::abs(delta.z)<reach&&
           delta.y<hostile_stats(Hostile_Kind::StoneBorer).height&&delta.y>-other.height)return true;
        if(mob->kind()==Hostile_Kind::StoneBorer&&glm::dot(delta,delta)<local_radius*local_radius&&++local>=local_cap)return true;
    }
    if(m_sleeping_wild.any_nearby(feet,local_radius,[&](const Record& r){
        if(r.group!=Group::Hostile||r.kind!=Wild_Mob_Save::stone_borer_kind_id)return false;
        const auto delta=r.position-feet;
        return glm::dot(delta,delta)<local_radius*local_radius&&
            ((std::abs(delta.x)<.58f&&std::abs(delta.y)<.33f&&std::abs(delta.z)<.58f)||++local>=local_cap);
    }))return true;

    try {
        const auto& stats=hostile_stats(Hostile_Kind::StoneBorer);
        auto mob=std::make_unique<Hostile_Mob>(Hostile_Kind::StoneBorer,stats.label,feet,2,false);
        if(!mob->fits_at(feet,chunks))return true;
        const auto water=Liquid_Physics::sample(chunks,feet,stats.height);
        if(water.body_in_liquid||water.head_in_liquid)return true;
        if(!mob->load_model())return false;
        m_hostiles.push_back(std::move(mob));
    } catch(const std::exception&) {return false;}
    // Keep optional diagnostics outside the mutation's failure boundary.
    if(std::getenv("OPTICRAFT_CMDFILE"))try {
        LOG_INFO("[Stone Borer] Emerged at "+std::to_string(origin.x)+" "+
                 std::to_string(origin.y)+" "+std::to_string(origin.z));
    } catch(...) {}
    return true;
}

bool Mobs_Update::hatch_chicks(const glm::vec3& feet,unsigned count) {
    if(count!=1&&count!=4)return false;
    auto& chickens=passive_list(Passive_Kind::Chicken);
    std::array<std::unique_ptr<Passive_Animal>,4> staged{};
    for(unsigned i=0;i<count;++i){
        auto chick=std::make_unique<Passive_Animal>(Passive_Kind::Chicken,"Hatched chick",feet);
        if(!chick->load_model())return false;
        chick->breeding().make_baby();
        staged[i]=std::move(chick);
    }
    if(chickens.size()+count>chickens.capacity())
        chickens.reserve(std::max(chickens.size()+count,chickens.capacity()*2u));
    for(unsigned i=0;i<count;++i)chickens.push_back(std::move(staged[i]));
    return true;
}

bool Mobs_Update::spawn_from_egg(Block_Types type, const glm::vec3& feet, Chunk_Manager& chunks) {
    if(type==Block_Types::Crested_Whistler_Spawn_Egg){
        constexpr auto kind=Aquatic::Kind::CrestedWhistler;
        if(!aquatic_fits(chunks,feet,Aquatic::get(kind))||remaining_wild_spawn_slots()<=0)return false;
        return add_aquatic(kind,feet,++m_aquatic_school);
    }
    static int egg_counter = 0;
    const std::string name = "Egg spawn #" + std::to_string(++egg_counter);
    if (type == Block_Types::Pig_Spawn_Egg) {
        auto mob = std::make_unique<Pig>(name, feet);
        if (!mob->load_model("assets/mobs/pig.glb")) return false;
        m_pigs.push_back(std::move(mob)); return true;
    }
    if (type == Block_Types::Cow_Spawn_Egg || type == Block_Types::Sheep_Spawn_Egg || type == Block_Types::Chicken_Spawn_Egg) {
        const Passive_Kind kind = type == Block_Types::Chicken_Spawn_Egg ? Passive_Kind::Chicken : type == Block_Types::Sheep_Spawn_Egg ? Passive_Kind::Sheep : Passive_Kind::Cow;
        auto mob = std::make_unique<Passive_Animal>(kind, name, feet);
        if (!mob->load_model()) return false;
        passive_list(kind).push_back(std::move(mob)); return true;
    }
    if(type==Block_Types::Horse_Spawn_Egg||type==Block_Types::Pack_Donkey_Spawn_Egg){
        auto mob=std::make_unique<Horse>(name,feet,type==Block_Types::Pack_Donkey_Spawn_Egg);
        if(!mob->load_equine_model())return false;
        m_horses.push_back(std::move(mob)); return true;
    }
    Hostile_Kind kind;
    if (type == Block_Types::Zombie_Spawn_Egg) kind = Hostile_Kind::Zombie;
    else if (type == Block_Types::Skeleton_Spawn_Egg) kind = Hostile_Kind::Skeleton;
    else if (type == Block_Types::Spider_Spawn_Egg) kind = Hostile_Kind::Spider;
    else if (type == Block_Types::SporeCrawler_Spawn_Egg) kind = Hostile_Kind::SporeCrawler;
    else if (type == Block_Types::RiftScarab_Spawn_Egg) kind = Hostile_Kind::RiftScarab;
    else if (type == Block_Types::Witch_Spawn_Egg) kind = Hostile_Kind::Witch;
    else if (type == Block_Types::Slime_Spawn_Egg) kind = Hostile_Kind::Slime;
    else if (type == Block_Types::Stone_Colossus_Spawn_Egg ||
             type == Block_Types::Shadow_Stalker_Spawn_Egg ||
             type == Block_Types::Moon_Princess_Spawn_Egg ||
             type == Block_Types::Sun_Princess_Spawn_Egg) {
        // Spawn eggs appear at the clicked position; /boss deliberately spawns farther away.
        const Boss_Kind boss_kind = type == Block_Types::Stone_Colossus_Spawn_Egg ? Boss_Kind::Stone_Colossus :
            type == Block_Types::Shadow_Stalker_Spawn_Egg ? Boss_Kind::Shadow_Stalker :
            type == Block_Types::Moon_Princess_Spawn_Egg ? Boss_Kind::Moon_Princess : Boss_Kind::Sun_Princess;
        auto boss = std::make_unique<Boss>(boss_kind, name,
            feet + (boss_kind == Boss_Kind::Moon_Princess || boss_kind == Boss_Kind::Sun_Princess
                    ? glm::vec3(0.0f,3.0f,0.0f) : glm::vec3(0.0f)));
        if (!boss->load_model()) return false;
        m_bosses.push_back(std::move(boss));
        return true;
    } else if (type == Block_Types::Knight_Spawn_Egg) {
        // Knight needs a safe 5x5-chunk arena: reuse its existing safe spawn finder.
        return summon_boss(Boss_Kind::Knight, feet, chunks);
    }
    else return false;
    if (!m_hostiles_enabled) return false;
    auto mob = std::make_unique<Hostile_Mob>(kind, name, feet);
    if (!mob->load_model()) return false;
    m_hostiles.push_back(std::move(mob)); return true;
}

int Mobs_Update::summon_pigs(int count, const glm::vec3& around) {
    static int s_summon_counter = 0;
    static std::mt19937 s_rng(std::random_device{}());
    std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
    std::uniform_real_distribution<float> radius_dist(2.0f, 5.0f);

    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const float angle = angle_dist(s_rng);
        const float radius = radius_dist(s_rng);
        const glm::vec3 pos = around + glm::vec3(std::cos(angle) * radius, 1.0f, std::sin(angle) * radius);
        auto pig = std::make_unique<Pig>("Summoned #" + std::to_string(++s_summon_counter), pos);
        if (!pig->load_model("assets/mobs/pig.glb")) break;
        m_pigs.push_back(std::move(pig));
        ++spawned;
    }
    return spawned;
}
int Mobs_Update::summon_cows(int count, const glm::vec3& around) {
    return summon_passive(Passive_Kind::Cow, count, around);
}
int Mobs_Update::summon_chickens(int count, const glm::vec3& around) {return summon_passive(Passive_Kind::Chicken,count,around);}
int Mobs_Update::summon_sheep(int count, const glm::vec3& around) {
    return summon_passive(Passive_Kind::Sheep, count, around);
}

int Mobs_Update::summon_zombies(int count, const glm::vec3& around) {
    return summon_hostile(Hostile_Kind::Zombie, count, around);
}

int Mobs_Update::summon_skeletons(int count, const glm::vec3& around) {
    return summon_hostile(Hostile_Kind::Skeleton, count, around);
}

int Mobs_Update::summon_spiders(int count, const glm::vec3& around) {
    return summon_hostile(Hostile_Kind::Spider, count, around);
}

int Mobs_Update::summon_horses(int count, const glm::vec3& around) {
    static int s_summon_counter = 0;
    static std::mt19937 s_rng(std::random_device{}());
    std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
    std::uniform_real_distribution<float> radius_dist(3.0f, 6.0f);

    int spawned = 0;
    for (int i = 0; i < count; ++i) {
        const float angle = angle_dist(s_rng);
        const float radius = radius_dist(s_rng);
        const glm::vec3 pos = around + glm::vec3(std::cos(angle) * radius, 1.0f, std::sin(angle) * radius);
        auto horse = std::make_unique<Horse>("Summoned horse #" + std::to_string(++s_summon_counter), pos);
        if (!horse->load_model("assets/mobs/horse.glb")) break;
        m_horses.push_back(std::move(horse));
        ++spawned;
    }
    return spawned;
}

namespace {
    // Центр тела моба: от ступней на половину высоты ~ 0.5 блока.
    glm::vec3 body_center(const glm::vec3& feet) { return feet + glm::vec3(0.0f, 0.5f, 0.0f); }
}

namespace {
template<class Actor> bool potion_undead(const Actor& actor){
    if constexpr(std::is_same_v<Actor,Hostile_Mob>)
        return actor.kind()==Hostile_Kind::Zombie||actor.kind()==Hostile_Kind::DuneWorn||
               actor.kind()==Hostile_Kind::EmberScrapper||skeleton_archer(actor.kind());
    else return false;
}
}
template<class Visit> void Mobs_Update::for_each_cloud_actor(Visit&& visit){
    const auto list=[&](const auto& mobs,auto height){
        for(auto& m:mobs)if(!m->is_dying())visit(*m,m->get_position(),height(*m));
    };
    list(m_pigs,[](const auto& m){return Config::pig_height*m.breeding().size_factor();});
    const auto passive=[](const auto& m){return m.stats().height*m.breeding().size_factor();};
    list(m_cows,passive);list(m_sheep,passive);list(m_chickens,passive);
    list(m_horses,[](const auto& m){return Config::horse_height*m.breeding().size_factor();});
    list(m_hostiles,[](const auto& m){return m.stats().height;});
    list(m_knights,[](const auto&){return Knight_Ai::VISUAL_HEIGHT;});
    list(m_bosses,[](const auto& m){glm::vec3 lo,hi;m.compute_hitbox(lo,hi);return hi.y-lo.y;});
    for(auto& a:m_aquatic)if(!a->is_dying())
        visit(*a,a->position,Aquatic::get(a->kind).height*(a->pet.baby?.6f:1.f));
    m_cold_families.visit([&](Cold_Family::Animal& a){if(!a.is_dying())visit(a,a.get_position(),a.height());});
}
void Mobs_Update::visit_cloud_targets(const std::function<void(glm::vec3,float,Status_Effects&)>& visit){
    for_each_cloud_actor([&](auto& a,glm::vec3 p,float h){visit(p,h,a.effects());});
}

template<class Actor> bool Mobs_Update::instant_potion_hp(Actor& m,int hp,glm::vec3 source,Dropped_Item_Manager* drops,
                                                          const Death_Admission* direct_gate,bool credit){
    if(hp==0||m.is_dying())return false;
    if(hp>0){
        if constexpr(std::is_same_v<Actor,Aquatic::Creature>)m.health=std::min(Aquatic::get(m.kind).hp,m.health+float(hp));
        else m.heal_potion(hp);
        return false;
    }
    const float damage=float(-hp);
    if constexpr(std::is_same_v<Actor,Hostile_Mob>){
        if(direct_gate)return m.take_drowning_damage(damage,*direct_gate);
        if(drops)return with_hostile_armor(m,*drops,[&](Death_Admission a){return m.take_drowning_damage(damage,a);});
        auto allowed=[&]{return !m.has_recoverable_armor();};
        return m.take_drowning_damage(damage,Death_Admission::from(allowed));
    }else if constexpr(std::is_same_v<Actor,Boss>){
        if(m.kind()==Boss_Kind::Rift_Watch)return damage_rift_watch(m,damage,source,drops,credit);
        if(direct_gate)return m.take_damage(damage,source,-1,*direct_gate);
        const bool killed=m.take_damage(damage,source);
        if(killed)set_celestial_reward(m,false,false);
        return killed;
    }else if constexpr(std::is_same_v<Actor,Knight_Ai>){
        if(direct_gate)return m.take_damage(damage,source,*direct_gate);
        if(drops)return damage_knight_with_crown(m,damage,source,*drops);
        auto refuse_lethal=[] {return false;};
        return m.take_damage(damage,source,Death_Admission::from(refuse_lethal));
    }else if constexpr(std::is_same_v<Actor,Aquatic::Creature>){
        if(direct_gate)return m.take_magic_damage(damage,*direct_gate);
        if(drops&&m.kind==Aquatic::Kind::Rabbit){
            hurt_rabbit_environment(m,std::max(0.f,m.health-damage*m.effects().damage_factor()),false,*drops);
            return m.is_dying();
        }
        return m.take_damage(damage,source);
    }else return m.take_drowning_damage(damage,direct_gate?*direct_gate:Death_Admission{});
}

int Mobs_Update::apply_instant_cloud(Lingering_Potion::Cloud& cloud,
        const std::function<bool(glm::vec3,glm::vec3)>& visible,Dropped_Item_Manager* drops){
    int count=0;
    for_each_cloud_actor([&](auto& actor,glm::vec3 feet,float height){
        count+=cloud.apply_instant(feet,height,actor.effects(),false,potion_undead(actor),visible,
            [&](int hp){instant_potion_hp(actor,hp,cloud.center,drops);})?1:0;
    });
    return count;
}

int Mobs_Update::splash_potion(const glm::vec3& center,float radius,const Potion_Info& potion,
    const std::function<bool(glm::vec3,glm::vec3)>& visible,Dropped_Item_Manager* drops,int contact_damage) {
    if(!(radius>0.f)||!std::isfinite(radius))return 0;
    int affected=0;
    const auto strength=[&](glm::vec3 lo,glm::vec3 hi){
        float d=glm::distance(center,glm::clamp(center,lo,hi));
        if(d>radius||(visible&&!visible(center,glm::clamp(center,lo+glm::vec3(.01f),hi-glm::vec3(.01f)))))return -1.f;
        return 1.f-d/radius;
    };
    const auto duration=[&](float f){return potion.duration*std::clamp(f,.25f,1.f);};
    const auto splash=[&](auto& mobs){for(auto& mob:mobs){
        if(mob->is_dying()||glm::distance(mob->get_position(),center)>radius+12.f)continue;
        glm::vec3 lo,hi;mob->compute_hitbox(lo,hi);const float f=strength(lo,hi);
        if(f<0.f)continue;
        if(potion.instant()){
            using Mob=std::remove_cvref_t<decltype(*mob)>;
            bool undead=false;
            if constexpr(std::is_same_v<Mob,Hostile_Mob>)
                undead=mob->kind()==Hostile_Kind::Zombie||mob->kind()==Hostile_Kind::DuneWorn||skeleton_archer(mob->kind());
            const int hp=contact_damage>0?-contact_damage:instant_health_delta(potion,undead,f);
            if(!hp)continue;
            if(hp>0){mob->heal_potion(hp);}
            else{
                const float before=mob->get_health(), damage=float(-hp);
                if constexpr(std::is_same_v<Mob,Hostile_Mob>){
                    // Magical damage bypasses worn armor and preserves its transactional drops.
                    if(drops)with_hostile_armor(*mob,*drops,[&](Death_Admission gate){
                        return mob->take_drowning_damage(damage,gate);
                    });
                    else {
                        auto allow=[&]{return !mob->has_recoverable_armor();};
                        mob->take_drowning_damage(damage,Death_Admission::from(allow));
                    }
                }else if constexpr(std::is_same_v<Mob,Boss>){
                    if(mob->kind()==Boss_Kind::Rift_Watch)damage_rift_watch(*mob,damage,center,drops,false);
                    else if(mob->take_damage(damage,center))set_celestial_reward(*mob,false,false);
                }else mob->take_drowning_damage(damage);
                if(mob->get_health()>=before)continue;
            }
        }else mob->effects().apply(potion.effect,duration(f),potion.amplifier);
        ++affected;
    }};
    splash(m_pigs);splash(m_cows);splash(m_sheep);splash(m_chickens);splash(m_horses);splash(m_hostiles);splash(m_bosses);
    for(auto& m:m_knights){if(m->is_dying()||glm::distance(m->get_position(),center)>radius+12.f)continue;
        glm::vec3 lo,hi;m->compute_hitbox(lo,hi);const float f=strength(lo,hi);
        if(f<0.f)continue;
        if(potion.instant()){
            const int hp=contact_damage>0?-contact_damage:instant_health_delta(potion,false,f);
            if(!hp)continue;
            if(hp>0)m->heal_potion(hp);
            else if(drops){
                const float before=m->get_health();
                damage_knight_with_crown(*m,float(-hp),center,*drops);
                if(m->get_health()>=before)continue;
            }else{
                auto refuse_lethal=[] {return false;};
                const float before=m->get_health();
                m->take_damage(float(-hp),center,Death_Admission::from(refuse_lethal));
                if(m->get_health()>=before)continue;
            }
        }
        else m->apply_effect(potion.effect,duration(f),potion.amplifier);
        ++affected;
    }
    for(auto& m:m_aquatic){if(m->is_dying()||glm::distance(m->position,center)>radius+5.f)continue;
        auto a=Aquatic::get(m->kind);const float scale=m->pet.baby?.6f:1.f;
        glm::vec3 lo=m->position-glm::vec3(a.radius*scale,0,a.radius*scale),hi=m->position+glm::vec3(a.radius*scale,a.height*scale,a.radius*scale);
        const float f=strength(lo,hi);
        if(f<0.f)continue;
        if(potion.instant()){
            const int hp=contact_damage>0?-contact_damage:instant_health_delta(potion,false,f);
            if(!hp)continue;
            if(hp>0)m->health=std::min(a.hp,m->health+float(hp));
            else if(drops&&m->kind==Aquatic::Kind::Rabbit){
                const float before=m->health;
                hurt_rabbit_environment(*m,std::max(0.f,before+float(hp)*m->effects().damage_factor()),false,*drops);
                if(m->health>=before)continue;
            }else m->take_damage(float(-hp),center);
        }
        else m->effects().apply(potion.effect,duration(f),potion.amplifier);
        ++affected;
    }
    return affected;
}

bool Mobs_Update::mob_near(const glm::vec3& point, float radius) const {
    const auto near = [&](const auto& mobs) {
        for (const auto& mob : mobs) {
            if (mob->is_dying()) continue;
            if (glm::distance(body_center(mob->get_position()), point) <= radius) return true;
        }
        return false;
    };
    bool cold_near=false;
    m_cold_families.visit([&](const Cold_Family::Animal& a){
        if(!a.is_dying()&&glm::distance(body_center(a.get_position()),point)<=radius)cold_near=true;
    });
    if(cold_near)return true;
    if (near(m_aquatic) || near(m_pigs) || near(m_cows) || near(m_sheep) || near(m_chickens) || near(m_horses) || near(m_hostiles)) return true;
    for (const auto& boss : m_bosses) {
        if (!boss->is_dying() && glm::distance(boss->get_position() + glm::vec3(0.0f, 1.5f, 0.0f), point) <= radius) return true;
    }
    for (const auto& knight : m_knights) {
        if (!knight->is_dying() && glm::distance(knight->get_position() + glm::vec3(0.0f, 1.55f, 0.0f), point) <= radius) return true;
    }
    return false;
}

int Mobs_Update::breed_all(const std::string& species) {
    int affected = 0;
    const auto love = [&](auto& animals) {
        for (auto& animal : animals) {
            if (!animal->is_dying() && animal->breeding().can_be_fed()) {
                animal->breeding().start_love();
                ++affected;
            }
        }
    };
    if (species == "pig") love(m_pigs);
    else if (species == "cow") love(m_cows);
    else if (species == "horse") {for(auto& horse:m_horses)if(horse->force_breeding())++affected;}
    else if (species == "sheep") love(m_sheep);
    else if (species == "chicken") love(m_chickens);
    return affected;
}

// --- Спавн и размножение (внутренние) --------------------------------------------------------

// Считаем только живых диких животных текущего измерения. Список спящих
// не входит в бюджет: его записи восстанавливаются независимо от лимита.
int Mobs_Update::remaining_wild_spawn_slots() const {
    int remaining=std::max(0,Config::max_wild_passive_count-int(m_cold_families.count_alive()));
    const auto count = [&](const auto& list, auto eligible) {
        for (const auto& mob : list) {
            if (!remaining) break;
            if (!mob->is_dying() && eligible(*mob)) --remaining;
        }
    };
    const auto all = [](const auto&) { return true; };
    count(m_pigs, all); count(m_cows, all); count(m_sheep, all); count(m_chickens, [](const auto& c){return !c.raid_id();});
    count(m_horses, [](const auto& h) { return !h.is_tamed(); });
    count(m_aquatic, [](const auto& a) { return !a.owned && !a.pet.tamed; });
    return remaining;
}

void Mobs_Update::spawn_missing_pigs(const glm::vec3& player_position, Chunk_Manager& chunks) {
    static int s_pig_counter = 0; // для уникальных имён в логах ("Хрюша #3")
    static std::mt19937 s_rng(std::random_device{}());

    if (static_cast<int>(m_pigs.size()) >= Config::min_pig_count) return;
    if (m_pig_respawn_cooldown > 0.0f) return; // недавно кого-то убили — даём миру опустеть

    const int missing = std::min(Config::min_pig_count - static_cast<int>(m_pigs.size()),
                                 remaining_wild_spawn_slots());
    for (int i = 0; i < missing; ++i) {
        std::optional<glm::vec3> spawn_position;
        for (int attempt = 0; attempt < k_spawn_attempts && !spawn_position; ++attempt) {
            spawn_position = find_ground_spawn(player_position, std::min(16.0f, m_spawn_radius * 0.7f),
                                               m_spawn_radius, Spawn_Group::Animal, true,
                                               1.0f, chunks, s_rng);
        }
        if (!spawn_position) break; // подходящего места пока нет — следующий кадр

        if (!natural_spawn_allowed("Pig", *spawn_position)) break;
        auto pig = std::make_unique<Pig>("Хрюша #" + std::to_string(++s_pig_counter), *spawn_position);
        if (!pig->load_model("assets/mobs/pig.glb")) {
            LOG_ERROR("spawn_missing_pigs: failed to load assets/mobs/pig.glb");
            break; // модель битая/отсутствует — нет смысла пытаться ещё раз в этом же вызове
        }
        m_pigs.push_back(std::move(pig));
    }
}
void Mobs_Update::spawn_missing_passive(Passive_Kind kind, const glm::vec3& player_position, Chunk_Manager& chunks) {
    static std::mt19937 s_rng(std::random_device{}());
    const Passive_Stats& st = passive_stats(kind);
    auto& list = passive_list(kind);
    const int index = index_of(kind);

    const auto ordinary_count=kind==Passive_Kind::Chicken?
        std::ranges::count_if(list,[](const auto& bird){return !bird->raid_id();}):static_cast<std::ptrdiff_t>(list.size());
    if (ordinary_count >= st.min_count) return;
    if (m_passive_respawn_cooldown[index] > 0.0f) return;

    const int remaining = remaining_wild_spawn_slots();
    if (remaining == 0) return;

    // New species has a fixed spawn budget: at most one candidate group per second.
    if (kind == Passive_Kind::Chicken) m_passive_respawn_cooldown[index] = 1.f;
    const int missing = std::min(remaining, kind == Passive_Kind::Chicken ? 1 :
                                 st.min_count - static_cast<int>(list.size()));
    for (int i = 0; i < missing; ++i) {
        std::optional<glm::vec3> spawn_position;
        for (int attempt = 0; attempt < k_spawn_attempts && !spawn_position; ++attempt) {
            spawn_position = find_ground_spawn(player_position, std::min(16.0f, m_spawn_radius * 0.7f), m_spawn_radius,
                                               Spawn_Group::Animal, true, 1.0f, chunks, s_rng);
        }
        if (!spawn_position) break;
        if (!natural_spawn_allowed(st.label, *spawn_position)) break;

        static int s_counter[3] = {};
        auto animal = std::make_unique<Passive_Animal>(kind,
        std::string(st.label) + " #" + std::to_string(++s_counter[index]), *spawn_position);
        if (!animal->load_model()) {
            LOG_ERROR(std::string("spawn_missing_passive: failed to load ") + st.model_path);
            m_passive_respawn_cooldown[index] = 30.0f; // не долбим диск битой моделью каждый кадр
            break;
        }
        list.push_back(std::move(animal));
    }
}

namespace {
    // Где вид НЕ появляется сам (natural spawn, /summon не трогает). Ключ — имя вида как в логах
    // ("Pig", "Cow", "Sheep", "Horse", "Zombie", "Skeleton", "Spider"). Имена биомов — как в
    // World_Generator::biome_name. Пример: {"Horse", {"Stone Desert"}} — лошади там не спавнятся.
    struct Spawn_Ban {
        const char* species;
        std::vector<std::string> biomes;
    };
    const std::vector<Spawn_Ban> kSpawnBans = {
        // Пусто: правила задаются здесь.
    };
}

bool Mobs_Update::natural_spawn_allowed(const char* species, const glm::vec3& position) const {
    // The biome lookup can trigger world-generation work. With no configured bans
    // its result cannot affect the decision, so avoid it entirely.
    if (kSpawnBans.empty() || !m_biome_at) return true;
    const std::string biome = m_biome_at(static_cast<int>(std::floor(position.x)),
                                         static_cast<int>(std::floor(position.y)),
                                         static_cast<int>(std::floor(position.z)));
    for (const Spawn_Ban& ban : kSpawnBans) {
        if (std::string(ban.species) != species) continue;
        if (std::find(ban.biomes.begin(), ban.biomes.end(), biome) != ban.biomes.end()) return false;
    }
    return true;
}


bool Mobs_Update::web_seat_valid(const Hostile_Mob& mount,const Hostile_Mob& rider,Chunk_Manager& chunks) const {
    const auto seat=Skeleton_Riding_Pose::anchor(mount.get_position(),mount.wild_yaw());
    if(!rider.fits_at(seat,chunks))return false;
    const auto lower=Liquid_Physics::sample(chunks,mount.get_position(),mount.stats().height);
    const auto upper=Liquid_Physics::sample(chunks,seat,rider.stats().height);
    return !lower.body_in_liquid&&!lower.head_in_liquid&&!upper.body_in_liquid&&!upper.head_in_liquid;
}

void Mobs_Update::unlink_web_pair(uint64_t id,const char* reason) noexcept {
    if(!id)return;
    for(auto& m:m_hostiles)if(m->kind()!=Hostile_Kind::EmberScrapper&&m->compound_id()==id){
        m->set_compound_id(0);m->set_web_mount(false);m->set_web_riding(false);
    }
    m_sleeping_wild.unlink_compound(id);
    if(std::getenv("OPTICRAFT_WEB_RIDER_TRACE"))try {
        LOG_INFO("[WebRider] Detach id="+std::to_string(id)+" reason="+reason);
    } catch (...) {}
}

void Mobs_Update::reap_web_riders() noexcept {
    if(!m_web_riders)return;
    for(const auto& m:m_hostiles)if(m->kind()!=Hostile_Kind::EmberScrapper&&m->compound_id()&&m->is_dying())
        unlink_web_pair(m->compound_id(),"death");
}

std::optional<Mobs_Update::Web_Pair> Mobs_Update::web_pair(Chunk_Manager& chunks){
    const auto n=m_hostiles.size();
    for(std::size_t i=0;i<n;++i){
        auto& m=*m_hostiles[i];
        const auto id=m.compound_id();
        if(!id||m.is_dying()||m.kind()==Hostile_Kind::EmberScrapper)continue;
        const bool is_spider=m.kind()==Hostile_Kind::Spider;
        std::size_t mate=n;bool repeated=false;
        for(std::size_t j=0;j<n;++j){
            if(j==i||m_hostiles[j]->kind()==Hostile_Kind::EmberScrapper||m_hostiles[j]->compound_id()!=id||m_hostiles[j]->is_dying())continue;
            if(m_hostiles[j]->kind()==m.kind()||mate!=n){repeated=true;break;}
            mate=j;
        }
        if(repeated){unlink_web_pair(id,"ambiguous records");continue;}
        if(mate==n){
            const auto kind=is_spider?Hostile_Kind::Skeleton:Hostile_Kind::Spider;
            m.set_web_mount(false);m.set_web_riding(false);
            if(!m_sleeping_wild.has_compound_role(id,unsigned(kind)))unlink_web_pair(id,"orphan");
            continue;
        }
        const Web_Pair p{is_spider?i:mate,is_spider?mate:i};
        auto& mount=*m_hostiles[p.spider];auto& rider=*m_hostiles[p.rider];
        const auto seat=Skeleton_Riding_Pose::anchor(mount.get_position(),mount.wild_yaw());
        const bool already=rider.web_riding();
        // Only reseat a still-nearby match. An intervening edit, piston or
        // unloaded half may never teleport an actor through the world.
        const auto gap=rider.get_position()-seat;
        if(glm::dot(gap,gap)>.30f*.30f||!web_seat_valid(mount,rider,chunks)){
            unlink_web_pair(id,"seat no longer aligned");continue;
        }
        mount.set_web_mount(true);
        if(!mount.fits_at(mount.get_position(),chunks)){
            unlink_web_pair(id,"combined clearance");continue;
        }
        if(!rider.set_web_riding(true)){unlink_web_pair(id,"missing seat rig");continue;}
        rider.place_web_rider(seat);
        if(!already&&std::getenv("OPTICRAFT_WEB_RIDER_TRACE"))
            LOG_INFO("[WebRider] Reseat id="+std::to_string(id)+" spider="+
                std::to_string(mount.get_health())+" rider="+std::to_string(rider.get_health()));
        return p;
    }
    return {};
}

void Mobs_Update::spawn_web_rider(const Mob_Player_View& player,Chunk_Manager& chunks){
    if(!Web_Rider::eligible(m_web_riders,player.survival,player.alive,player.night,
                           player.night_light_floor,m_web_seed,player.day_count,m_web_last_day)){
        m_web_retry=0;return;
    }
    if(++m_web_retry<Web_Rider::retry_ticks)return;
    m_web_retry=0;
    if(m_hostiles.size()>126||m_sleeping_wild.has_compounds(Wild_Mob_Save::Compound_Family::Web)||
       std::ranges::any_of(m_hostiles,[](const auto& m){return m->kind()!=Hostile_Kind::EmberScrapper&&m->compound_id()!=0;}))return;
    const auto* gen=chunks.world_generator();
    if(!gen||gen->get_dimension_id()!=Dimension_Id::Overworld)return;

    constexpr std::array<glm::ivec2,12> ring{{{0,15},{10,13},{17,4},{18,-7},{11,-15},{0,-19},
                                            {-12,-16},{-16,-6},{-21,5},{-13,14},{5,22},{15,15}}};
    const auto origin=glm::ivec3(glm::floor(player.position));
    const unsigned phase=(m_web_seed+uint32_t(player.day_count)*5u)%unsigned(ring.size());
    const glm::vec3 eye=player.position+glm::vec3(0,player.eye_height,0);
    for(std::size_t i=0;i<ring.size();++i){
        const auto v=ring[(phase+i)%ring.size()];
        for(int dy:{0,1,-1,2,-2,3,-3,4,-4,5,-5}){
            const auto b=origin+glm::ivec3(v.x,dy,v.y);
            const auto foot=aquatic_block(chunks,b.x,b.y,b.z);
            const auto ground=aquatic_block(chunks,b.x,b.y-1,b.z);
            if(!foot||*foot!=Block_Types::Air||!ground)continue;
            const auto& surface=get_block_props(*ground);
            if(!surface.is_solid||surface.shape!=Block_Shape::None)continue;
            const auto light=chunks.get_packed_light_world(b.x,b.y,b.z);
            const int sky=light>>4;
            if(sky!=15||std::max({int(light&15u),int(std::lround(sky*player.sky_brightness)),
                                player.night_light_floor})>Config::hostile_spawn_max_light)continue;
            const auto biome=gen->try_biome_id(b.x,b.y-1,b.z);
            if(!biome||(*biome!=Biome_Id::Plains&&*biome!=Biome_Id::Forest&&*biome!=Biome_Id::Birch_Forest&&
                        *biome!=Biome_Id::Temperate_Rainforest))continue;
            const glm::vec3 at=glm::vec3(b)+glm::vec3(.5f,.02f,.5f);
            if(!has_line_of_sight(chunks,at+glm::vec3(0,1.35f,0),eye))continue;
            if(std::ranges::any_of(m_hostiles,[&](const auto& h){return !h->is_dying()&&
                glm::distance(h->get_position(),at)<2.0f;}))continue;
            const auto look=player.position-at;
            const float yaw=glm::degrees(std::atan2(look.x,look.z));
            auto spider=std::make_unique<Hostile_Mob>(Hostile_Kind::Spider,"Web Courser",at,2,false);
            const auto seat=Skeleton_Riding_Pose::anchor(at,yaw);
            auto archer=std::make_unique<Hostile_Mob>(Hostile_Kind::Skeleton,"Silkwatch Archer",seat,2,false);
            spider->restore_wild(spider->stats().max_health,yaw);archer->restore_wild(archer->stats().max_health,yaw);
            spider->set_web_mount(true);
            if(!spider->fits_at(at,chunks)||!web_seat_valid(*spider,*archer,chunks))continue;
            if(!spider->load_model()||!archer->load_model())return;
            const auto id=Web_Rider::identity(m_web_seed,player.day_count);
            if(!archer->set_web_riding(true))return;
            spider->set_compound_id(id);archer->set_compound_id(id);
            // Reserve both owners before the claim; never publish a partial spawn.
            m_hostiles.reserve(m_hostiles.size()+2);
            m_hostiles.push_back(std::move(spider));m_hostiles.push_back(std::move(archer));
            m_web_last_day=player.day_count;
            if(std::getenv("OPTICRAFT_WEB_RIDER_TRACE"))
                LOG_INFO("[WebRider] Spawn id="+std::to_string(id)+" pos="+std::to_string(at.x)+","+
                    std::to_string(at.y)+","+std::to_string(at.z)+" seat="+std::to_string(seat.x)+","+
                    std::to_string(seat.y)+","+std::to_string(seat.z)+" day="+std::to_string(player.day_count));
            return;
        }
    }
}

namespace {
bool storm_loaded_volume(const Chunk_Manager& chunks,glm::vec3 feet,float radius,float height){
    const auto lo=glm::ivec3(glm::floor(feet+glm::vec3(-radius,0.f,-radius)));
    const auto hi=glm::ivec3(glm::floor(feet+glm::vec3(radius,height,radius)));
    const auto a=chunks.get_chunk_coords_for_world(lo.x,lo.y,lo.z),b=chunks.get_chunk_coords_for_world(hi.x,hi.y,hi.z);
    for(int y=a.y;y<=b.y;++y)for(int z=a.z;z<=b.z;++z)for(int x=a.x;x<=b.x;++x)
        if(!chunks.is_chunk_loaded(x,y,z))return false;
    return true;
}
bool storm_open_eye(Chunk_Manager& chunks,glm::vec3 eye){
    const auto q=glm::ivec3(glm::floor(eye));
    return aquatic_block(chunks,q.x,q.y,q.z).has_value()&&
           !Liquid_Physics::point_in_water(chunks,eye)&&
           (chunks.get_packed_light_world(q.x,q.y,q.z)>>4)==15&&chunks.precipitation_open_column(q);
}
bool storm_safe_floor(Chunk_Manager& chunks,glm::vec3 p,float radius,float height){
    if(!storm_loaded_volume(chunks,p,radius,height))return false;
    const auto b=glm::ivec3(glm::floor(p));
    const auto floor=aquatic_block(chunks,b.x,b.y-1,b.z);
    if(!floor)return false;
    const auto& props=get_block_props(*floor);
    if(!props.is_solid||props.shape!=Block_Shape::None||
        !storm_open_eye(chunks,p+glm::vec3(0,1.f,0)))return false;
    constexpr float eps=.001f;
    const auto lo=glm::ivec3(glm::floor(p+glm::vec3(-radius,eps,-radius)));
    const auto hi=glm::ivec3(glm::floor(p+glm::vec3(radius,height-eps,radius)));
    for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
        const auto c=aquatic_block(chunks,x,y,z);
        if(!c)return false;
        const auto& p=get_block_props(*c);
        if(p.is_solid||p.state==Block_State::Liquid)return false;
    }
    return true;
}
std::string storm_point(glm::vec3 p){
    return std::to_string(p.x)+","+std::to_string(p.y)+","+std::to_string(p.z);
}
} // namespace

void Mobs_Update::open_storm_raid(bool enabled,uint32_t seed,Storm_Raid_State::State state) noexcept {
    m_storm_raid=enabled;m_storm_seed=seed;
    m_storm_state=!enabled?Storm_Raid_State::State{}:
        (Storm_Raid_State::valid(state)?state:Storm_Raid_State::spent);
    // Existing riders are independently authoritative even if a partial or
    // manually edited metadata file lost the spent stamp. Keep their rows;
    // do not admit a second encounter over them.
    if(enabled&&m_storm_state.phase!=Storm_Raid_State::Phase::Spent)
        m_sleeping_wild.each([&](const Record& r){
            if(r.group==Group::Hostile&&r.kind==Wild_Mob_Save::storm_rider_kind_id)
                m_storm_state=Storm_Raid_State::spent;
        });
    m_storm_resume=m_storm_state.phase==Storm_Raid_State::Phase::Warning?12u:0u;
    m_storm_retry=0;
    m_storm_omen.reset();
}

void Mobs_Update::offer_storm_raid(glm::ivec3 site,uint64_t strike,const Mob_Player_View& player,Chunk_Manager& chunks){
    using namespace Storm_Raid_State;
    if(!m_storm_raid||!m_hostiles_enabled||!player.overworld||!player.alive||!player.survival||
       m_storm_state.phase!=Phase::None)return;
    const auto p=glm::vec3(site)+glm::vec3(.5f,.02f,.5f);
    // A lightning floor may be valid for a visual point without being a safe
    // place for a whole apparition. No generation, loading, or voxel edits.
    if(!storm_safe_floor(chunks,p,.90f,1.95f))return;
    try{
        auto marker=std::make_unique<Hostile_Mob>(Hostile_Kind::StormOmen,"Storm Omen",p,2,false);
        if(!marker->load_model())return;
        const auto towards=player.position-p;
        marker->restore_wild(1.f,glm::degrees(std::atan2(towards.x,towards.z)));
        const auto id=Storm_Raid::identity(m_storm_seed,strike);
        if(!offer(m_storm_state,site.x,site.y,site.z,id))return;
        m_storm_omen=std::move(marker);
        if(std::getenv("OPTICRAFT_STORM_RAID_TRACE"))
            LOG_INFO("[StormRaid] Offer id="+std::to_string(id)+" pos="+storm_point(p)+" strike="+std::to_string(strike));
    }catch(const std::bad_alloc&){}
}

bool Mobs_Update::admit_storm_riders(glm::vec3 origin,const Mob_Player_View& player,Chunk_Manager& chunks){
    if(m_hostiles.size()>Storm_Raid::hostile_cap_before)return false;
    const auto eye=player.position+glm::vec3(0.f,player.eye_height,0.f);
    const auto direction=glm::vec2(player.position.x-origin.x,player.position.z-origin.z);
    if(glm::dot(direction,direction)<.5f)return false;
    const auto front=glm::normalize(direction);
    const auto base=glm::ivec3(glm::floor(origin));
    constexpr std::array<glm::ivec2,20> ring{{{0,4},{2,4},{4,4},{4,2},{5,0},{4,-2},{4,-4},{2,-4},
        {0,-5},{-2,-4},{-4,-4},{-4,-2},{-5,0},{-4,2},{-4,4},{-2,4},{1,6},{6,-1},{-1,-6},{-6,1}}};
    std::array<glm::vec3,Storm_Raid::rider_count> positions{};
    std::array<std::unique_ptr<Hostile_Mob>,Storm_Raid::rider_count> staged{};
    unsigned count=0;
    try{
        for(auto q:ring){
            // The approach stays in front of the apparition. Never put a
            // rider between the player and that already available retreat.
            if(glm::dot(glm::vec2(q),front)>0.f)continue;
            for(int dy:{0,1,-1,2,-2,3,-3}){
                const auto p=glm::vec3(base+glm::ivec3(q.x,dy,q.y))+glm::vec3(.5f,.02f,.5f);
                if(glm::distance(p,player.position)<Storm_Raid::safe_spawn_distance||
                   glm::distance(p,player.position)>16.f||
                   (count&&glm::distance(p,positions[0])<3.f)||
                   !storm_safe_floor(chunks,p,1.17f,hostile_stats(Hostile_Kind::StormRider).height)||
                   !has_line_of_sight(chunks,eye,p+glm::vec3(0,1.37f,0)))continue;
                if(std::ranges::any_of(m_hostiles,[&](const auto& h){
                    return !h->is_dying()&&glm::distance(h->get_position(),p)<2.f;
                }))continue;
                const auto aim=player.position-p;
                auto rider=std::make_unique<Hostile_Mob>(Hostile_Kind::StormRider,"Storm Rider",p,2,false);
                rider->restore_wild(rider->stats().max_health,glm::degrees(std::atan2(aim.x,aim.z)));
                if(!rider->fits_at(p,chunks)||!rider->load_model())continue;
                positions[count]=p;staged[count++]=std::move(rider);
                break;
            }
            if(count==Storm_Raid::rider_count)break;
        }
        if(count!=Storm_Raid::rider_count)return false;
        m_hostiles.reserve(m_hostiles.size()+count);
    }catch(const std::bad_alloc&){return false;}
    // This is the sole publish point. The standard world transaction writes
    // this spent state and these independent mob rows in the same checkpoint.
    const auto id=m_storm_state.id;
    if(!Storm_Raid_State::consume(m_storm_state))return false;
    for(auto& rider:staged)m_hostiles.push_back(std::move(rider));
    m_storm_omen.reset();
    if(std::getenv("OPTICRAFT_STORM_RAID_TRACE"))try{
        LOG_INFO("[StormRaid] Awaken id="+std::to_string(id)+" riders=2 p0="+storm_point(positions[0])+
            " p1="+storm_point(positions[1]));
    }catch(...){}
    return true;
}

void Mobs_Update::update_storm_raid(float dt,const Mob_Player_View& player,Chunk_Manager& chunks,Mob_Result& result){
    using namespace Storm_Raid_State;
    if(!m_hostiles_enabled||!player.overworld||m_storm_state.phase==Phase::None||m_storm_state.phase==Phase::Spent)return;
    const auto p=glm::vec3(m_storm_state.x,m_storm_state.y,m_storm_state.z)+glm::vec3(.5f,.02f,.5f);
    const auto d=player.position-p;
    const auto eye=player.position+glm::vec3(0.f,player.eye_height,0.f);
    const float horizontal=d.x*d.x+d.z*d.z;
    const auto within=[&](float radius){return horizontal<=radius*radius&&std::abs(d.y)<=Storm_Raid::approach_height;};
    const auto retreat=[&](const char* reason){
        if(m_storm_state.phase!=Phase::Warning)return;
        m_storm_state.phase=Phase::Waiting;m_storm_state.ticks=0;m_storm_resume=0;m_storm_retry=36;
        if(std::getenv("OPTICRAFT_STORM_RAID_TRACE"))
            LOG_INFO("[StormRaid] Retreat id="+std::to_string(m_storm_state.id)+" reason="+reason);
    };
    if(horizontal>50.f*50.f||!storm_loaded_volume(chunks,p,.90f,1.95f)){
        m_storm_omen.reset();
        if(horizontal>Storm_Raid::retreat_radius*Storm_Raid::retreat_radius)retreat("range");
        return;
    }
    if(!storm_safe_floor(chunks,p,.90f,1.95f)){
        m_storm_omen.reset();
        if(!m_storm_resume)retreat("site obstructed");
        return;
    }
    if(!m_storm_omen){
        try{
            auto marker=std::make_unique<Hostile_Mob>(Hostile_Kind::StormOmen,"Storm Omen",p,2,false);
            if(!marker->load_model())return;
            marker->restore_wild(1.f,glm::degrees(std::atan2(d.x,d.z)));
            m_storm_omen=std::move(marker);
        }catch(const std::bad_alloc&){return;}
    }
    m_storm_omen->animate_storm_omen(dt);
    if(m_storm_retry)--m_storm_retry;
    if(!player.survival||!player.alive){retreat("not active Survival");return;}
    // Distance before LOS, so a distant sign is only an animated model.
    if(!within(m_storm_state.phase==Phase::Warning?Storm_Raid::retreat_radius:Storm_Raid::approach_radius)){
        retreat("range");return;
    }
    if(!storm_open_eye(chunks,eye)||!has_line_of_sight(chunks,eye,p+glm::vec3(0,1.15f,0))){
        // During reopen a missing saved overhead cell is not proof of
        // actual cover. Leave the warning safely frozen until the approach
        // is confirmed again, or until the player retreats by distance.
        if(!m_storm_resume)retreat("cover");
        return;
    }
    if(m_storm_resume){
        if(m_storm_resume==12u){
            result.sound(Audio::Sound::Crystal,p,.95f,4);
            if(std::getenv("OPTICRAFT_STORM_RAID_TRACE"))
                LOG_INFO("[StormRaid] Resume warning id="+std::to_string(m_storm_state.id)+" ticks="+
                    std::to_string(m_storm_state.ticks));
        }
        --m_storm_resume;return;
    }
    if(m_storm_state.phase==Phase::Waiting){
        if(m_storm_retry||!begin(m_storm_state,Storm_Raid::warning_ticks))return;
        result.sound(Audio::Sound::Crystal,p,.95f,4);
        if(std::getenv("OPTICRAFT_STORM_RAID_TRACE"))
            LOG_INFO("[StormRaid] Warning id="+std::to_string(m_storm_state.id)+" ticks="+
                std::to_string(m_storm_state.ticks));
        return;
    }
    if(advance(m_storm_state))return;
    if(admit_storm_riders(p,player,chunks))result.sound(Audio::Sound::Thunder,p,.46f,4);
    else retreat("no fair loaded entry");
}

namespace {
bool bird_region_resident(glm::vec3 p,const Chunk_Manager& chunks){
    const auto lo=glm::ivec3(glm::floor(p+glm::vec3(-.63f,0.f,-.63f)));
    const auto hi=glm::ivec3(glm::floor(p+glm::vec3(.63f,1.28f,.63f)));
    const auto a=chunks.get_chunk_coords_for_world(lo.x,lo.y,lo.z),b=chunks.get_chunk_coords_for_world(hi.x,hi.y,hi.z);
    for(int y=a.y;y<=b.y;++y)for(int z=a.z;z<=b.z;++z)for(int x=a.x;x<=b.x;++x)
        if(!chunks.is_chunk_loaded(x,y,z))return false;
    return true;
}
bool bird_floor_volume(glm::vec3 p,const Chunk_Manager& chunks,bool require_dry){
    constexpr float eps=.001f;
    const auto lo=glm::ivec3(glm::floor(p+glm::vec3(-Bird_Raid::foot_radius,eps,-Bird_Raid::foot_radius)));
    const auto hi=glm::ivec3(glm::floor(p+glm::vec3(Bird_Raid::foot_radius,.79f,Bird_Raid::foot_radius)));
    for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
        const auto b=aquatic_block(chunks,x,y,z);
        if(!b)return false;
        const auto& pt=get_block_props(*b);
        if(pt.is_solid||(require_dry&&pt.state==Block_State::Liquid))return false;
    }
    return true;
}
} // namespace

bool Mobs_Update::bird_seat_valid(const Passive_Animal& bird,const Hostile_Mob& rider,
                                 glm::vec3 feet,Chunk_Manager& chunks) const {
    if(bird.is_dying()||rider.is_dying()||bird.is_baby()||bird.leash||!bird_floor_volume(feet,chunks,true)||
       !rider.fits_at(rider.get_position(),chunks))return false;
    const auto w=Liquid_Physics::sample(chunks,feet,bird.stats().height);
    const auto upper=Liquid_Physics::sample(chunks,rider.get_position(),rider.stats().height);
    return !w.body_in_liquid&&!w.head_in_liquid&&!upper.body_in_liquid&&!upper.head_in_liquid;
}

void Mobs_Update::unlink_bird_raid(uint64_t id,const char* reason) noexcept {
    if(!id)return;
    for(auto& h:m_hostiles)if(h->kind()==Hostile_Kind::EmberScrapper&&h->compound_id()==id){
        h->set_compound_id(0);h->set_bird_riding(false);
    }
    for(auto& b:m_chickens)if(b->raid_id()==id){
        b->set_raid_id(0);b->set_bird_carried(false);
    }
    m_sleeping_wild.unlink_compound(Wild_Mob_Save::Compound_Family::Bird,id);
    if(std::getenv("OPTICRAFT_BIRD_RAID_TRACE"))try{
        LOG_INFO("[BirdRaid] Detach id="+std::to_string(id)+" reason="+reason);
    }catch(...){}
}

void Mobs_Update::reap_bird_raids() noexcept {
    if(!m_bird_raids)return;
    for(const auto& h:m_hostiles)if(h->kind()==Hostile_Kind::EmberScrapper&&h->compound_id()&&h->is_dying())
        unlink_bird_raid(h->compound_id(),"death");
    for(const auto& b:m_chickens)if(b->raid_id()&&b->is_dying())unlink_bird_raid(b->raid_id(),"death");
}

void Mobs_Update::sleep_bird_raid(glm::vec3 player,float limit,Chunk_Manager& chunks){
    const auto far=[&](glm::vec3 p){
        const auto d=p-player;
        return d.x*d.x+d.z*d.z>limit*limit||std::abs(d.y)>128.f||
               !aquatic_block(chunks,int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));
    };
    for(std::size_t i=0;i<m_chickens.size();++i){
        const auto& b=m_chickens[i];
        const auto id=b->raid_id();
        if(!id||b->is_dying())continue;
        for(std::size_t j=0;j<m_hostiles.size();++j){
            const auto& r=m_hostiles[j];
            if(r->kind()!=Hostile_Kind::EmberScrapper||r->compound_id()!=id||r->is_dying())continue;
            if(!far(b->get_position())&&!far(r->get_position())&&bird_region_resident(b->get_position(),chunks))break;
            try{
                if(m_sleeping_wild.add_compound_pair(wild_record(*b),wild_record(*r))){
                    m_chickens.erase(m_chickens.begin()+i);m_hostiles.erase(m_hostiles.begin()+j);
                    if(std::getenv("OPTICRAFT_BIRD_RAID_TRACE"))
                        LOG_INFO("[BirdRaid] Sleep id="+std::to_string(id));
                    return;
                }
            }catch(const std::bad_alloc&){}
            break;
        }
    }
}

void Mobs_Update::wake_bird_raid(const Mob_Player_View& player,float range,Chunk_Manager& chunks){
    m_sleeping_wild.wake_compound(Wild_Mob_Save::Compound_Family::Bird,player.position,range,[&](const Record& low,const Record& high){
        if(!bird_region_resident(low.position,chunks)||!bird_floor_volume(low.position,chunks,false)||
           std::ranges::any_of(m_chickens,[id=low.compound_id](const auto& b){return b->raid_id()==id;})||
           std::ranges::any_of(m_hostiles,[id=low.compound_id](const auto& h){return h->kind()==Hostile_Kind::EmberScrapper&&h->compound_id()==id;}))
            return false;
        try{
            auto b=std::make_unique<Passive_Animal>(Passive_Kind::Chicken,"Chicken",low.position);
            auto r=std::make_unique<Hostile_Mob>(Hostile_Kind::EmberScrapper,"Ember Scrapper",high.position,high.tier,false);
            if(!r->fits_at(high.position,chunks)||!r->load_model()||!b->load_model())return false;
            Mob_Equipment gear;
            if(!Wild_Mob_Save::restore_equipment(high,gear))return false;
            b->restore_wild(low.hp,low.yaw,low.breeding,low.wool,low.wool_timer,low.egg_timer,low.fleece_color);
            b->custom_name=low.custom_name;b->leash=low.leash;
            if(!low.effects.empty())b->effects().deserialize(low.effects);
            r->restore_wild(high.hp,high.yaw);r->restore_equipment(std::move(gear));
            r->custom_name=high.custom_name;
            if(!high.effects.empty())r->effects().deserialize(high.effects);
            const auto bf=Bird_Raid::bird_at(high.position,high.yaw);
            const auto gap=bf-low.position;
            const bool seated=glm::dot(gap,gap)<=.25f*.25f&&r->set_bird_riding(true)&&bird_seat_valid(*b,*r,bf,chunks);
            if(seated){
                b->set_raid_id(low.compound_id);r->set_compound_id(high.compound_id);
                b->set_bird_carried(true);b->place_raid_bird(bf,high.yaw,false);
            }else r->set_bird_riding(false);
            m_chickens.reserve(m_chickens.size()+1);m_hostiles.reserve(m_hostiles.size()+1);
            const float bhp=b->get_health(),rhp=r->get_health();
            m_chickens.push_back(std::move(b));m_hostiles.push_back(std::move(r));m_wild_restore_grace=20;
            if(std::getenv("OPTICRAFT_BIRD_RAID_TRACE"))try{
                LOG_INFO(std::string("[BirdRaid] ")+(seated?"Reseat":"Wake detached")+" id="+std::to_string(low.compound_id)+
                    " bird="+std::to_string(bhp)+" rider="+std::to_string(rhp));
            }catch(...){}
            return true;
        }catch(const std::bad_alloc&){return false;}
    });
}

std::optional<Mobs_Update::Bird_Pair> Mobs_Update::bird_pair(Chunk_Manager& chunks){
    for(std::size_t i=0;i<m_hostiles.size();++i){
        auto& r=*m_hostiles[i];
        if(r.kind()!=Hostile_Kind::EmberScrapper||r.is_dying()||!r.compound_id())continue;
        const auto id=r.compound_id();
        Passive_Animal* found=nullptr;bool ambiguous=false;
        for(auto& bird:m_chickens)if(!bird->is_dying()&&bird->raid_id()==id){
            if(found){ambiguous=true;break;}found=bird.get();
        }
        if(!found||ambiguous){unlink_bird_raid(id,ambiguous?"ambiguous records":"orphan");continue;}
        const auto p=Bird_Raid::bird_at(r.get_position(),r.wild_yaw());
        const auto gap=p-found->get_position();
        if(glm::dot(gap,gap)>.25f*.25f||!r.set_bird_riding(true)||!bird_seat_valid(*found,r,p,chunks)){
            unlink_bird_raid(id,"seat no longer aligned");continue;
        }
        found->set_bird_carried(true);
        return Bird_Pair{i,found};
    }
    return {};
}

void Mobs_Update::spawn_bird_raid(const Mob_Player_View& player,Chunk_Manager& chunks){
    if(!Bird_Raid::eligible(m_bird_raids,player.survival,player.alive,player.night,
                           player.night_light_floor,m_bird_seed,player.day_count,m_bird_last_day)){
        m_bird_retry=0;return;
    }
    if(++m_bird_retry<Bird_Raid::retry_ticks)return;
    m_bird_retry=0;
    if(m_hostiles.size()>Bird_Raid::max_hostiles_at_admission||
       m_sleeping_wild.has_compounds(Wild_Mob_Save::Compound_Family::Bird)||
       std::ranges::any_of(m_chickens,[](const auto& b){return b->raid_id()!=0;}))return;
    const auto* gen=chunks.world_generator();
    if(!gen||gen->get_dimension_id()!=Dimension_Id::Overworld)return;
    constexpr std::array<glm::ivec2,12> ring{{{0,13},{8,11},{14,5},{16,-5},{9,-12},{0,-17},
                                            {-11,-13},{-13,-5},{-17,4},{-9,14},{4,17},{12,12}}};
    const auto origin=glm::ivec3(glm::floor(player.position));
    const auto phase=(m_bird_seed+uint32_t(player.day_count)*7u)%ring.size();
    const auto eye=player.position+glm::vec3(0.f,player.eye_height,0.f);
    for(std::size_t i=0;i<ring.size();++i){
        const auto v=ring[(i+phase)%ring.size()];
        for(int dy:{0,1,-1,2,-2,3,-3,4,-4,5,-5}){
            const auto b=origin+glm::ivec3(v.x,dy,v.y);
            const auto foot=aquatic_block(chunks,b.x,b.y,b.z),ground=aquatic_block(chunks,b.x,b.y-1,b.z);
            if(!foot||*foot!=Block_Types::Air||!ground)continue;
            const auto& g=get_block_props(*ground);
            if(!g.is_solid||g.shape!=Block_Shape::None)continue;
            const auto light=chunks.get_packed_light_world(b.x,b.y,b.z);
            const int sky=light>>4;
            if(sky!=15||std::max({int(light&15u),int(std::lround(sky*player.sky_brightness)),
                                player.night_light_floor})>Config::hostile_spawn_max_light)continue;
            const auto biome=gen->try_biome_id(b.x,b.y-1,b.z);
            if(!biome||(*biome!=Biome_Id::Plains&&*biome!=Biome_Id::Forest&&*biome!=Biome_Id::Birch_Forest&&
                       *biome!=Biome_Id::Steppe&&*biome!=Biome_Id::Taiga))continue;
            const glm::vec3 feet=glm::vec3(b)+glm::vec3(.5f,.02f,.5f);
            if(!bird_region_resident(feet,chunks)||!bird_floor_volume(feet,chunks,true)||
               !has_line_of_sight(chunks,feet+glm::vec3(0,1.2f,0),eye))continue;
            if(std::ranges::any_of(m_hostiles,[&](const auto& h){
                if(h->is_dying())return false;
                const float minimum=h->compound_id()?20.f:1.6f;
                return glm::distance(h->get_position(),feet)<minimum;
            })||
               std::ranges::any_of(m_chickens,[&](const auto& bird){return !bird->is_dying()&&glm::distance(bird->get_position(),feet)<1.f;}))continue;
            const auto aim=player.position-feet;
            const float yaw=glm::degrees(std::atan2(aim.x,aim.z));
            const auto seat=Bird_Riding_Pose::anchor(feet,yaw);
            try{
                auto bird=std::make_unique<Passive_Animal>(Passive_Kind::Chicken,"Chicken",feet);
                auto rider=std::make_unique<Hostile_Mob>(Hostile_Kind::EmberScrapper,"Ember Scrapper",seat,2,false);
                if(!rider->fits_at(seat,chunks))continue;
                if(!bird->load_model()||!rider->load_model()||!rider->set_bird_riding(true))return;
                rider->restore_wild(rider->stats().max_health,yaw);
                if(!bird_seat_valid(*bird,*rider,feet,chunks))continue;
                const auto id=Bird_Raid::identity(m_bird_seed,player.day_count);
                bird->set_raid_id(id);bird->set_bird_carried(true);bird->place_raid_bird(feet,yaw,false);
                rider->set_compound_id(id);
                m_chickens.reserve(m_chickens.size()+1);m_hostiles.reserve(m_hostiles.size()+1);
                m_chickens.push_back(std::move(bird));m_hostiles.push_back(std::move(rider));
                m_bird_last_day=player.day_count;
                if(std::getenv("OPTICRAFT_BIRD_RAID_TRACE"))
                    LOG_INFO("[BirdRaid] Spawn id="+std::to_string(id)+" pos="+std::to_string(feet.x)+","+
                        std::to_string(feet.y)+","+std::to_string(feet.z)+" seat="+std::to_string(seat.x)+","+
                        std::to_string(seat.y)+","+std::to_string(seat.z)+" day="+std::to_string(player.day_count));
                return;
            }catch(const std::bad_alloc&){return;}
        }
    }
}

void Mobs_Update::spawn_missing_hostiles(Hostile_Kind kind, const glm::vec3& player_position, Chunk_Manager& chunks,
                                         float sky_brightness, int night_light_floor) {
    static std::mt19937 s_rng(std::random_device{}());
    const Hostile_Stats& st = hostile_stats(kind);
    const int index = index_of(kind);

    int count = 0;
    unsigned dune_count=0,rime_count=0;
    for (const auto& hostile : m_hostiles) {
        if(hostile->is_dying()||hostile->compound_id()||hostile->marsh_home()||hostile->village_rally())continue;
        if(hostile->kind()==kind)++count;
        else if(kind==Hostile_Kind::Zombie&&hostile->kind()==Hostile_Kind::DuneWorn){++count;++dune_count;}
        else if(kind==Hostile_Kind::Skeleton&&hostile->kind()==Hostile_Kind::RimeArcher){++count;++rime_count;}
    }
    const int target_count = !m_night ? st.min_count :
        (m_difficulty == 0 ? std::max(1, st.min_count / 2) : st.min_count * m_difficulty);
    if (count >= target_count) return;
    if (m_hostile_respawn_cooldown[index] > 0.0f) return;
    if(kind>=Hostile_Kind::SporeCrawler)m_hostile_respawn_cooldown[index]=1.f;

    // Одна попытка за тик: точка в кольце вокруг игрока, поверхность под ней и биом.
    std::optional<glm::vec3> spawn_position;
    Ground_Spawn_Site site;
    { OC_ZONE("Hostile spawn::find ground"); spawn_position = find_ground_spawn(
        player_position, std::min(16.0f, m_spawn_radius * 0.7f), m_spawn_radius, Spawn_Group::Hostile, false, 1.0f, chunks, s_rng,
        (kind==Hostile_Kind::Zombie||kind==Hostile_Kind::Skeleton)?&site:nullptr);
    }
    if (!spawn_position) return; // незагруженный чанк или неподходящий биом — в другой раз
    { OC_ZONE("Hostile spawn::species restrictions");
      if (!natural_spawn_allowed(st.label, *spawn_position)) return; }

    // Враги появляются только там, где освещение меньше порога: свет в клетке над землёй —
    // максимум из блочного света и солнечного (солнечный гаснет к ночи вместе с sky_brightness).
    const int bx = static_cast<int>(std::floor(spawn_position->x));
    const int bz = static_cast<int>(std::floor(spawn_position->z));
    const int feet_y = static_cast<int>(std::floor(spawn_position->y));
    if(const auto* generator=chunks.world_generator();generator && generator->get_dimension_id()==Dimension_Id::Nether){
        const int biome=generator->get_nether_biome(bx,bz);
        if(!Nether_Fauna::habitat_allows(kind,biome))return;
    }
    const uint8_t packed_light = chunks.get_packed_light_world(bx, feet_y, bz);
    const int block_light = packed_light & 0x0F;
    const int sky_light = packed_light >> 4;
    const int sky_part = static_cast<int>(std::lround(static_cast<float>(sky_light) * sky_brightness));
    const int light = std::max({block_light, sky_part, night_light_floor});
    if (light > Config::hostile_spawn_max_light) return;

    // Wide non-humanoid bodies need clear resident cells, not a single free column.
    if(kind==Hostile_Kind::RiftScarab||kind==Hostile_Kind::SporeCrawler||Nether_Fauna::is_native(kind)){
        const auto p=*spawn_position;const float r=st.width*.5f-.001f;
        for(int y=int(std::floor(p.y));y<=int(std::floor(p.y+st.height-.001f));++y)
            for(int z=int(std::floor(p.z-r));z<=int(std::floor(p.z+r));++z)
                for(int x=int(std::floor(p.x-r));x<=int(std::floor(p.x+r));++x){
                    auto c=chunks.get_chunk_coords_for_world(x,y,z);
                    if(!chunks.is_chunk_loaded(c.x,c.y,c.z))return;
                    const auto& b=get_block_props(chunks.get_block_world(x,y,z));
                    if(b.is_solid||b.state==Block_State::Liquid)return;
                }
    }
    if(kind==Hostile_Kind::DuskHarrow){
        const auto* g=chunks.world_generator();auto b=g?g->try_biome_id(bx,feet_y-1,bz):std::optional<Biome_Id>{};
        if(!b||(*b!=Biome_Id::Taiga&&*b!=Biome_Id::Snowy_Taiga&&*b!=Biome_Id::Forest))return;
    }
    if(kind==Hostile_Kind::Slime){const auto* g=chunks.world_generator();if(g && g->get_dimension_id()==Dimension_Id::Nether){if(g->get_nether_biome(bx,bz)!=4)return;}else{auto b=g?g->try_biome_id(bx,feet_y-1,bz):std::optional<Biome_Id>{};if(!b||(*b!=Biome_Id::Slime&&*b!=Biome_Id::Swamp&&*b!=Biome_Id::Mangrove_Swamp))return;}}
    auto spawned_kind=kind;
    if(kind==Hostile_Kind::Zombie){
        const auto* gen=chunks.world_generator();
        constexpr int dune_index=static_cast<int>(Hostile_Kind::DuneWorn);
        if(gen&&Dune_Worn::habitat(gen->get_dimension_id()==Dimension_Id::Overworld,m_night,
                                  site.biome==Biome_Id::Desert,sky_light==15,feet_y-1,site.terrain_y)&&
           dune_count<Dune_Worn::population_cap&&m_hostile_respawn_cooldown[dune_index]<=0.f&&
           natural_spawn_allowed(hostile_stats(Hostile_Kind::DuneWorn).label,*spawn_position)){
            static std::mt19937 dune_rng(std::random_device{}());
            if(Dune_Worn::replacement(dune_count,std::uniform_int_distribution<int>(0,1)(dune_rng),true))
                spawned_kind=Hostile_Kind::DuneWorn;
        }
    }else if(kind==Hostile_Kind::Skeleton){
        const auto* gen=chunks.world_generator();
        constexpr int rime_index=static_cast<int>(Hostile_Kind::RimeArcher);
        const bool snow=site.biome==Biome_Id::Snowy_Taiga||site.biome==Biome_Id::Ice_Fields;
        if(gen&&Rime_Archer::habitat(gen->get_dimension_id()==Dimension_Id::Overworld,m_night,
                                   snow,sky_light==15,feet_y-1,site.terrain_y)&&
           Rime_Archer::can_replace(rime_count,m_hostile_respawn_cooldown[rime_index]<=0.f)&&
           natural_spawn_allowed(hostile_stats(Hostile_Kind::RimeArcher).label,*spawn_position)){
            static std::mt19937 rime_rng(std::random_device{}());
            if(std::uniform_int_distribution<int>(0,1)(rime_rng)==0)spawned_kind=Hostile_Kind::RimeArcher;
        }
    }
    static int s_counter[static_cast<size_t>(Hostile_Kind::Count)] = {};
    const auto& spawned_stats=hostile_stats(spawned_kind);
    const auto spawned_index=index_of(spawned_kind);
    auto hostile = std::make_unique<Hostile_Mob>(spawned_kind,
        std::string(spawned_stats.label) + " #" + std::to_string(++s_counter[spawned_index]), *spawn_position);
    bool model_loaded;
    { OC_ZONE("Hostile spawn::load model"); model_loaded = hostile->load_model(); }
    if (!model_loaded) {
        LOG_ERROR(std::string("spawn_missing_hostiles: failed to load ") + spawned_stats.model_path);
        m_hostile_respawn_cooldown[spawned_index] = 30.0f;
        return;
    }
    m_hostiles.push_back(std::move(hostile));
}

void Mobs_Update::spawn_missing_horses(const glm::vec3& player_position, Chunk_Manager& chunks) {
    static int s_horse_counter = 0;
    static std::mt19937 s_rng(std::random_device{}());

    int wild_horses=0,wild_donkeys=0;
    for(const auto& horse:m_horses)if(!horse->is_tamed()&&!horse->is_dying()&&!horse->is_mule())
        ++(horse->is_pack_donkey()?wild_donkeys:wild_horses);
    const bool needs_donkey=wild_donkeys==0;
    if(wild_horses>=Config::min_horse_count&&!needs_donkey)return;
    // Keep the pre-existing horse quota. One additional donkey can share the
    // same grassland spawn search and global wild budget.
    const bool donkey=needs_donkey&&wild_horses>=Config::min_horse_count;
    if (m_horse_respawn_cooldown > 0.0f) return; // недавно кого-то убили — даём миру опустеть

    if (remaining_wild_spawn_slots() == 0) return;

    // Одна попытка за кадр: лошадь встаёт на траву (два свободных блока над ней) в подходящем биоме.
    const std::optional<glm::vec3> spawn_position = find_ground_spawn(
        player_position, std::min(16.0f, m_spawn_radius * 0.7f), m_spawn_radius,
        Spawn_Group::Horse, true, 1.02f, chunks, s_rng);
    if (!spawn_position) return;

    if (!natural_spawn_allowed("Horse", *spawn_position)) return;
    auto horse=std::make_unique<Horse>(std::string(donkey?"Pack donkey #":"Horse #")+std::to_string(++s_horse_counter),*spawn_position,donkey);
    if(!horse->load_equine_model()){
        LOG_ERROR("spawn_missing_horses: failed to load equine model");
        m_horse_respawn_cooldown = 30.0f; // не долбим диск загрузкой битой модели каждый кадр
        return;
    }
    m_horses.push_back(std::move(horse));
}

void Mobs_Update::update_breeding(const glm::vec3& player_position,const Chunk_Manager& chunks) {
    // --- Свиньи ---
    {
        std::vector<std::unique_ptr<Pig>> babies;
        for (auto [a, b] : find_breeding_pairs<Pig>(m_pigs,nullptr,m_ridden_pig)) {
            if (!a->breeding().in_love() || !b->breeding().in_love()) continue; // уже участвовали в другой паре
            a->breeding().finish_breeding();
            b->breeding().finish_breeding();
            const glm::vec3 pos = (a->get_position() + b->get_position()) * 0.5f + glm::vec3(0.0f, 0.3f, 0.0f);
            auto baby = std::make_unique<Pig>("Piglet", pos);
            if (baby->load_model("assets/mobs/pig.glb")) {
                LOG_INFO("Pig born");
                baby->breeding().make_baby();
                babies.push_back(std::move(baby));
            }
        }
        for (auto& baby : babies) m_pigs.push_back(std::move(baby));
    }
    // --- Коровы и овцы: пары ищутся внутри одного вида ---
    for (Passive_Kind kind : {Passive_Kind::Cow, Passive_Kind::Sheep, Passive_Kind::Chicken}) {
        const Passive_Stats& st = passive_stats(kind);
        auto& list = passive_list(kind);
        std::vector<std::unique_ptr<Passive_Animal>> babies;
        for (auto [a, b] : find_breeding_pairs(list)) {
            if (!a->breeding().in_love() || !b->breeding().in_love()) continue; // уже участвовали в другой паре
            a->breeding().finish_breeding();
            b->breeding().finish_breeding();
            const glm::vec3 pos = (a->get_position() + b->get_position()) * 0.5f + glm::vec3(0.0f, 0.3f, 0.0f);
            auto baby = std::make_unique<Passive_Animal>(kind, std::string(st.label) + " baby", pos);
            if (baby->load_model()) {
                LOG_INFO(std::string(st.label) + " born");
                baby->breeding().make_baby();
                if(kind==Passive_Kind::Sheep)
                    baby->dye_fleece(Sheep_Fleece::inherited(a->fleece_color(),b->fleece_color(),
                        std::uniform_int_distribution<int>(0,1)(m_aquatic_rng)!=0));
                babies.push_back(std::move(baby));
            }
        }
        for (auto& baby : babies) list.push_back(std::move(baby));
    }
    // --- Лошади (жеребёнок запоминает, чем кормили родителей) ---
    {
        const auto birth_site=[&](glm::vec3 feet){
            const auto p=glm::ivec3(glm::floor(feet));
            const auto floor=aquatic_block(chunks,p.x,p.y-1,p.z);
            if(!floor||!get_block_props(*floor).is_solid)return false;
            const float r=Config::horse_width*.25f;
            const auto lo=glm::ivec3(glm::floor(feet-glm::vec3(r,0,r)));
            const auto hi=glm::ivec3(glm::floor(feet+glm::vec3(r,Config::horse_height*.5f+.3f,r)));
            for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
                const auto type=aquatic_block(chunks,x,y,z);
                if(!type||*type==Block_Types::Water||*type==Block_Types::Lava||get_block_props(*type).is_solid)
                    return false;
            }
            return true;
        };
        // The candidate list contains stable heap pointers, so publishing a
        // foal does not invalidate it even if the owner vector reallocates.
        for(auto [a,b]:find_breeding_pairs(m_horses,&player_position)){
            const auto kind=Equine::offspring(a->breeding_parent(),b->breeding_parent());
            if(!kind)continue; // one parent might already have paired this tick
            const auto ap=a->get_position(),bp=b->get_position(),feet=(ap+bp)*.5f;
            if(*kind==Equine::Kind::Mule&&
               (std::abs(ap.y-bp.y)>1.f||!birth_site(feet)||
                !has_line_of_sight(chunks,ap+glm::vec3(0,1,0),bp+glm::vec3(0,1,0))))continue;
            const auto feed_a=a->get_last_food(),feed_b=b->get_last_food();
            try {
                const auto label=*kind==Equine::Kind::Horse?"Foal":*kind==Equine::Kind::Donkey?"Donkey foal":"Mule foal";
                auto baby=std::make_unique<Horse>(label,
                                                feet+glm::vec3(0,.3f,0),*kind);
                if(!baby->load_equine_model())continue;
                baby->breeding().make_baby();
                baby->set_parent_foods(feed_a,feed_b);
                m_horses.push_back(std::move(baby)); // reserve/commit before cooldown
            }catch(const std::bad_alloc&){continue;}
            a->breeding().finish_breeding();
            b->breeding().finish_breeding();
            try{LOG_INFO(std::string(*kind==Equine::Kind::Donkey?"Donkey":Equine::name(*kind))+" born; parents last food: "+
                         get_block_props(feed_a).name+" / "+get_block_props(feed_b).name);}catch(...){}
        }
    }
}

// --- Отрисовка -------------------------------------------------------------------------------

unsigned Mobs_Update::zombies_contact_villagers(Village_System& villages,const Chunk_Manager& chunks,glm::vec3 near_player){
    if(!villages.resident_count())return 0;
    unsigned turns=0;
    for(auto& hostile:m_hostiles){
        if(!hostile->can_strike_villager())continue;
        const auto p=hostile->get_position(),d=p-near_player;
        if(glm::dot(d,d)>36.f*36.f)continue;
        const float damage=hostile->effects().attack_damage(float(hostile->stats().attack_damage));
        const auto contact=villages.zombie_contact(chunks,p,hostile->get_eye(),hostile->stats().attack_reach,damage);
        if(contact==Village_System::Zombie_Contact::None)continue;
        hostile->record_villager_strike();
        if(contact==Village_System::Zombie_Contact::Turned)++turns;
    }
    return turns;
}

std::vector<glm::vec3> Mobs_Update::hostile_positions() const {
    std::vector<glm::vec3> positions;
    positions.reserve(m_hostiles.size());
    for(const auto& hostile:m_hostiles)
        if(!hostile->is_dying()&&!hostile->effects().has(Status_Effect::Invisibility)) positions.push_back(hostile->get_position());
    return positions;
}

float Mobs_Update::trace_guardian_shot(glm::vec3 origin,glm::vec3 direction,float reach,float damage,Dropped_Item_Manager* drops) const{
    Hostile_Mob* nearest=nullptr;
    float best=reach;
    for(const auto& hostile:m_hostiles){
        if(hostile->is_dying())continue;
        const auto hit=hostile->raycast_body_part(origin,direction,best);
        if(hit&&hit.distance<=best){best=hit.distance;nearest=hostile.get();}
    }
    if(!nearest)return -1.f;
    if(damage>0.f&&drops)
        with_hostile_armor(*nearest,*drops,[&](Death_Admission a){return nearest->take_damage(damage,origin,a);});
    return best;
}

bool Mobs_Update::damage_hostile_near(const glm::vec3& from,float radius,float damage,Dropped_Item_Manager& drops) {
    Hostile_Mob* nearest=nullptr;
    float best=radius*radius;
    for(const auto& hostile:m_hostiles) {
        if(hostile->is_dying()||hostile->effects().has(Status_Effect::Invisibility))continue;
        const glm::vec3 d=hostile->get_position()-from;
        const float distance2=glm::dot(d,d);
        if(distance2<best){best=distance2;nearest=hostile.get();}
    }
    if(!nearest)return false;
    with_hostile_armor(*nearest,drops,[&](Death_Admission a){return nearest->take_damage(damage,from,a);});
    return true;
}

void Mobs_Update::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient, Effect_Particles* particles, std::vector<Mob_Effect_Source>* sources) const {
    unsigned marks=0;
    auto append_effect=[&](const Status_Effects& effects, glm::vec3 position, float height, float radius,
                           const Mob& visual,bool daylight=false,bool live=true) {
        if(particles) particles->append(effects,position,height,radius);
        if(!sources)return;
        const auto mark=live?effects.beacon_mark_remaining():0.f;
        if(effects.empty()&&!daylight&&mark<=0.f)return;
        Mob_Effect_Source e{effects,position,height,radius,false,daylight||effects.ember_burning()};
        if(mark>0.f&&marks<Beacon_Arrow::max_markers_per_view){
            const auto p=glm::vec3(view*glm::vec4(position,1.f));
            if(glm::dot(p,p)<=Beacon_Arrow::view_limit*Beacon_Arrow::view_limit)
                if((e.beacon_body=visual.capture_beacon_body(mark)))++marks;
        }
        sources->push_back(std::move(e));
    };
    auto nearby=[&](glm::vec3 p){const auto q=glm::vec3(view*glm::vec4(p,1.f));return glm::dot(q,q)<=96.f*96.f;};
    if(m_storm_omen&&nearby(m_storm_omen->get_position())){
        m_storm_omen->render(shader,view,projection,ambient);
        if(sources&&m_storm_state.phase==Storm_Raid_State::Phase::Warning)
            sources->push_back({{},m_storm_omen->get_position(),
                1.f-float(m_storm_state.ticks)/float(Storm_Raid::warning_ticks),2.35f,
                false,false,Heathwatch_Weaver::Mark::Warning});
    }
    m_cold_families.visit([&](const Cold_Family::Animal& a){
        if(!nearby(a.get_position()))return;
        if(!a.is_dying())append_effect(a.effects(),a.get_position(),a.height(),a.radius(),a.visual);
        if(!a.effects().has(Status_Effect::Invisibility))a.visual.render(shader,view,projection,ambient);
    });
    for(const auto& a:m_aquatic) if(!a->is_dying()&&(!a->owned||nearby(a->position))){
        if(particles||sources){const auto& st=Aquatic::get(a->kind);const float scale=a->pet.baby?.6f:1.f;append_effect(a->effects(),a->position,st.height*scale,st.radius*scale+.12f,a->model);}
        if(!a->effects().has(Status_Effect::Invisibility))a->model.render(shader,view,projection,ambient);
        if(a->cargo)for(size_t i=0;i<a->cargo->slots.size()/27;++i){
            const float yaw=glm::radians(a->yaw),x=(float(i)-float(a->cargo->slots.size()/27-1)*.5f)*.88f,z=-.88f;
            a->chest_model.set_position(a->position+glm::vec3(x*std::cos(yaw)+z*std::sin(yaw),3.0f,-x*std::sin(yaw)+z*std::cos(yaw)));
            a->chest_model.set_yaw_degrees(a->yaw);
            a->chest_model.render(shader,view,projection,ambient);
        }
    }
    for (const auto& boss : m_bosses) {
        if(sources)if(const auto mark=boss->rift_watch_tell();mark&&nearby(mark->center))
            sources->push_back({{},mark->center,mark->progress,mark->radius,false,false,
                mark->impact?Heathwatch_Weaver::Mark::Impact:Heathwatch_Weaver::Mark::Warning});
        if((particles||sources)&&!boss->is_dying()&&(!boss->effects().empty()||boss->effects().beacon_mark_remaining()>0.f)){glm::vec3 lo,hi;boss->compute_hitbox(lo,hi);append_effect(boss->effects(),boss->get_position(),hi.y-lo.y,(hi.x-lo.x)*.5f+.12f,boss->beacon_visual());}
        boss->render(shader, view, projection, ambient);
    }
    for (const auto& knight : m_knights) {
        if((particles||sources)&&!knight->is_dying())append_effect(knight->effects(),knight->get_position(),Knight_Ai::VISUAL_HEIGHT,1.75f,knight->beacon_visual());
        if(!knight->effects().has(Status_Effect::Invisibility))knight->render(shader, view, projection, ambient);
    }
    auto emit=[&](const auto& mob){if((particles||sources)&&!mob->is_dying()&&(!mob->effects().empty()||mob->effects().beacon_mark_remaining()>0.f)){const auto lo=mob->get_hitbox_min(),hi=mob->get_hitbox_max();append_effect(mob->effects(),mob->get_position(),hi.y-lo.y,std::max(hi.x-lo.x,hi.z-lo.z)*.5f+.12f,mob->beacon_visual());}};
    for (const auto& pig : m_pigs) {
        emit(pig);
        if(!pig->effects().has(Status_Effect::Invisibility))pig->render(shader, view, projection, ambient);
    }
    for (const auto& cow : m_cows) {
        emit(cow);
        if(!cow->effects().has(Status_Effect::Invisibility))cow->render(shader, view, projection, ambient);
    }
    for (const auto& sheep : m_sheep) {
        emit(sheep);
        if(!sheep->effects().has(Status_Effect::Invisibility))sheep->render(shader, view, projection, ambient);
    }
    for (const auto& chicken : m_chickens){emit(chicken);if(!chicken->effects().has(Status_Effect::Invisibility))chicken->render(shader,view,projection,ambient);}
    for (const auto& horse : m_horses) {
        if(horse->is_tamed()&&!nearby(horse->get_position()))continue;
        emit(horse);
        if(!horse->effects().has(Status_Effect::Invisibility))horse->render(shader, view, projection, ambient);
    }
    for (const auto& hostile : m_hostiles) {
        if(sources&&hostile->kind()==Hostile_Kind::HeathwatchWeaver&&!hostile->is_dying()){
            const auto& rune=hostile->heathwatch_cast();
            if(rune.mark()!=Heathwatch_Weaver::Mark::None&&nearby(rune.center))
                sources->push_back({{},rune.center,rune.progress(),Heathwatch_Weaver::radius,false,false,rune.mark()});
        }
        if(sources&&hostile->daylight_fire()&&nearby(hostile->get_position())){
            const auto& stats=hostile->stats();
            const auto pose=hostile->saved_skeleton_rest();
            const float height=pose==Skeleton_Wake::Rest::Lying?.65f:
                               pose==Skeleton_Wake::Rest::Seated?1.24f:stats.height;
            append_effect(hostile->effects(),hostile->get_position(),height,stats.width*.5f,
                          hostile->beacon_visual(),true,!hostile->is_dying());
        }else emit(hostile);
        if(!hostile->effects().has(Status_Effect::Invisibility))hostile->render(shader, view, projection, ambient);
    }
}

namespace {
// Без транзакции награды летальный экологический урон не завершает бой.
bool damage_knight_with_crown(Knight_Ai& knight,float damage,glm::vec3 attacker,Dropped_Item_Manager& drops) {
    std::function<void()> publish;
    const auto loot=std::array{Item_Stack{Thorn_Crown::item,1}};
    auto prepare=[&] {return drops.prepare_mob_rewards(knight.get_position(),loot,0,publish);};
    try {
        const bool killed=knight.take_damage(damage,attacker,Death_Admission::from(prepare));
        if (killed&&publish) publish();
        return killed;
    } catch (const std::bad_alloc&) {return false;}
}
void hurt_rabbit_environment(Aquatic::Creature& a,float next,bool heated,Dropped_Item_Manager& drops){
    if(next>0.f||a.pet.baby){a.health=next;return;}
    static std::mt19937 rng(std::random_device{}());
    auto staged=rng;
    const auto r=Rabbit_Loot::roll([&](int l,int h){return std::uniform_int_distribution<int>(l,h)(staged);},
        false,heated,false,0);
    std::array<Item_Stack,2> loot{};
    std::size_t count=0;
    Rabbit_Loot::publish(r,[&](Block_Types b,int n){loot[count++]={b,n};});
    try{
        std::function<void()> publish;
        if(count&&!drops.prepare_mob_rewards(a.position,std::span<const Item_Stack>(loot.data(),count),0,publish))return;
        a.health=0.f;
        if(publish)publish();
        rng=staged;
    }catch(const std::bad_alloc&){}
}
}

void Mobs_Update::damage_environment(const glm::vec3& center,Chunk_Manager& chunks,Dropped_Item_Manager& drops,bool rainy){
    auto nearby=[&](glm::vec3 p){auto d=p-center;return glm::dot(d,d)<=144.f*144.f;};
    auto heat=[&](glm::vec3 feet,float radius,float height,Status_Effects& effects,bool innate=false){
        const auto burn=Ember_Arrow::pulse(chunks,effects,feet,height,rainy,innate);
        return innate?0:std::max(burn,Environment_Damage::contact_body(chunks,feet,radius,height,effects));
    };
    auto ground=[&](auto& list,auto size){for(auto& m:list){if(m->is_dying()||!nearby(m->get_position()))continue;const auto [radius,height]=size(*m);const auto n=heat(m->get_position(),radius,height,m->effects());if(n)m->take_drowning_damage(float(n));}};
    m_cold_families.visit([&](Cold_Family::Animal& a){
        if(a.is_dying()||!nearby(a.get_position()))return;
        const int n=heat(a.get_position(),a.radius(),a.height(),a.effects());
        if(n)a.take_drowning_damage(float(n));
    });
    ground(m_pigs,[](const auto& m){return std::pair{Config::pig_width*.5f*m.breeding().size_factor(),Config::pig_height*m.breeding().size_factor()};});
    auto passive=[](const auto& m){return std::pair{m.stats().width*.5f*m.breeding().size_factor(),m.stats().height*m.breeding().size_factor()};};
    ground(m_cows,passive);ground(m_chickens,passive);
    for(auto& sheep:m_sheep){
        if(sheep->is_dying()||!nearby(sheep->get_position()))continue;
        const auto [radius,height]=passive(*sheep);
        const auto n=heat(sheep->get_position(),radius,height,sheep->effects());
        if(!n)continue;
        try{
            std::function<void()> publish;
            auto admit=[&]{
                if(sheep->is_baby())return true;
                static std::mt19937 rng(std::random_device{}());
                auto staged=rng;
                std::array<Item_Stack,2> loot{};
                size_t count=0;
                Sheep_Meat::publish([&](int l,int h){return std::uniform_int_distribution<int>(l,h)(staged);},
                    false,true,0,sheep->has_wool()?sheep->fleece_item():Block_Types::Air,
                    [&](Item_Stack item){loot[count++]=item;});
                if(!drops.prepare_mob_rewards(sheep->get_position(),{loot.data(),count},0,publish))return false;
                rng=staged;return true;
            };
            if(sheep->take_drowning_damage(float(n),Death_Admission::from(admit))&&publish)publish();
        }catch(const std::bad_alloc&){}
    }
    ground(m_horses,[](const auto& m){return std::pair{Config::horse_width*.5f*m.breeding().size_factor(),Config::horse_height*m.breeding().size_factor()};});
    // Emberback and Basalt Hopper are native to lava-scoured areas, not ordinary fire victims.
    for(auto& m:m_hostiles){
        if(m->is_dying()||!nearby(m->get_position()))continue;
        const int n=heat(m->get_position(),m->stats().width*.5f,m->stats().height,m->effects(),m->innate_fire_immunity());
        if(n)with_hostile_armor(*m,drops,[&](Death_Admission admission){return m->take_drowning_damage(float(n),admission);});
    }
    for(auto& a:m_aquatic){
        if(a->is_dying()||!nearby(a->position))continue;
        const auto& st=Aquatic::get(a->kind);
        const float scale=a->pet.baby?.6f:1.f;
        const auto n=heat(a->position,st.radius*scale,st.height*scale,a->effects());
        if(!n)continue;
        const float next=std::max(0.f,a->health-n*a->effects().damage_factor());
        if(a->kind==Aquatic::Kind::Rabbit)hurt_rabbit_environment(*a,next,true,drops);
        else a->health=next;
    }
    auto boss=[&](auto& list){
        for (auto& m:list) {
            if (m->is_dying()||!nearby(m->get_position())) continue;
            glm::vec3 lo,hi;
            m->compute_hitbox(lo,hi);
            const int burn=Ember_Arrow::pulse(chunks,m->effects(),m->get_position(),hi.y-lo.y,rainy);
            const int n=std::max(burn,Environment_Damage::contact_box(chunks,lo,hi,m->effects()));
            if (!n) continue;
            if constexpr(std::is_same_v<std::remove_cvref_t<decltype(*m)>,Knight_Ai>)
                damage_knight_with_crown(*m,float(n),m->get_position(),drops);
            else if(m->kind()==Boss_Kind::Rift_Watch)damage_rift_watch(*m,float(n),m->get_position(),&drops,false);
            else if (m->take_damage(float(n),m->get_position())) set_celestial_reward(*m,false,false);
        }
    };
    boss(m_knights);boss(m_bosses);
}

std::optional<Celestial_Death::Solar_Light> Mobs_Update::nearest_solar_death_light(glm::vec3 eye) const {
    std::optional<Celestial_Death::Solar_Light> selected;
    float best = 0.f;
    for (const auto& boss : m_bosses) {
        const auto light = boss->solar_death_light();
        if (!light) continue;
        const auto delta = light->center - eye;
        const float distance_squared = glm::dot(delta, delta);
        if (distance_squared > 54.f * 54.f) continue;
        const float score = light->intensity / (1.f + .015f * distance_squared);
        if (score > best) { best = score; selected = light; }
    }
    return selected;
}

void Mobs_Update::damage_in_radius(const glm::vec3& center,float radius,float damage,Dropped_Item_Manager& drops,bool fire) {
    if (radius <= 0.0f || damage <= 0.0f) return;
    bool someone_hit = false;
    bool someone_killed = false;
    auto hit = [&](const glm::vec3& pos, auto& mob) {
        const float d = glm::distance(pos, center);
        if (d >= radius || mob->is_dying() || (fire&&mob->effects().has(Status_Effect::Fire_Resistance))) return;
        const float before = mob->get_health();
        const float amount=damage*(1.f-d/radius);
        if constexpr(std::is_same_v<std::remove_cvref_t<decltype(*mob)>,Hostile_Mob>)
            with_hostile_armor(*mob,drops,[&](Death_Admission admission){return mob->take_damage(amount,center,admission);});
        else if constexpr(std::is_same_v<std::remove_cvref_t<decltype(*mob)>,Knight_Ai>)
            damage_knight_with_crown(*mob,amount,center,drops);
        else if constexpr(std::is_same_v<std::remove_cvref_t<decltype(*mob)>,Boss>) {
            if(mob->kind()==Boss_Kind::Rift_Watch)damage_rift_watch(*mob,amount,center,&drops,false);
            else if (mob->take_damage(amount,center)) set_celestial_reward(*mob,false,false);
        } else mob->take_damage(amount,center);
        if (mob->get_health() < before) {
            someone_hit = true;
            someone_killed |= mob->is_dying();
        }
    };
    m_cold_families.visit([&](Cold_Family::Animal& a){
        const float d=glm::distance(a.get_position(),center);
        if(a.is_dying()||d>=radius||(fire&&a.effects().has(Status_Effect::Fire_Resistance)))return;
        const float before=a.get_health();
        a.take_damage(damage*(1.f-d/radius),center);
        someone_hit|=a.get_health()<before;someone_killed|=a.is_dying();
    });
    for (auto& m : m_aquatic) hit(m->get_position(),m);
    for (auto& m : m_pigs) hit(m->get_position(), m);
    for (auto& m : m_cows) hit(m->get_position(), m);
    for (auto& m : m_sheep) hit(m->get_position(), m);
    for (auto& m : m_chickens) hit(m->get_position(), m);
    for (auto& m : m_horses) hit(m->get_position(), m);
    for (auto& m : m_hostiles) if(!fire || !m->innate_fire_immunity()) hit(m->get_position(), m);
    for (auto& m : m_bosses) hit(m->get_position(), m);
    for (auto& m : m_knights) hit(m->get_position(), m);
    // One shared event, not N*N notifications when a blast hits a crowd.
    if (someone_hit) notify_peaceful_mobs(center, center, someone_killed);
}

// Propagates an audible alarm to all living peaceful mobs, regardless of species.
// More severe reaction for witnessing a kill. Inactive/dead bodies cannot panic.
unsigned Mobs_Update::startle_at_thunder(glm::vec3 center,Chunk_Manager& chunks){
    unsigned count=0;
    const auto startled=[&](auto& group,const auto* mounted){
        for(auto& animal:group){
            if(count>=8)return;
            if(animal->is_dying()||animal.get()==mounted)continue;
            const auto at=animal->get_position()+glm::vec3(0,.65f,0),d=at-center;
            if(glm::dot(d,d)>12.f*12.f)continue;
            const auto q=glm::ivec3(glm::floor(at));
            if(!Environment_Damage::resident_block(chunks,q.x,q.y,q.z)||
               (chunks.get_packed_light_world(q.x,q.y,q.z)>>4)!=15||
               !has_line_of_sight(chunks,at,center+glm::vec3(0,.18f,0))||
               !chunks.precipitation_open_column(q))continue;
            animal->on_nearby_threat(center,false);
            ++count;
        }
    };
    startled(m_pigs,m_ridden_pig);
    const Passive_Animal* none=nullptr;
    startled(m_cows,none);startled(m_sheep,none);startled(m_chickens,none);
    startled(m_horses,m_ridden_horse);
    return count;
}

void Mobs_Update::notify_peaceful_mobs(const glm::vec3& event_position,
                                      const glm::vec3& attacker, bool killed) {
    const float radius = killed ? 22.0f : 12.0f;
    const float r2 = radius * radius;
    const auto nearby = [&](const glm::vec3& at) {
        const glm::vec3 d = at - event_position;
        return glm::dot(d, d) <= r2;
    };
    for (auto& pig : m_pigs)
        if (!pig->is_dying() && nearby(pig->get_position())) pig->on_nearby_threat(attacker, killed);
    for (auto* group : {&m_cows, &m_sheep, &m_chickens})
        for (auto& animal : *group)
            if (!animal->is_dying() && nearby(animal->get_position())) animal->on_nearby_threat(attacker, killed);
    for (auto& horse : m_horses)
        if (!horse->is_dying() && nearby(horse->get_position())) horse->on_nearby_threat(attacker, killed);
}

// Local cohesion for naturally gregarious species. Deliberately not used for
// zombies, bosses or new solitary kinds. Neighbors are same-kind only; a herd
// shares a general area but does not try to occupy the same block.
void Mobs_Update::update_herds(float dt) {
    m_herd_update_timer -= dt;
    if (m_herd_update_timer > 0.0f) return;
    m_herd_update_timer = 0.6f;
    const auto guide = [this](auto& group) {
        m_herd_bins.clear(); m_herd_bins.reserve(group.size());
        for(size_t i=0;i<group.size();++i) if(!group[i]->is_dying()) {
            const auto p=group[i]->get_position(); m_herd_bins.add(p.x,p.z,i);
        }
        m_herd_bins.finish();
        for (size_t own=0;own<group.size();++own) {
            auto& mob=group[own];
            if (mob->is_dying() || mob->is_panicking() || mob->breeding().in_love()) continue;
            const glm::vec3 me = mob->get_position();
            glm::vec3 center(0.0f);
            int nearby = 0;
            float closest = 1e10f;
            glm::vec3 separation(0.f);
            int close_count=0;
            m_herd_bins.visit(me.x,me.z,10.f,[&](size_t i){
                const auto& other=group[i];
                if(mob.get()==other.get()) return false;
                const glm::vec3 delta=other->get_position()-me;
                const float d2=delta.x*delta.x+delta.z*delta.z;
                if(std::abs(delta.y)>3.f || d2>=100.f) return false;
                center+=other->get_position(); ++nearby; closest=std::min(closest,d2);
                if(d2<2.25f) {
                    if(d2>.0001f) {const float d=std::sqrt(d2);separation-=glm::vec3(delta.x,0.f,delta.z)*(1.5f-d)/d;}
                    else separation+=glm::vec3(own<i?-1.f:1.f,0.f,0.f);
                    ++close_count;
                }
                return nearby>=24; // bounded steering sample, not authoritative collision
            });
            if(close_count && glm::dot(separation,separation)>.04f) {
                mob->seek_towards(me+glm::normalize(separation)*2.5f);
                continue;
            }
            // Isolated animals keep their normal idle/wander schedule.
            if (nearby == 0 || closest < 3.5f * 3.5f) continue;
            center /= static_cast<float>(nearby);
            // A maximum of ~6 blocks offset towards the group's centroid,
            // retaining spread and preventing a crowded single-point destination.
            glm::vec3 to = center - me;
            to.y = 0.0f;
            if (glm::dot(to,to) < 2.5f * 2.5f) continue;
            const float dist = glm::length(to);
            const glm::vec3 point = me + to * (std::min(dist, 5.5f) / dist);
            mob->seek_towards(point);
        }
    };
    guide(m_pigs);
    guide(m_cows);
    guide(m_sheep); guide(m_chickens);
}

std::vector<Mobs_Update::Boss_Bar_Info> Mobs_Update::boss_bars(const glm::vec3& player_position) const {
    std::vector<Boss_Bar_Info> bars;
    constexpr float radius_squared = 120.0f * 120.0f;
    for (const auto& boss : m_bosses) {
        if (boss->is_dying()) continue;
        const glm::vec3 d = player_position - boss->get_position();
        const float d2 = glm::dot(d,d);
        if (d2 > radius_squared) continue;
        Boss_Bar_Info bar;
        bar.name = boss->kind()==Boss_Kind::Rift_Watch?tr("boss.rift_watch"):boss->name();
        bar.health = boss->get_health();
        bar.max_health = boss->get_max_health();
        bar.distance_squared = d2;
        if (boss->kind() == Boss_Kind::Moon_Princess && boss->active_parts() > 0)
            bar.state = "Shields: " + std::to_string(boss->active_parts()) + "/" + std::to_string(boss->max_active_parts());
        if (boss->kind() == Boss_Kind::Sun_Princess) {
            bar.state = boss->sun_night()?"Night flare":boss->sun_relic_enrage()?"Phase II | Enraged":boss->second_phase()?"Phase II":
                        "Hands: " + std::to_string(boss->active_parts()) + "/" + std::to_string(boss->max_active_parts());
            if (boss->sun_technique() != Boss_Choreography::Sun_Move::Idle)
                bar.state += " | " + std::string(boss->sun_technique_name());
        }
        bars.push_back(std::move(bar));
    }
    for (const auto& knight : m_knights) {
        if (knight->is_dying()) continue;
        const glm::vec3 d = player_position - knight->get_position();
        const float d2 = glm::dot(d,d);
        if (d2 > radius_squared) continue;
        Boss_Bar_Info bar;
        bar.name = knight->name();
        bar.health = knight->get_health();
        bar.max_health = Knight_Ai::MAX_HEALTH;
        bar.distance_squared = d2;
        bar.state = "Phase: " + std::to_string(knight->get_phase());
        if (knight->get_learned_pattern() != Knight_Player_Pattern::None &&
            knight->get_learning_confidence() >= .5f)
            bar.state += " | " + std::string(knight_pattern_name(knight->get_learned_pattern()));
        bars.push_back(std::move(bar));
    }
    std::sort(bars.begin(),bars.end(),[](const Boss_Bar_Info& a,const Boss_Bar_Info& b) {
        return a.distance_squared < b.distance_squared;
    });
    if (bars.size() > 3) bars.resize(3);
    return bars;
}

// A single bounded species scan per ambient interval, no allocation or world lookup.
void Mobs_Update::ambient_sound(Audio::WorldAudio& audio,glm::vec3 eye,unsigned selector) const {
    using S=Audio::Sound;
    float best=28.f*28.f;glm::vec3 position{};S sound=S::Count;
    auto consider=[&](glm::vec3 p,S kind,float weight=1.f){auto d=p-eye;float d2=glm::dot(d,d);if(d2<28.f*28.f&&d2*weight<best){best=d2*weight;position=p;sound=kind;}};
    auto scan=[&](const auto& list,S kind){const size_t n=list.size(),limit=std::min<size_t>(n,128);for(size_t i=0;i<limit;++i){auto& m=list[(size_t(selector)+i)%n];if(!m->is_dying())consider(m->get_position(),kind);}};
    switch(selector%9){
        case 0:scan(m_pigs,S::Pig);break;case 1:scan(m_cows,S::Cow);break;case 2:scan(m_sheep,S::Sheep);break;case 3:scan(m_horses,S::Horse);break;
        case 4:{size_t n=m_hostiles.size();for(size_t i=0;i<std::min<size_t>(n,64);++i){auto& m=m_hostiles[(size_t(selector)+i)%n];if(!m->is_dying())consider(m->get_position(),skeleton_archer(m->kind())?S::Skeleton:(m->kind()==Hostile_Kind::Spider||m->kind()==Hostile_Kind::MineSpinner)?S::Spider:m->kind()==Hostile_Kind::RiftScarab?S::RiftScarab:m->kind()==Hostile_Kind::Witch?S::Witch:m->kind()==Hostile_Kind::Slime?S::Slime:S::Hostile,unsigned(m->kind())==(selector/9)%Wild_Mob_Save::retired_guard_kind?.15f:1.f);}break;}
        case 5:scan(m_knights,S::Metal);break;
        case 6:{size_t n=m_aquatic.size();constexpr S cues[]={S::Fish,S::Jelly,S::Dolphin,S::Squid,S::Turtle,S::Axolotl,S::Cat,S::Dog,S::Rabbit,S::GiantJelly,S::SlimeJelly,S::Dog,S::Cat,S::Bird,S::Rabbit};static_assert(std::size(cues)==Aquatic::stats.size());for(size_t i=0;i<std::min<size_t>(n,64);++i){auto& m=m_aquatic[(size_t(selector)+i)%n];if(!m->is_dying())consider(m->position,cues[unsigned(m->kind)],unsigned(m->kind)==(selector/9)%Aquatic::stats.size()?.15f:1.f);}break;}
        case 8:scan(m_chickens,S::Chicken);break;
        case 7:{size_t n=m_bosses.size();constexpr S cues[]={S::Colossus,S::Stalker,S::Metal,S::Moon,S::Sun,S::Crystal};static_assert(std::size(cues)==unsigned(Boss_Kind::Count));for(size_t i=0;i<std::min<size_t>(n,64);++i){auto& m=m_bosses[(size_t(selector)+i)%n];if(!m->is_dying())consider(m->get_position(),cues[unsigned(m->kind())],unsigned(m->kind())==(selector/9)%std::size(cues)?.15f:1.f);}break;}
    }
    if(sound!=S::Count)audio.play(sound,position,.6f,1);
}

void Mobs_Update::minimap_positions(std::vector<Minimap::Marker>& out) const {
    auto append=[&](const auto& mobs,uint32_t color,const char* name,Minimap::Kind kind){for(const auto& m:mobs)if(!m->is_dying()&&!m->effects().has(Status_Effect::Invisibility)&&out.size()<4096)out.push_back({m->get_position(),color,name,kind});};
    using K=Minimap::Kind;
    for(const auto& a:m_aquatic)if(!a->is_dying()&&!a->effects().has(Status_Effect::Invisibility)&&out.size()<4096)out.push_back({a->position,0x54cfe0,
        a->kind==Aquatic::Kind::Sporeback?tr("mob.sporeback"):Aquatic::get(a->kind).name,K::Passive});
    append(m_pigs,0xffda45,"Pig",K::Passive);append(m_cows,0xffda45,"Cow",K::Passive);append(m_sheep,0xffda45,"Sheep",K::Passive);append(m_chickens,0xffda45,"Chicken",K::Passive);append(m_horses,0xffda45,"Horse",K::Passive);
    append(m_hostiles,0xff8b25,"Hostile",K::Hostile);append(m_bosses,0xf04cf0,"Boss",K::Boss);append(m_knights,0xf04cf0,"Knight",K::Boss);
}

namespace {
// Only published CPU chunks: never invoke procedural generation for a mob.
std::optional<Block_Types> aquatic_block(const Chunk_Manager& chunks,int x,int y,int z) {
    if(y<Config::world_min_y||y>Config::world_max_y)return {};
    auto c=chunks.get_chunk_coords_for_world(x,y,z);
    const auto* chunk=chunks.get_chunk(c.x,c.y,c.z);
    if(!chunk)return {};
    return chunk->get_block(x-c.x*Config::chunk_size,y-c.y*Config::chunk_height,z-c.z*Config::chunk_size);
}
Environmental_Death::Water_Space aquatic_water_space(const Chunk_Manager& chunks,glm::vec3 p,const Aquatic::Stats& s){
    return Aquatic::water_space(p,s,[&](int x,int y,int z){
        if(y<Config::world_min_y||y>Config::world_max_y)return std::optional<Block_Types>{Block_Types::Air};
        return aquatic_block(chunks,x,y,z);
    });
}
bool aquatic_fits(const Chunk_Manager& chunks,glm::vec3 p,const Aquatic::Stats& s) {
    using H=Aquatic::Habitat;
    if(!Aquatic::fits(p,s,[&](int x,int y,int z){
        auto b=aquatic_block(chunks,x,y,z);if(!b)return false;
        if(s.habitat==H::Water)return *b==Block_Types::Water;
        const auto& prop=get_block_props(*b);return !prop.is_solid && prop.state!=Block_State::Liquid;
    }))return false;
    if(s.habitat==H::Land){auto b=aquatic_block(chunks,int(std::floor(p.x)),int(std::floor(p.y-.05f)),int(std::floor(p.z)));return b&&get_block_props(*b).is_solid;}
    if(s.habitat==H::Air){ // reserve rider headroom even when empty
        const auto seat=p+glm::vec3(0,3.02f,0);
        auto lo=glm::ivec3(glm::floor(seat-glm::vec3(.31f,0,.31f))),hi=glm::ivec3(glm::floor(seat+glm::vec3(.31f,1.8f,.31f)));
        for(int y=lo.y;y<=hi.y;++y)for(int x=lo.x;x<=hi.x;++x)for(int z=lo.z;z<=hi.z;++z){auto b=aquatic_block(chunks,x,y,z);if(!b||*b!=Block_Types::Air)return false;}
        // Cargo is carried along the rear edge of the platform.
        for(int x=int(std::floor(p.x-1.5f));x<=int(std::floor(p.x+1.5f));++x)for(int z=int(std::floor(p.z-1.5f));z<=int(std::floor(p.z+1.5f));++z){auto b=aquatic_block(chunks,x,int(std::floor(p.y+3.6f)),z);if(!b||*b!=Block_Types::Air)return false;}
        return true;
    }
    return true;
}
using Fauna::marine;using Fauna::fauna_biome;
std::optional<Biome_Id> fauna_biome_at(const Chunk_Manager& chunks,glm::vec3 p){
    auto* g=chunks.world_generator();if(!g)return {};
    const int x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
    auto biome=g->try_biome_id(x,y,z);
    if(biome&&marine(*biome)){
        auto inland=g->try_inland_water(x,y,z);if(!inland)return {};
        if(*inland)return Biome_Id::Shallow_Water;
    }
    return biome;
}
std::optional<glm::vec3> aquatic_site(const Chunk_Manager& chunks,glm::vec3 around,Aquatic::Kind kind,std::mt19937& rng,float min_radius,float max_radius,bool natural=false) {
    using H=Aquatic::Habitat;
    std::uniform_real_distribution<float> angle(0,6.2831853f),radius(min_radius,max_radius);
    float a=angle(rng),r=radius(rng);
    int x=int(std::floor(around.x+r*std::cos(a))),z=int(std::floor(around.z+r*std::sin(a)));
    const auto& s=Aquatic::get(kind);
    const int start=std::clamp(int(std::floor(around.y))+24,Config::world_min_y+14,Config::world_max_y-6);
    for(int y=start;y>=std::max(Config::world_min_y+12,start-64);--y){
        auto b=aquatic_block(chunks,x,y,z),above=aquatic_block(chunks,x,y+1,z);
        if(!b||!above||*above!=Block_Types::Air)continue;
        glm::vec3 p{x+.5f,float(y+1),z+.5f};
        if(s.habitat==H::Water){
            if(*b!=Block_Types::Water)continue;
            bool enough=true;for(int d=1;d<s.depth;++d)if(aquatic_block(chunks,x,y-d,z)!=Block_Types::Water){enough=false;break;}
            if(!enough)continue;
            p.y=float(y-s.depth+1)+.12f;
        }else{if(!get_block_props(*b).is_solid)continue;if(s.habitat==H::Air)p.y+=3.f;else if(s.habitat==H::Bird)p.y+=1.f;}
        if(!aquatic_fits(chunks,p,s))continue;
        if(natural){auto biome=fauna_biome_at(chunks,s.habitat==H::Water?glm::vec3(p.x,float(y),p.z):glm::vec3(p.x,float(y+1),p.z));if(!biome||!fauna_biome(kind,*biome))return {};}
        return p;
    }
    return {};
}
}
std::size_t Mobs_Update::wild_fauna_count() const {
    return std::count_if(m_aquatic.begin(),m_aquatic.end(),[](const auto& a){return !a->owned&&!a->is_dying();});
}
bool Mobs_Update::add_aquatic(Aquatic::Kind kind,const glm::vec3& p,uint32_t school,bool persistent) {
    if(!persistent&&!Pets::can_add(false,wild_fauna_count()))return false;
    auto a=std::make_unique<Aquatic::Creature>(kind);
    if(!a->model.load(Aquatic::get(kind).model))return false;
    using H=Aquatic::Habitat;auto h=Aquatic::get(kind).habitat;
    a->model.set_movement_mode(h==H::Water?Mob::Movement_Mode::Swimming:(h==H::Air||h==H::Bird)?Mob::Movement_Mode::Flying:Mob::Movement_Mode::Ground);
    if(kind==Aquatic::Kind::SlimeJellyfish)a->chest_model.load("assets/mobs/carrier_chest.glb");
    a->owned=persistent;a->position=a->home=p;a->school=school;a->phase=std::uniform_real_distribution<float>(0,6.2831853f)(m_aquatic_rng);
    a->think=unsigned(m_aquatic_rng()%12);a->model.set_position(p);
    m_aquatic.push_back(std::move(a));return true;
}
int Mobs_Update::summon_aquatic(Aquatic::Kind kind,int count,const glm::vec3& around,Chunk_Manager& chunks) {
    int made=0;const uint32_t school=++m_aquatic_school;
    for(int i=0;i<std::clamp(count,0,50);++i)for(int attempt=0;attempt<4;++attempt){
        auto p=aquatic_site(chunks,around,kind,m_aquatic_rng,0,12);if(!p)continue;
        bool occupied=false;for(const auto& a:m_aquatic)if(!a->is_dying()&&glm::distance(a->position,*p)<Aquatic::get(kind).radius+Aquatic::get(a->kind).radius){occupied=true;break;}
        if(!occupied&&add_aquatic(kind,*p,school)){++made;break;}
    }
    return made;
}
void Mobs_Update::update_aquatic(float dt,const Mob_Player_View& player,Chunk_Manager& chunks,Mob_Result& result,Dropped_Item_Manager& drops) {
    using K=Aquatic::Kind;using H=Aquatic::Habitat;
    ++m_pet_tick;
    for(auto& a:m_aquatic)if(a->is_dying()){
        if(a.get()==m_ridden_slime){m_ridden_slime=nullptr;result.set_riding=true;result.riding=false;}
        // A failed batch leaves a dead, non-simulated carrier with its cargo intact.
        if(a->cargo) Carrier_Death::release(a->cargo,a->position,drops);
    }
    std::erase_if(m_aquatic,[&](const auto& a){
        if(a->is_dying())return !a->cargo;
        if(a->owned||a->pet.tamed||a.get()==m_ridden_slime)return false;
        const auto p=a->position;const auto d=p-player.position;
        if(glm::dot(d,d)>96.f*96.f||!aquatic_block(chunks,int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)))){
            m_sleeping_wild.add(wild_record(*a));return true;
        }
        return false;
    });
    if(m_reef_restock_ticks)--m_reef_restock_ticks;
    if(m_reef_pressure_ticks)--m_reef_pressure_ticks;
    // Reopening a save during the effect restores the remaining grace
    // without a second cooldown value in the world format.
    if(player.reef_pressure_active)
        m_reef_pressure_ticks=std::max(m_reef_pressure_ticks,Depth_Hum::saved_cooldown(player.reef_pressure_remaining));
    if(m_aquatic_spawn_ticks)--m_aquatic_spawn_ticks;
    else if(player.overworld&&!m_wild_restore_grace){
        m_aquatic_spawn_ticks=30; // at most one site search per 1.5 seconds
        auto kind=static_cast<K>(m_aquatic_kind_cursor++%Aquatic::stats.size());const auto& s=Aquatic::get(kind);
        const int remaining = remaining_wild_spawn_slots();
        int n=0;for(const auto& a:m_aquatic)n+=!a->owned&&!a->is_dying()&&a->kind==kind;
        bool restocked=false;
        const auto cell=glm::ivec3(glm::floor(player.position));
        const auto* gen=chunks.world_generator();
        const auto habitat=gen?gen->ocean_jelly_origin(cell.x,cell.y,cell.z):std::nullopt;
        if(habitat){
            using namespace Ocean_Jellies;
            // Reassociate restored wild records with the two habitat posts.
            for(auto& a:m_aquatic)if(a->kind==K::GiantJellyfish&&!a->is_dying()&&!a->owned&&!a->reef_post)
                a->reef_post=post_near(*habitat,a->position);
            if(!m_reef_restock_ticks&&remaining>0&&Pets::can_add(false,wild_fauna_count())){
                const auto& guard=Aquatic::get(K::GiantJellyfish);
                int count=0;for(const auto& a:m_aquatic)count+=a->kind==K::GiantJellyfish&&!a->is_dying();
                for(auto offset:posts){
                    if(count>=guard.cap)break;
                    const auto post=*habitat+offset;
                    const auto spot=center(post);
                    const auto delta=spot-player.position;
                    const auto dist=glm::dot(delta,delta);
                    if(dist<9.f*9.f||dist>42.f*42.f||!aquatic_fits(chunks,spot,guard))continue;
                    bool occupied=false;
                    for(const auto& a:m_aquatic)if(!a->is_dying()){
                        occupied|=(a->reef_post&&*a->reef_post==post)||
                            glm::distance(a->position,spot)<guard.radius+Aquatic::get(a->kind).radius;
                    }
                    if(occupied||!add_aquatic(K::GiantJellyfish,spot,++m_aquatic_school))continue;
                    m_aquatic.back()->reef_post=post;
                    restocked=true;break;
                }
            }
        }
        if(!restocked&&remaining>0&&n<s.cap&&Pets::can_add(false,wild_fauna_count())){auto p=aquatic_site(chunks,player.position,kind,m_aquatic_rng,9,42,true);
            if(p){auto biome=fauna_biome_at(chunks,*p);int local=0,same=0;for(const auto& a:m_aquatic){if(a->owned||a->is_dying())continue;auto d=a->position-*p;if(d.x*d.x+d.z*d.z<24.f*24.f&&Aquatic::get(a->kind).habitat==s.habitat){++local;same+=a->kind==kind;}}
                const int budget=Fauna::local_budget(s.habitat,biome&&marine(*biome));
                const int allowed=std::min(remaining,Fauna::allowance(s,n,local,same,budget,kind==K::Fish));
                const auto school=++m_aquatic_school;int made=0;
                for(int i=0;i<s.school*2&&made<allowed;++i){auto q=*p+glm::vec3(i?std::uniform_real_distribution<float>(-2,2)(m_aquatic_rng):0,0,i?std::uniform_real_distribution<float>(-2,2)(m_aquatic_rng):0);
                    if(!aquatic_fits(chunks,q,s))continue;
                    auto qb=fauna_biome_at(chunks,q);if(!qb||!fauna_biome(kind,*qb))continue;
                    bool overlap=false;for(const auto& a:m_aquatic)if(!a->is_dying()&&glm::distance(a->position,q)<s.radius+Aquatic::get(a->kind).radius){overlap=true;break;}
                    if(!overlap&&add_aquatic(kind,q,school))++made;
                }
            }
        }
    }
    auto& positions=m_fauna_positions;positions.resize(m_aquatic.size());
    m_fauna_bins.clear();m_fauna_bins.reserve(m_aquatic.size());
    for(size_t i=0;i<m_aquatic.size();++i){positions[i]=m_aquatic[i]->position;const auto p=positions[i];const auto d=p-player.position;if(!m_aquatic[i]->is_dying()&&glm::dot(d,d)<=96.f*96.f)m_fauna_bins.add(p.x,p.z,i);}
    m_fauna_bins.finish();
    // Round-robin catch-up candidates: bounded resident-space probes even with thousands of pets.
    const auto n_fauna=m_aquatic.size();const auto catch_start=n_fauna?m_pet_catch_cursor%n_fauna:0;
    const auto catch_count=std::min<std::size_t>(n_fauna,8);m_pet_catch_cursor=n_fauna?(catch_start+catch_count)%n_fauna:0;
    for(size_t i=0;i<m_aquatic.size();++i){
        auto& a=*m_aquatic[i];if(a.is_dying())continue;auto s=Aquatic::get(a.kind);bool ridden=&a==m_ridden_slime;
        auto pd=a.position-player.position;
        if(a.pet.tamed&&!a.pet.sitting&&player.alive&&glm::dot(pd,pd)>18.f*18.f){
            // Bounded catch-up in resident space; stagger checks and never load chunks for pets.
            if(n_fauna&&(i+n_fauna-catch_start)%n_fauna<catch_count){auto ss=s;if(a.pet.baby){ss.radius*=.6f;ss.height*=.6f;}
                for(auto off:{glm::vec3(2,0,0),{-2,0,0},{0,0,2},{0,0,-2},{2,1,0},{-2,1,0}}){auto p=player.position+off;p.y=std::floor(p.y+.1f)+(s.habitat==H::Bird?1.f:0.f);if(!aquatic_fits(chunks,p,ss))continue;
                    bool occupied=false;
                    // Плотный пространственный индекс исключает квадратичную проверку всех питомцев.
                    m_fauna_bins.visit(p.x,p.z,4.f,[&](std::size_t j){
                        const auto& other=m_aquatic[j];if(other.get()==&a||other->is_dying())return false;
                        const auto& os=Aquatic::get(other->kind);
                        return occupied=Aquatic::overlap(p,ss.radius,ss.height,other->position,os.radius,os.height);
                    });
                    if(!occupied){a.position=a.home=p;a.velocity=a.desired=glm::vec3(0);a.model.set_position(p);a.think=0;break;}
                }
            }
        }
        pd=a.position-player.position;if(!ridden&&glm::dot(pd,pd)>72.f*72.f)continue;
        // A persistent carrier in an unloaded area sleeps, rather than dying or requesting chunks.
        if(!aquatic_block(chunks,int(std::floor(a.position.x)),int(std::floor(a.position.y)),int(std::floor(a.position.z))))continue;
        const int regen=a.status.update(dt);a.health=std::min(s.hp,a.health+float(regen));
        if(const int poison=a.status.take_poison_ticks();poison>0&&a.health>1.f)a.health=std::max(1.f,a.health-float(poison));
        const bool was_baby=a.pet.baby!=0;
        a.pet.tick();
        if(was_baby&&!a.pet.baby&&!aquatic_fits(chunks,a.position,s))a.pet.baby=1;
        if(a.pet.baby){s.radius*=.6f;s.height*=.6f;s.speed*=.8f;}
        a.model.set_scale(a.pet.baby?.6f:1.f);
        if(s.habitat==H::Land){
            const float next=std::max(0.f,a.health-Environment_Damage::drowning(chunks,a.breath,a.position,s.height,dt,a.effects()));
            if(next<a.health){
                if(a.kind==K::Rabbit)hurt_rabbit_environment(a,next,false,drops);
                else a.health=next;
            }
            if(a.is_dying())continue;
        }
        a.hurt=std::max(0.f,a.hurt-dt);a.panic=std::max(0.f,a.panic-dt);if(a.sting)--a.sting;
        a.phase+=dt*(Aquatic::stings(a.kind)?2.f:3.f);
        if(!aquatic_fits(chunks,a.position,s)){
            bool rescued=false;for(glm::vec3 off:{glm::vec3(0,-1,0),{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0}})if(aquatic_fits(chunks,a.position+off,s)){a.position+=off;rescued=true;break;}
            if(!rescued){
                if(s.habitat==H::Water){
                    auto space=aquatic_water_space(chunks,a.position,s);
                    // A possible escape into an unpublished chunk is not evidence of dryness.
                    if(space==Environmental_Death::Water_Space::Dry)
                        for(glm::vec3 off:{glm::vec3(0,-1,0),{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0}})
                            if(aquatic_water_space(chunks,a.position+off,s)==Environmental_Death::Water_Space::Unknown){space=Environmental_Death::Water_Space::Unknown;break;}
                    if(Environmental_Death::dry_tick(a.dry,dt,space))a.kill();
                }
                continue;
            }
        }
        a.dry=0;
        if(ridden){a.desired=m_ride_input.wish_dir*5.f+glm::vec3(0,m_ride_input.vertical*3.f,0);a.home=a.position;}
        else if(a.think)--a.think;
        else{a.think=4;
            if(a.pet.tamed){
                auto delta=player.position-a.position;
                if(s.habitat==H::Bird)delta.y+=player.eye_height*.75f;
                else delta.y=0;
                const float distance=glm::length(delta);
                a.desired=glm::vec3(0);
                if(!a.pet.sitting&&player.alive){
                    if(distance>(s.habitat==H::Bird?1.45f:2.5f))a.desired=delta/std::max(distance,.01f)*s.speed*(distance>8.f?1.5f:1.f);
                    if((a.kind==K::Dog||a.kind==K::Wolf)&&!a.pet.baby&&player.survival&&distance<12.f){
                        Hostile_Mob* target=nullptr;float best=8.f*8.f;
                        // Поиск врага в соседних ячейках вместо перебора всех существ мира.
                        m_hostile_bins.visit(a.position.x,a.position.z,9.f,[&](std::size_t j){
                            auto& enemy=m_hostiles[j];if(enemy->is_dying()||(enemy->kind()==Hostile_Kind::Spider&&!player.night))return false;
                            const auto to=enemy->get_position()-a.position,owner=enemy->get_position()-player.position;
                            const float d2=glm::dot(to,to),reach=Effect_Perception::range(8.f,enemy->effects().visibility_factor());
                            if(d2<reach*reach&&d2<best&&glm::dot(owner,owner)<25.f){best=d2;target=enemy.get();}
                            return false;
                        });
                        if(target&&has_line_of_sight(chunks,a.position+glm::vec3(0,s.height*.7f,0),target->get_eye())){
                            auto d=target->get_position()-a.position;d.y=0;float length=glm::length(d);
                            if(best<1.8f*1.8f&&!a.pet.bite){
                                a.pet.bite=Pets::bite_ticks;
                                std::function<void()> publish;
                                auto admit=[&]{
                                    if(!target->has_recoverable_armor()&&!skeleton_archer(target->kind()))return true;
                                    try {
                                        std::vector<Item_Stack> loot;
                                        append_hostile_armor(*target,loot);
                                        if(skeleton_archer(target->kind()))loot.push_back({Block_Types::Bone,1});
                                        return drops.prepare_mob_rewards(target->get_position(),loot,0,publish);
                                    } catch(const std::bad_alloc&) {return false;}
                                };
                                if(target->take_damage(4.f,a.position,Death_Admission::from(admit))&&publish)publish();
                                result.sound(Audio::Sound::Dog,a.position,.85f,3);
                            }
                            else if(length>1.2f)a.desired=d/length*s.speed*1.4f;
                        }
                    }
                }
            }else if(a.panic<=0){
            const float t=a.phase*.13f;glm::vec3 v{std::sin(t),.22f*std::sin(a.phase*.6f),std::cos(t)};
            const auto home=a.reef_post?Ocean_Jellies::center(*a.reef_post):a.home;
            auto delta=home-a.position;
            if(glm::length(delta)>(a.reef_post?2.0f:10.f))v+=delta*(a.reef_post?1.25f:.18f);
            a.grazing=false;
            if(a.kind==K::Sporeback && std::sin(a.phase*.28f)>.12f){
                auto p=Sporeback_Forage::target(a.position,a.home,[&](glm::ivec3 p){
                    return aquatic_block(chunks,p.x,p.y,p.z);
                });
                if(p){
                    v=*p-a.position;v.y=0.f;
                    a.grazing=glm::dot(v,v)<1.05f*1.05f;
                    if(a.grazing)v=glm::vec3(0.f);
                }
            }
            if(a.kind==K::Fish||a.kind==K::Dolphin||a.kind==K::Dog||a.kind==K::Wolf||a.kind==K::Rabbit||a.kind==K::Axolotl){
                glm::vec3 center(0),separation(0);int count=0;m_fauna_bins.visit(positions[i].x,positions[i].z,8.f,[&](size_t j){if(j!=i&&m_aquatic[j]->school==a.school){auto d=positions[j]-positions[i];float l=glm::dot(d,d);if(l<64){center+=d;++count;}if(l>.001f&&l<2.25f)separation-=d/std::max(l,.1f);}return false;});if(count)v+=center*(.18f/float(count))+separation*.6f;
                auto d=player.position-a.position;float l=glm::length(d);if(l>.1f&&l<5.f&&(a.kind==K::Fish||a.kind==K::Rabbit||a.kind==K::Axolotl||(a.kind==K::Ocelot&&!a.trusted)))v-=d/l*1.6f;
                if(l>2.f&&l<9.f&&(a.kind==K::Dog||a.kind==K::Wolf||(a.kind==K::Dolphin&&aquatic_fits(chunks,player.position,Aquatic::get(K::Fish)))))v+=d/l*.9f;
            }
            // Осторожные мирные виды отступают от ближайших врагов даже без прямого удара.
            if((a.kind==K::Rabbit||a.kind==K::Cat||(a.kind==K::Ocelot&&!a.trusted))&&!a.pet.tamed){
                glm::vec3 closest(0);float dmin=49.f;
                m_hostile_bins.visit(a.position.x,a.position.z,7.f,[&](std::size_t j){
                    const auto& foe=*m_hostiles[j];if(foe.is_dying())return false;
                    auto d=foe.get_position()-a.position;d.y=0;float dd=glm::dot(d,d);
                    if(dd<dmin){dmin=dd;closest=d;}return false;
                });
                if(dmin<49.f&&dmin>.01f)v-=closest/std::sqrt(dmin)*2.2f;
            }
            if(a.pet.love){float best=64.f;glm::vec3 mate(0);m_fauna_bins.visit(positions[i].x,positions[i].z,8.f,[&](size_t j){if(j==i)return false;const auto& b=*m_aquatic[j];if(b.kind!=a.kind||b.is_dying()||!Pets::may_pair(a.pet,b.pet))return false;auto d=positions[j]-positions[i];float d2=glm::dot(d,d);if(d2<best){best=d2;mate=d;}return false;});if(best<64.f&&best>1.f)v=mate;}
            if(Aquatic::stings(a.kind))v.y=.55f*std::sin(a.phase);if(a.kind==K::Turtle)v.y=-.12f;if(a.kind==K::Squid)v.y=.48f*std::sin(a.phase*.7f);
            if(s.habitat==H::Air||s.habitat==H::Bird)v.y=std::clamp((a.home.y-a.position.y)*.6f+.25f*std::sin(a.phase),-.8f,.8f);
            if(s.habitat==H::Land)v.y=0;
            // Оцелоты избегают незнакомого игрока и сохраняют собственную территорию.
            if(a.kind==K::Ocelot&&!a.trusted){auto away=a.position-player.position;away.y=0.f;
                const float d2=glm::dot(away,away);
                if(d2>0.01f&&d2<64.f)v+=away/std::sqrt(d2)*2.8f;
            }
            float len=glm::length(v);a.desired=len>.001f?v/len*s.speed:glm::vec3(0);
        }}
        bool perched=false;
        if(a.pet.tamed&&a.pet.sitting){
            a.desired=a.velocity=glm::vec3(0);
            if(s.habitat==H::Bird){
                // Посадка только на загруженную опору. Не падаем в воду и не проваливаемся сквозь потолок чанка.
                perched=Bird_Perch::descend(a.position,dt,[&](glm::ivec3 p){
                    auto block=aquatic_block(chunks,p.x,p.y,p.z);
                    if(!block)return Bird_Perch::Cell::Unknown;
                    return get_block_props(*block).is_solid?Bird_Perch::Cell::Solid:Bird_Perch::Cell::Open;
                },[&](glm::vec3 p){return aquatic_fits(chunks,p,s);});
            }
        }
        if(s.habitat==H::Land)a.desired.y=0;
        a.velocity=glm::mix(a.velocity,a.desired*a.status.speed_factor(),std::min(1.f,dt*4.f));auto step=a.velocity*dt;
        if(aquatic_fits(chunks,a.position+step,s))a.position+=step;
        else if(s.habitat==H::Land && aquatic_fits(chunks,a.position+step+glm::vec3(0,1,0),s))a.position+=step+glm::vec3(0,1,0);
        else if(s.habitat==H::Land && aquatic_fits(chunks,a.position+step-glm::vec3(0,1,0),s))a.position+=step-glm::vec3(0,1,0);
        else if(a.pet.tamed&&!a.pet.sitting&&glm::dot(step,step)>.00001f){
            const glm::vec3 side(-step.z,0,step.x);bool moved=false;
            for(auto off:{step+side,step-side,side,-side})if(aquatic_fits(chunks,a.position+off,s)){a.position+=off;moved=true;break;}
            if(!moved)a.velocity=glm::vec3(0);
        }else for(int axis=0;axis<3;++axis){glm::vec3 off(0);off[axis]=step[axis];if(aquatic_fits(chunks,a.position+off,s))a.position+=off;else{a.velocity[axis]=0;a.desired[axis]*=-1.f;}}
        if(glm::length(glm::vec2(a.velocity.x,a.velocity.z))>.05f){a.yaw=glm::degrees(std::atan2(a.velocity.x,a.velocity.z));a.model.set_yaw_degrees(a.yaw);}
        a.model.set_position(a.position);a.model.set_hurt_flash(a.hurt/.4f);
        a.model.set_roll_degrees(s.habitat!=H::Water?0.f:std::sin(a.phase)*4.f);
        if(s.habitat==H::Bird)a.model.play_animation(perched?"Sit":"Fly",true);
        // Скелетные клипы включаются только при наличии в исходной GLB-модели.
        if(s.habitat==H::Land){
            const float speed=glm::length(glm::vec2(a.velocity.x,a.velocity.z));
            const char* clip=(a.kind==K::Sporeback&&a.grazing&&a.panic<=0.f&&speed<.15f&&a.model.has_animation("Graze"))?"Graze":
                             (a.pet.tamed&&a.pet.sitting)?"Sit":
                             (a.pet.bite>Pets::bite_ticks-5)?"Attack":
                             speed>2.2f?"Run":speed>.12f?"Walk":"Idle";
            if(a.model.has_animation(clip))a.model.play_animation(clip,true);
            else if(a.model.has_animation("Idle"))a.model.play_animation("Idle",true);
        }
        a.model.update(dt);
        if(ridden){m_last_seat_position=a.seat();result.set_player_position=true;result.player_position=m_last_seat_position;}
        if(a.reef_post){
            if(Depth_Hum::may_pulse(a.kind==K::GiantJellyfish&&!a.owned,
                                    player.alive&&player.overworld&&player.survival,player.reef_pressure_active,
                                    m_reef_pressure_ticks)){
                const auto bell=a.position+glm::vec3(0,s.height*.5f,0);
                const auto eye=player.position+glm::vec3(0,player.eye_height,0);
                const auto home=Ocean_Jellies::center(*a.reef_post);
                const auto leash=a.position-home;
                if(glm::dot(leash,leash)<=Ocean_Jellies::territory*Ocean_Jellies::territory&&
                   Depth_Hum::in_reach(bell,eye)&&
                   Liquid_Physics::eye_below_mining_waterline(chunks,eye)&&
                   Liquid_Physics::point_in_water(chunks,bell)&&has_line_of_sight(chunks,bell,eye)){
                    result.reef_pressure=bell;
                    m_reef_pressure_ticks=Depth_Hum::interval_ticks;
                }
            }
            if(a.reef_charge&&--a.reef_charge==0u){
                a.sting=Ocean_Jellies::cooldown_ticks;
                if(player.alive&&player.survival){
                    const auto target=player.position+glm::vec3(0,player.body_height*.55f,0);
                    const auto bell=a.position+glm::vec3(0,s.height*.5f,0);
                    const auto q=glm::ivec3(glm::floor(target));
                    const auto water=aquatic_block(chunks,q.x,q.y,q.z);
                    if(glm::distance(bell,target)<=Ocean_Jellies::reach&&water&&*water==Block_Types::Water&&
                       has_line_of_sight(chunks,bell,target))
                        result.jellyfish_hits.push_back(Ocean_Jellies::damage(player.iron_armor_pieces));
                }
            }
            if(!a.reef_charge&&!a.sting&&player.alive&&player.survival){
                const auto target=player.position+glm::vec3(0,player.body_height*.55f,0);
                const auto bell=a.position+glm::vec3(0,s.height*.5f,0);
                const auto q=glm::ivec3(glm::floor(target));
                const auto water=aquatic_block(chunks,q.x,q.y,q.z);
                if(glm::distance(bell,target)<=Ocean_Jellies::reach&&water&&*water==Block_Types::Water&&
                   has_line_of_sight(chunks,bell,target)){
                    a.reef_charge=Ocean_Jellies::charge_ticks;
                    result.sound(Audio::Sound::Jelly,bell,.9f,3);
                }
            }
            if(a.reef_charge)a.model.set_scale(1.f+.10f*(1.f-float(a.reef_charge)/Ocean_Jellies::charge_ticks));
        }else if(Aquatic::stings(a.kind)&&player.alive&&player.survival&&!a.sting&&Aquatic::overlap(a.position,s.radius,s.height,player.position,Config::player_width*.5f,player.body_height)){
            a.sting=Aquatic::sting_cooldown_ticks;result.jellyfish_hits.push_back(Aquatic::sting_damage(player.iron_armor_pieces)+(a.kind==K::GiantJellyfish?2:0));}
    }
    // At most one birth per tick. Only fed adults participate; no allocations until a valid birth.
    {
        const auto wild=wild_fauna_count();
        bool born=false;
        for(size_t i=0;i<m_aquatic.size()&&!born;++i){auto& a=*m_aquatic[i];
            if(a.is_dying()||!a.pet.love||glm::distance(a.position,player.position)>32.f||!Pets::can_add(a.pet.tamed,wild))continue;
            m_fauna_bins.visit(a.position.x,a.position.z,6.f,[&](size_t j){if(j<=i)return false;auto& b=*m_aquatic[j];
                if(b.is_dying()||a.kind!=b.kind||!Pets::may_pair(a.pet,b.pet)||glm::distance(a.position,b.position)>4.f)return false;
                auto baby_stats=Aquatic::get(a.kind);baby_stats.radius*=.6f;baby_stats.height*=.6f;
                for(auto off:{glm::vec3(1.6f,0,0),{-1.6f,0,0},{0,0,1.6f},{0,0,-1.6f}}){
                    const auto p=a.position+off;if(!aquatic_fits(chunks,p,baby_stats))continue;
                    bool occupied=false;
                    m_fauna_bins.visit(p.x,p.z,4.f,[&](std::size_t k){
                        const auto& other=m_aquatic[k];const auto& os=Aquatic::get(other->kind);
                        return occupied=!other->is_dying()&&Aquatic::overlap(p,baby_stats.radius,baby_stats.height,other->position,os.radius,os.height);
                    });
                    if(occupied||!add_aquatic(a.kind,p,a.school,a.pet.tamed))continue;
                    auto& child=*m_aquatic.back();child.pet.baby=Pets::grow_ticks;child.pet.tamed=a.pet.tamed;child.owned=child.pet.tamed;child.model.set_scale(.6f);
                    a.pet.bred();b.pet.bred();result.sound(Audio::Sound::Bird,p,.65f,2);born=true;break;
                }
                return born;
            });
        }
    }
}
void Mobs_Update::save_carriers(std::ostream& out) const {
    out<<Carrier_Save::magic<<'\n';
    for(const auto& a:m_aquatic)if(a->kind==Aquatic::Kind::SlimeJellyfish&&a->owned&&(!a->is_dying()||a->cargo))
        Carrier_Save::write(out,a->position,a->is_dying()?0.f:a->health,a->cargo.get(),a->is_dying()?std::string{}:a->effects().serialize(),a->is_dying()?std::string{}:a->custom_name);
}
void Mobs_Update::load_carriers(std::istream& in){
    std::string magic;if(!(in>>magic)||(magic!=Carrier_Save::magic&&magic!=Carrier_Save::legacy_magic))return;
    while(in){
        Carrier_Save::Record record;
        if(!Carrier_Save::read(in,record,Block_Registry::get_instance().get_registered_block_count(),magic==Carrier_Save::magic))break;
        if(record.health==0.f){
            // Pending cargo does not require a render model and cannot revive.
            auto a=std::make_unique<Aquatic::Creature>(Aquatic::Kind::SlimeJellyfish);
            a->owned=true;a->health=0.f;a->position=a->home=record.position;
            a->cargo=std::make_shared<Block_Entity>(std::move(record.cargo));
            m_aquatic.push_back(std::move(a));
            continue;
        }
        if(add_aquatic(Aquatic::Kind::SlimeJellyfish,record.position,++m_aquatic_school,true)){
            auto& a=*m_aquatic.back();a.owned=true;a.health=record.health;a.custom_name=std::move(record.custom_name);if(!record.effects.empty())a.effects().deserialize(record.effects);a.cargo=std::make_shared<Block_Entity>(std::move(record.cargo));
        }
    }
}

Mobs_Update::Portal_Companions Mobs_Update::take_portal_companions(const glm::vec3& departure, float radius) {
    Portal_Companions companions;
    const float radius_squared = radius * radius;
    auto near = [&](const glm::vec3& p) { const auto d=p-departure; return glm::dot(d,d)<=radius_squared; };
    // No allocations or serialization once extraction starts. The same objects
    // (including models, equipment and effects) travel across the dimension.
    const auto animal_selected = [&](const auto& a) noexcept {
        return !a->is_dying() && a->pet.tamed && !a->pet.sitting && Aquatic::tamable(a->kind) && near(a->position);
    };
    const auto horse_selected = [&](const auto& h) noexcept {
        return !h->is_dying() && h->is_tamed() && near(h->get_position()) && h.get()!=m_ridden_horse;
    };
    Portal_Transfer::prepare(companions.animals,m_aquatic,animal_selected);
    Portal_Transfer::prepare(companions.horses,m_horses,horse_selected);
    Portal_Transfer::extract_prepared(companions.animals,m_aquatic,animal_selected,[&](auto* a) noexcept {
        if(m_target_aquatic==a){m_target_aquatic=nullptr;m_target_kind=Target_Kind::None;}
    });
    Portal_Transfer::extract_prepared(companions.horses,m_horses,horse_selected,[&](auto* h) noexcept {
        if(m_target_horse==h){m_target_horse=nullptr;m_target_kind=Target_Kind::None;}
    });
    return companions;
}

void Mobs_Update::restore_portal_companions(Portal_Companions& companions) noexcept {
    Portal_Transfer::append_prepared(m_aquatic,companions.animals);
    Portal_Transfer::append_prepared(m_horses,companions.horses);
}

bool Mobs_Update::place_portal_companions(Portal_Companions& companions, const glm::vec3& landing, Chunk_Manager& chunks) {
    if(companions.empty())return true;
    // Reserve BOTH destination lists before moving either kind. A failed reserve
    // leaves ownership in the batch and a subsequent call may retry.
    std::vector<glm::vec3> positions;
    try {
        Portal_Transfer::reserve_arrival(m_aquatic,companions.animals);
        Portal_Transfer::reserve_arrival(m_horses,companions.horses);
        positions.reserve(companions.animals.size()+companions.horses.size());
        std::size_t slot=0;
        auto position_for=[&](const Aquatic::Stats& st){
            constexpr glm::vec3 offsets[]={{2,0,0},{-2,0,0},{0,0,2},{0,0,-2},{2,0,2},{-2,0,2},{2,0,-2},{-2,0,-2}};
            const std::size_t start=slot++;
            for(std::size_t i=0;i<8;++i){auto base=landing+offsets[(start+i)%8];
                for(float dy:{0.f,1.f,-1.f,2.f}){auto p=base+glm::vec3(0,dy,0);if(aquatic_fits(chunks,p,st))return p;}
            }
            return landing+offsets[start%8];
        };
        for(const auto& a:companions.animals){
            auto st=Aquatic::get(a->kind);if(a->pet.baby){st.radius*=.6f;st.height*=.6f;}
            positions.push_back(position_for(st));
        }
        for(const auto& h:companions.horses){
            (void)h;
            positions.push_back(position_for(Aquatic::Stats{"Horse", "", 1.f,.72f,1.7f,0.f,0,0,0,Aquatic::Habitat::Land}));
        }
    } catch(const std::bad_alloc&) {return false;}
    std::size_t i=0;
    for(auto& a:companions.animals){
        a->position=a->home=positions[i++];a->velocity=a->desired=glm::vec3(0);
        a->school=++m_aquatic_school;a->think=0;a->model.set_position(a->position);
    }
    for(auto& h:companions.horses)h->relocate_for_portal(positions[i++]);
    restore_portal_companions(companions);
    return true;
}

void Mobs_Update::save_pets(std::ostream& out) const {
    out<<Pet_Save::magic<<'\n';
    for(const auto& a:m_aquatic)if(a->pet.tamed&&!a->is_dying()&&Aquatic::tamable(a->kind))Pet_Save::write(out,{a->kind,a->position,a->health,a->pet,a->effects().serialize(),a->custom_name});
    for(const auto& h:m_horses)if(h->is_tamed()&&(!h->is_dying()||h->barding()!=Block_Types::Air||h->pack_cargo())){
        Horse_Save::Record saved{h->get_position(),h->get_health(),h->get_yaw_degrees(),h->breeding(),
            h->get_last_food(),h->get_parent_food_a(),h->get_parent_food_b(),h->effects().serialize(),
            h->custom_name,h->barding(),h->is_dying(),h->is_pack_donkey(),{},h->is_mule()};
        if(h->pack_cargo())saved.cargo=h->pack_cargo()->slots;
        Horse_Save::write(out,saved);
    }
}
bool Mobs_Update::load_pets(std::istream& in){
    const auto old_animals=m_aquatic.size(), old_horses=m_horses.size();
    const auto old_school=m_aquatic_school;
    const auto old_rng=m_aquatic_rng;
    bool ok=true;
    try {
        ok=Owned_Animal_Save::read_all(in,[&](const Pet_Save::Record& r){
            if(!ok)return;
            if(add_aquatic(r.kind,r.position,++m_aquatic_school,true)){auto& a=*m_aquatic.back();a.pet=r.state;a.owned=true;a.health=r.health;a.custom_name=r.custom_name;if(!r.effects.empty())a.effects().deserialize(r.effects);a.model.set_scale(a.pet.baby?.6f:1.f);}
            else ok=false;
        },[&](const Horse_Save::Record& h){
            if(!ok)return;
            auto horse=std::make_unique<Horse>(std::string("Tamed ")+Equine::name(h.kind()),h.position,h.kind());
            if(!horse->load_equine_model()){ok=false;return;}
            horse->restore_tamed(h.hp,h.yaw,h.breeding,h.last,h.a,h.b);
            horse->custom_name=h.custom_name;
            if(!h.effects.empty())horse->effects().deserialize(h.effects);
            if(h.armor!=Block_Types::Air&&!horse->equip_barding(h.armor)){ok=false;return;}
            if(!h.cargo.empty()&&!horse->restore_pack(h.cargo)){ok=false;return;}
            if(h.pending_death)horse->kill();
            m_horses.push_back(std::move(horse));
        }) && ok;
    } catch (...) {ok=false;}
    if(!ok){
        m_aquatic.resize(old_animals);m_horses.resize(old_horses);
        m_aquatic_school=old_school;m_aquatic_rng=old_rng;
    }
    return ok;
}

bool Mobs_Update::prepare_pets(std::istream* input,Prepared_Pets& result) noexcept {
    const auto old_rng=m_aquatic_rng;
    const auto old_school=m_aquatic_school;
    m_aquatic_school=0;
    const bool ok=Portal_Transfer::stage_lists(m_aquatic,m_horses,result.pets.animals,result.pets.horses,
        [&]{return !input||load_pets(*input);});
    if(ok){result.rng=m_aquatic_rng;result.school=m_aquatic_school;}
    m_aquatic_rng=old_rng;m_aquatic_school=old_school;
    return ok;
}

void Mobs_Update::install_prepared_pets(Prepared_Pets&& prepared) noexcept {
    // Even a staged replacement can never inherit borrowed links.
    release_caravan_from(0);
    m_aquatic.swap(prepared.pets.animals);m_horses.swap(prepared.pets.horses);
    m_aquatic_rng=prepared.rng;m_aquatic_school=prepared.school;
}

void Mobs_Update::save_bosses(std::ostream& out) const {
    out<<Boss_State_Save::magic<<'\n';
    for (const auto& boss:m_bosses) {
        const auto state=boss->persistent_state();
        // Обычные поверженные боссы без отложенного финала уже отдали лут.
        if (boss->is_dying()&&!state.death) continue;
        if (!Boss_State_Save::valid(state)) {
            out.setstate(std::ios::failbit);
            return;
        }
        Boss_State_Save::write(out,state);
    }
    for (const auto& knight:m_knights) if (!knight->is_dying()) {
        const auto state=knight->persistent_state();
        if (!Boss_State_Save::valid(state)) {
            out.setstate(std::ios::failbit);
            return;
        }
        Boss_State_Save::write(out,state);
    }
}

bool Mobs_Update::prepare_bosses(std::istream* input,Prepared_Bosses& result) noexcept {
    try {
        Prepared_Bosses staged;
        if (input) {
            std::string header;
            if (!std::getline(*input,header) ||
                (header!=Boss_State_Save::magic && header!=Boss_State_Save::legacy_magic)) return false;
            const bool legacy=header==Boss_State_Save::legacy_magic;
            std::string line;
            while (std::getline(*input,line)) {
                const bool ok=[&] {
                    if (line.size()>12288 || line.size()<4) return false;
                    std::istringstream row(line);
                    if (line[0]=='B') {
                        Boss_State_Save::Boss_Record record;
                        if (!Boss_State_Save::read(row,record) || (legacy&&record.death)) return false;
                        auto boss=std::make_unique<Boss>(static_cast<Boss_Kind>(record.kind),record.name,record.position);
                        if (!boss->load_model()||!boss->restore_state(record)) return false;
                        staged.bosses.push_back(std::move(boss));
                    } else if (line[0]=='K') {
                        Boss_State_Save::Knight_Record record;
                        if (!Boss_State_Save::read(row,record) || (legacy&&record.sealed_challenge)) return false;
                        auto knight=std::make_unique<Knight_Ai>(record.name,record.position);
                        if (!knight->load_model()||!knight->restore_state(record)) return false;
                        staged.knights.push_back(std::move(knight));
                    } else return false;
                    return true;
                }();
                // Запись нового формата может владеть единственной копией
                // награды. Не загружаем половину списка и не теряем её.
                if (!ok && !legacy) return false;
            }
            if (input->bad()||!input->eof()) return false;
        }
        result=std::move(staged);
        return true;
    } catch (...) { return false; }
}

void Mobs_Update::install_prepared_bosses(Prepared_Bosses&& prepared) noexcept {
    m_target_boss=nullptr;
    m_target_knight=nullptr;
    m_solar_blast_proposer=nullptr;
    m_bosses.swap(prepared.bosses);
    m_knights.swap(prepared.knights);
}

void Mobs_Update::open_village_watch(bool enabled,const std::filesystem::path& path) {
    m_village_watch={};m_village_watch_probe=0;m_village_watch_ready=false;
    if(!enabled)return;
    std::error_code error;
    const bool exists=std::filesystem::exists(path,error);
    if(error||!exists){m_village_watch_ready=!error;return;}
    try{
        std::ifstream in(path,std::ios::binary);
        m_village_watch_ready=in&&Village_Watch_Save::read(in,m_village_watch);
    }catch(const std::bad_alloc&){}
    if(!m_village_watch_ready)LOG_ERROR("Invalid village watch checkpoint; new alarms suspended");
}

void Mobs_Update::save_village_watch(std::ostream& out) const {
    auto state=m_village_watch;
    if(!state.count&&state.left){
        for(const auto& actor:m_hostiles)if(actor->village_rally()&&!actor->is_dying()){
            // An outlier already due to retire (e.g. pushed out of the village
            // between two ticks) must not be rescheduled in a distant biome.
            if(!Village_Watch::within(state.street,actor->get_position(),Village_Watch::retire_distance,18.f))continue;
            if(state.count==state.bodies.size()){out.setstate(std::ios::failbit);return;}
            state.bodies[state.count++]=wild_record(*actor);
        }
    }
    if(!state.count){state.street={};state.left=0;}
    Village_Watch_Save::write(out,state);
}

Mob_Result Mobs_Update::update_village_watch(const Mob_Player_View& p,const Village_System& village,Chunk_Manager& chunks) {
    Mob_Result result;
    if(!m_village_watch_ready)return result;
    auto& watch=m_village_watch;
    const auto* generator=chunks.world_generator();
    const auto sample=[&](glm::ivec3 at){return aquatic_block(chunks,at.x,at.y,at.z);};
    const auto& st=hostile_stats(Hostile_Kind::Zombie,2);
    const auto body_cells_loaded=[&](glm::vec3 q){
        if(!std::isfinite(q.x)||!std::isfinite(q.y)||!std::isfinite(q.z)||
           std::abs(q.x)>9999950.f||std::abs(q.z)>9999950.f||
           q.y<Config::world_min_y||q.y>Config::world_max_y)return false;
        const auto lo=glm::ivec3(glm::floor(q-glm::vec3(st.width*.5f,.06f,st.width*.5f)));
        const auto hi=glm::ivec3(glm::floor(q+glm::vec3(st.width*.5f,st.height,st.width*.5f)));
        for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x)
            if(!sample({x,y,z}))return false;
        return true;
    };
    const auto hostile_at=[&](glm::vec3 at){
        return std::ranges::any_of(m_hostiles,[&](const auto& h){
            return !h->is_dying()&&glm::distance(at,h->get_position())<1.7f;
        });
    };
    const auto settle=[&](const char* reason){
        const auto street=watch.street;
        village_watch_trace(reason,watch.day,street);
        // Never route voluntary departure through combat/reward publication.
        // Do not erase the normal death presentation of enemies already killed.
        if(m_target_hostile&&m_target_hostile->village_rally()&&!m_target_hostile->is_dying()){
            m_target_hostile=nullptr;if(m_target_kind==Target_Kind::Hostile)m_target_kind=Target_Kind::None;
        }
        std::erase_if(m_hostiles,[](const auto& m){return m->village_rally()&&!m->is_dying();});
        watch.count=0;watch.left=0;watch.street={};watch.bodies={};
    };
    const bool active_play=generator&&generator->village_night_watch_enabled()&&m_hostiles_enabled&&
                           p.overworld&&p.survival&&p.alive;
    if(watch.left){
        if(!active_play||!p.night||p.day_count!=watch.day||
           !Village_Watch::within(watch.street,p.position,Village_Watch::stay_near,22.f)){
            settle("retreat");return result;
        }
        if(--watch.left==0){settle("expired");return result;}
        if(watch.count){
            // Preserve the exact surviving bodies on ordinary save/reopen.
            // Do not announce again, double-count or move them into safe cells.
            if(m_wild_restore_grace||m_hostiles.size()+watch.count>128u)return result;
            try {
                std::array<std::unique_ptr<Hostile_Mob>,Village_Watch::wave_size> prepared;
                for(unsigned i=0;i<watch.count;++i){
                    const auto& r=watch.bodies[i];
                    if(glm::distance(r.position,p.position)<1.6f||!body_cells_loaded(r.position)||
                       hostile_at(r.position))return result;
                    auto a=std::make_unique<Hostile_Mob>(Hostile_Kind::Zombie,st.label,r.position,2,false);
                    if(!a->fits_at(r.position,chunks)||!a->load_model())return result;
                    a->join_village_watch(watch.street);a->restore_wild(r.hp,r.yaw);
                    a->custom_name=r.custom_name;
                    if(!r.effects.empty())a->effects().deserialize(r.effects);
                    prepared[i]=std::move(a);
                }
                m_hostiles.reserve(m_hostiles.size()+watch.count);
                const unsigned n=watch.count;watch.count=0;watch.bodies={};
                for(unsigned i=0;i<n;++i){
                    village_watch_trace("wake",watch.day,{},prepared[i].get());
                    m_hostiles.push_back(std::move(prepared[i]));
                }
            }catch(const std::bad_alloc&){}
            return result;
        }
        unsigned alive=0;
        for(const auto& actor:m_hostiles)if(actor->village_rally()&&!actor->is_dying()){
            ++alive;
            if(!Village_Watch::within(watch.street,actor->get_position(),Village_Watch::retire_distance,18.f)||
               !body_cells_loaded(actor->get_position())){settle("retreat");return result;}
        }
        if(!alive){settle("clear");result.village_watch_cue=Village_Watch_Cue::Clear;}
        return result;
    }

    if(!active_play||m_wild_restore_grace||
       !Village_Watch::eligible_night(p.day_count,watch.day,p.night,p.sky_brightness))return result;
    if(m_village_watch_probe){--m_village_watch_probe;return result;}
    m_village_watch_probe=Village_Watch::retry_ticks;
    if(village.resident_count()<2||m_hostiles.size()+Village_Watch::wave_size>128u||
       !std::isfinite(p.position.x)||!std::isfinite(p.position.y)||!std::isfinite(p.position.z)||
       std::abs(p.position.x)>9999800.f||std::abs(p.position.z)>9999800.f||
       p.position.y<Config::world_min_y||p.position.y>Config::world_max_y)return result;
    try{
        const auto site=generator->village_watch_street(glm::ivec3(glm::floor(p.position)));
        if(!site||!village.night_watch_occupied(Village_Watch::feet(site->street),site->town,site->radius,chunks))return result;
        const auto positions=Village_Watch::approaches(*site,p.position,sample,[&](glm::ivec3 cell){
            const auto where=Village_Watch::feet(cell);
            return !hostile_at(where)&&body_cells_loaded(where)&&
                   has_line_of_sight(chunks,where+glm::vec3(0,1.5f,0),p.position+glm::vec3(0,p.eye_height,0));
        });
        if(!positions)return result;
        std::array<std::unique_ptr<Hostile_Mob>,Village_Watch::wave_size> prepared;
        for(unsigned i=0;i<prepared.size();++i){
            const auto at=Village_Watch::feet((*positions)[i]);
            auto actor=std::make_unique<Hostile_Mob>(Hostile_Kind::Zombie,st.label,at,2,false);
            if(!actor->fits_at(at,chunks)||!actor->load_model())return result;
            actor->join_village_watch(site->street);
            const auto relation=Village_Watch::feet(site->street)-at;
            actor->restore_wild(st.max_health,glm::degrees(std::atan2(relation.x,relation.z)));
            prepared[i]=std::move(actor);
        }
        m_hostiles.reserve(m_hostiles.size()+prepared.size());
        // Publish the only nightly claim together with both fully built actors.
        // No scripted drop and no allocations left between these operations.
        watch.day=p.day_count;watch.street=site->street;watch.left=Village_Watch::duration;
        village_watch_trace("alarm",watch.day,watch.street);
        for(auto& actor:prepared){
            village_watch_trace("admit",watch.day,{},actor.get());
            m_hostiles.push_back(std::move(actor));
        }
        result.village_watch_cue=Village_Watch_Cue::Alarm;
        result.sound(Audio::Sound::Resonator_Bell,Village_Watch::feet(site->street),.85f,5);
    }catch(const std::bad_alloc&){}
    return result;
}

void Mobs_Update::open_marsh_huts(bool enabled,const std::filesystem::path& path) {
    m_marsh_hut_probe=0;m_marsh_huts.clear();m_marsh_huts_ready=false;
    if(!enabled)return;
    std::error_code error;
    const bool exists=std::filesystem::exists(path,error);
    if(error||!exists){m_marsh_huts_ready=!error;return;}
    try{
        std::ifstream in(path,std::ios::binary);
        m_marsh_huts_ready=in&&Marsh_Hut_Save::read(in,m_marsh_huts);
    }catch(const std::bad_alloc&){}
    if(!m_marsh_huts_ready)LOG_ERROR("Invalid marsh hut ledger; encounter admission suspended");
}
void Mobs_Update::save_marsh_huts(std::ostream& out) const {
    using namespace Marsh_Hut_Save;
    // The one active resident is excluded from ordinary Wild snapshots.
    // Dead actors commit the already-reserved empty row even between ticks.
    const Hostile_Mob* active=nullptr;
    for(const auto& actor:m_hostiles)if(actor->marsh_home()&&!actor->is_dying()){
        if(active){out.setstate(std::ios::failbit);return;}
        active=actor.get();
    }
    out<<magic<<'\n'<<m_marsh_huts.size()<<'\n';
    for(const auto& [home,row]:m_marsh_huts){
        if(active&&key(*active->marsh_home())==home)
            write_row(out,home,wild_record(*active));
        else write_row(out,home,row);
    }
}
bool Mobs_Update::sleep_marsh_resident(const Hostile_Mob& actor) noexcept {
    if(!actor.marsh_home())return false;
    const auto it=m_marsh_huts.find(Marsh_Hut_Save::key(*actor.marsh_home()));
    if(it==m_marsh_huts.end()||it->second)return false;
    if(actor.is_dying()){marsh_trace("defeat",actor);return true;}
    try{
        auto row=wild_record(actor);
        if(!Marsh_Hut_Save::valid(it->first,row))return false;
        it->second=std::move(row);
        marsh_trace("sleep",actor);
        return true;
    }catch(const std::bad_alloc&){return false;}
}
void Mobs_Update::update_marsh_hut(const Mob_Player_View& player,Chunk_Manager& chunks) {
    const auto* generator=chunks.world_generator();
    if(!generator||!generator->marsh_hut_residents_enabled()||!m_hostiles_enabled||
       !player.overworld||!player.alive||!player.survival||m_wild_restore_grace)return;
    if(m_marsh_hut_probe){--m_marsh_hut_probe;return;}
    m_marsh_hut_probe=19; // one bounded structure lookup per second
    if(m_hostiles.size()>=128u||std::ranges::any_of(m_hostiles,[](const auto& m){return bool(m->marsh_home());}))return;
    using namespace Marsh_Hut;
    using Marsh_Hut_Save::key;
    const auto cell=generator->nearby_marsh_hut_home(glm::ivec3(glm::floor(player.position)));
    if(!cell)return;
    const auto home=feet(*cell);
    const auto d2=horizontal_squared(home,player.position);
    if(d2>discover_radius*discover_radius||std::abs(home.y-player.position.y)>18.f)return;
    const auto id=key(*cell);
    const auto it=m_marsh_huts.find(id);
    const bool first=it==m_marsh_huts.end();
    if(!first&&!it->second)return; // previously cleared or already published
    const auto sample=[&](glm::ivec3 p){return aquatic_block(chunks,p.x,p.y,p.z);};
    if(first&&(d2<avoid_on_admission*avoid_on_admission||!Marsh_Hut_Save::valid_key(id)||
               m_marsh_huts.size()>=Marsh_Hut_Save::cap||!original_access(*cell,sample)))return;
    const auto& st=hostile_stats(Hostile_Kind::Witch,2);
    const auto where=first?home:it->second->position;
    if(glm::distance(where,player.position)<(first?avoid_on_admission:2.15f))return;
    const auto lo=glm::ivec3(glm::floor(where-glm::vec3(st.width*.5f,.06f,st.width*.5f)));
    const auto hi=glm::ivec3(glm::floor(where+glm::vec3(st.width*.5f,st.height,st.width*.5f)));
    for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x)
        if(!sample({x,y,z}))return;
    if(std::ranges::any_of(m_hostiles,[&](const auto& m){
        return !m->is_dying()&&glm::distance(m->get_position(),where)<1.6f;
    }))return;

    try{
        static_assert(unsigned(Hostile_Kind::Witch)==Marsh_Hut_Save::witch_kind);
        auto actor=std::make_unique<Hostile_Mob>(Hostile_Kind::Witch,st.label,where,2,false);
        if(!actor->fits_at(where,chunks)||!actor->load_model())return;
        actor->set_marsh_home(*cell);
        if(first)actor->restore_wild(st.max_health,0.f); // loosely faces the southern porch
        else{
            const auto& old=*it->second;
            Mob_Equipment gear;
            if(!Wild_Mob_Save::restore_equipment(old,gear))return;
            actor->restore_equipment(std::move(gear));
            actor->restore_wild(old.hp,old.yaw);
            actor->custom_name=old.custom_name;
            if(!old.effects.empty())actor->effects().deserialize(old.effects);
        }
        m_hostiles.reserve(m_hostiles.size()+1);
        if(first&&!m_marsh_huts.try_emplace(id).second)return;
        m_hostiles.push_back(std::move(actor)); // allocation already reserved
        if(!first)it->second.reset();
        marsh_trace(first?"admit":"wake",*m_hostiles.back());
    }catch(const std::bad_alloc&){}
}

void Mobs_Update::save_wild(std::ostream& out)const{
    const bool colored=m_sleeping_wild.has_colored_fleece()||std::ranges::any_of(m_sheep,
        [](const auto& m){return !m->is_dying()&&m->fleece_color()!=0;});
    const bool saddle=m_sleeping_wild.has_pig_saddle()||
        std::ranges::any_of(m_pigs,[](const auto& pig){return pig->saddled();});
    // A snapshot can occur between damage application and the next simulation
    // tick; in that case persist a surviving former rider/mount as an ordinary mob.
    using Family=Wild_Mob_Save::Compound_Family;
    const auto live_link=[&](Family family,uint64_t id){
        if(!id)return false;
        const bool bird=family==Family::Bird;
        return (!bird||std::ranges::none_of(m_chickens,[=](const auto& m){return m->raid_id()==id&&m->is_dying();}))&&
            std::ranges::none_of(m_hostiles,[=](const auto& m){return m->compound_id()==id&&m->is_dying()&&
                                                              (m->kind()==Hostile_Kind::EmberScrapper)==bird;});
    };
    bool bird=false,web=false;
    for(const auto& h:m_hostiles)if(h->compound_id()){
        if(h->kind()==Hostile_Kind::EmberScrapper)bird|=live_link(Family::Bird,h->compound_id());
        else web|=live_link(Family::Web,h->compound_id());
    }
    if(m_sleeping_wild.has_compounds())m_sleeping_wild.each([&](const Record& r){
        if(!r.compound_id)return;
        const auto f=Wild_Mob_Save::compound_family(r);
        if(f==Family::Bird)bird|=live_link(f,r.compound_id);
        if(f==Family::Web)web|=live_link(f,r.compound_id);
    });
    const int version=bird?13:web?12:saddle?11:colored?10:9;
    out<<(bird?Wild_Mob_Save::v13_magic:web?Wild_Mob_Save::v12_magic:saddle?Wild_Mob_Save::v11_magic:
        colored?Wild_Mob_Save::magic:Wild_Mob_Save::v9_magic)<<'\n';
    const auto keep_link=[&](const Record& r){return !r.compound_id||live_link(Wild_Mob_Save::compound_family(r),r.compound_id);};
    m_sleeping_wild.save_sleeping(out,version,keep_link);
    auto write=[&](const auto& list,auto eligible){for(const auto& m:list)if(!m->is_dying()&&eligible(*m)){
        auto r=wild_record(*m);if(!keep_link(r))r.compound_id=0;
        if(Wild_Mob_Save::valid(r))Wild_Mob_Save::write(out,r,version);}};
    auto all=[](const auto&){return true;};
    for(const auto& pig:m_pigs)if(!pig->is_dying()||pig->saddled()){
        const auto r=wild_record(*pig);
        if(Wild_Mob_Save::valid(r))Wild_Mob_Save::write(out,r,version);
    }
    write(m_cows,all);write(m_sheep,all);write(m_chickens,all);
    write(m_hostiles,[](const auto& h){return !h.marsh_home()&&!h.village_rally();});
    for(const auto& mob:m_hostiles)if(mob->splits_on_death()){
        auto r=Wild_Mob_Save::pending_split(mob->get_position(),mob->slime_tier());
        if(Wild_Mob_Save::valid(r))Wild_Mob_Save::write(out,r,version);
    }
    write(m_horses,[](const auto& h){return !h.is_tamed();});
    write(m_aquatic,[](const auto& a){return (!a.owned||a.trusted)&&!a.pet.tamed;});
}
void Mobs_Update::wake_wild(const Mob_Player_View& player,Chunk_Manager& chunks,Dropped_Item_Manager& drops){
    const float range=std::min(128.f,m_spawn_radius*1.25f);
    if(m_bird_raids&&m_hostiles_enabled&&m_sleeping_wild.has_compounds(Wild_Mob_Save::Compound_Family::Bird))
        wake_bird_raid(player,range,chunks);
    if(m_web_riders&&m_hostiles_enabled&&m_sleeping_wild.has_compounds(Wild_Mob_Save::Compound_Family::Web)){
        m_sleeping_wild.wake_compound(player.position,range,[&](const Record& lower,const Record& upper){
            const auto id=lower.compound_id;
            if(!web_region_resident(lower.position,chunks)||
               std::ranges::any_of(m_hostiles,[=](const auto& m){return m->compound_id()==id;}))return false;
            try{
                const auto restore=[](const Record& r,const char* name){
                    auto m=std::make_unique<Hostile_Mob>(Hostile_Kind(r.kind),name,r.position,r.tier,false);
                    Mob_Equipment gear;
                    if(!m->load_model()||!Wild_Mob_Save::restore_equipment(r,gear))return std::unique_ptr<Hostile_Mob>{};
                    m->restore_wild(r.hp,r.yaw);m->restore_equipment(std::move(gear));
                    m->custom_name=r.custom_name;
                    if(!r.effects.empty())m->effects().deserialize(r.effects);
                    return m;
                };
                auto spider=restore(lower,"Web Courser");
                auto archer=restore(upper,"Silkwatch Archer");
                if(!spider||!archer)return false;
                const auto seat=Skeleton_Riding_Pose::anchor(lower.position,lower.yaw);
                const auto gap=seat-upper.position;
                // Do not force any sleeping/edited cell to load. If the seating
                // geometry has changed but both ordinary bodies can wake,
                // publish separate actors at their saved coordinates.
                if(!spider->fits_at(lower.position,chunks)||!archer->fits_at(upper.position,chunks))return false;
                spider->set_web_mount(true);
                const bool seated=glm::dot(gap,gap)<=.30f*.30f&&spider->fits_at(lower.position,chunks)&&
                    web_seat_valid(*spider,*archer,chunks)&&archer->set_web_riding(true);
                if(seated){
                    spider->set_compound_id(id);archer->set_compound_id(id);archer->place_web_rider(seat);
                }else spider->set_web_mount(false);
                m_hostiles.reserve(m_hostiles.size()+2);
                const float lhp=spider->get_health(),uhp=archer->get_health();
                m_hostiles.push_back(std::move(spider));m_hostiles.push_back(std::move(archer));
                m_wild_restore_grace=20;
                if(std::getenv("OPTICRAFT_WEB_RIDER_TRACE"))try{
                    LOG_INFO(std::string("[WebRider] ")+(seated?"Reseat":"Wake detached")+" id="+std::to_string(id)+
                        " spider="+std::to_string(lhp)+" rider="+std::to_string(uhp));
                }catch(...){}
                return true;
            }catch(const std::bad_alloc&){return false;}
        });
    }
    m_sleeping_wild.wake(player.position,range,16,[&](const Record& r){
        const auto d=r.position-player.position;
        if(d.x*d.x+d.z*d.z>range*range||std::abs(d.y)>96.f)return false;
        if(r.group==Group::Fauna&&(!player.overworld||glm::dot(d,d)>72.f*72.f))return false;
        if(Wild_Mob_Save::hostile_record(r)&&!m_hostiles_enabled)return false;
        if(r.group==Group::PendingSplit){
            if(!publish_slime_split(m_hostiles,r.tier,r.position,player.position,chunks))return false;
            m_wild_restore_grace=20;return true;
        }
        auto sample=[&](glm::vec3 p){return aquatic_block(chunks,int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));};
        auto foot=sample(r.position);if(!foot)return false;
        if(r.pig_saddle==Pig_Saddle::Pending_Drop)return publish_pig_saddle(r.position,&r.leash,drops);
        // Test complete conservative body volume in resident chunks before creating a model.
        auto fits=[&](float width,float height){const auto lo=glm::ivec3(glm::floor(r.position-glm::vec3(width*.5f,0,width*.5f))),hi=glm::ivec3(glm::floor(r.position+glm::vec3(width*.5f,std::max(.05f,height-.001f),width*.5f)));for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){auto b=aquatic_block(chunks,x,y,z);if(!b||get_block_props(*b).is_solid)return false;}return true;};
        auto restore=[&](auto& m){m.custom_name=r.custom_name;if(!r.effects.empty())m.effects().deserialize(r.effects);m_wild_restore_grace=20;};
        switch(r.group){
        case Group::PendingSplit:return false;
        case Group::Pig:{const float scale=r.breeding.size_factor();if(!fits(Config::pig_width*scale,Config::pig_height*scale))return false;auto m=std::make_unique<Pig>("Pig",r.position);if(!m->load_model("assets/mobs/pig.glb"))return false;m->restore_wild(r.hp,r.yaw,r.breeding);m->leash=r.leash;m->set_saddled(r.pig_saddle==Pig_Saddle::Worn);restore(*m);m_pigs.push_back(std::move(m));return true;}
        case Group::Passive:{auto k=Passive_Kind(r.kind);const auto& st=passive_stats(k);const float scale=r.breeding.size_factor();if(!fits(st.width*scale,st.height*scale))return false;auto m=std::make_unique<Passive_Animal>(k,st.label,r.position);m->restore_wild(r.hp,r.yaw,r.breeding,r.wool,r.wool_timer,r.egg_timer,r.fleece_color);if(!m->load_model())return false;m->leash=r.leash;restore(*m);passive_list(k).push_back(std::move(m));return true;}
        case Group::Horse:{const float scale=r.breeding.size_factor();if(!fits(Config::horse_width*scale,Config::horse_height*scale))return false;const auto kind=Equine::Kind(r.kind);auto m=std::make_unique<Horse>(Equine::name(kind),r.position,kind);if(!m->load_equine_model())return false;m->restore_wild(r.hp,r.yaw,r.breeding,Block_Types(r.last_food),Block_Types(r.parent_a),Block_Types(r.parent_b));restore(*m);m_horses.push_back(std::move(m));return true;}
        case Group::Hostile:{auto k=Hostile_Kind(r.kind);const auto& st=hostile_stats(k,r.tier);if(!fits(st.width,st.height))return false;auto m=std::make_unique<Hostile_Mob>(k,st.label,r.position,r.tier,false);if(!m->load_model())return false;m->restore_wild(r.hp,r.yaw);Mob_Equipment gear;if(!Wild_Mob_Save::restore_equipment(r,gear))return false;m->restore_equipment(std::move(gear));
            if(r.skeleton_rest)m->settle_skeleton(static_cast<Skeleton_Wake::Rest>(r.skeleton_rest),r.yaw,chunks);
            m->set_compound_id(k==Hostile_Kind::EmberScrapper?(m_bird_raids?r.compound_id:0):(m_web_riders?r.compound_id:0));
            restore(*m);m_hostiles.push_back(std::move(m));return true;}
        case Group::Fauna:{auto k=Aquatic::Kind(r.kind);auto st=Aquatic::get(k);if(r.pet.baby){st.radius*=.6f;st.height*=.6f;}if(!aquatic_fits(chunks,r.position,st))return false;
            // Restoration is not natural spawning: do not lose existing animals to a population cap.
            if(!add_aquatic(k,r.position,++m_aquatic_school,true))return false;auto& m=*m_aquatic.back();m.owned=r.trusted;m.trusted=r.trusted;m.pet=r.pet;m.health=std::min(r.hp,st.hp);m.yaw=r.yaw;m.model.set_yaw_degrees(r.yaw);m.model.set_scale(r.pet.baby?.6f:1.f);restore(m);return true;}
        }
        return false;
    });
}

bool Mobs_Update::equip_hostile_armor_in_cell(glm::ivec3 p,Item_Stack& source) {
    using namespace Piston_Entities;
    const Box outlet{glm::vec3(p),glm::vec3(p)+glm::vec3(1.f)};
    for(auto& h:m_hostiles){
        if(h->is_dying()||!overlaps(outlet,feet_box(h->get_position(),h->stats().width*.5f,h->stats().height)))continue;
        if(h->equip_armor_from(source))return true;
    }
    return false;
}

void Mobs_Update::visit_pressure_bodies(const std::function<void(glm::vec3,float)>& visit) const {
    m_cold_families.visit([&](const Cold_Family::Animal& a){if(!a.is_dying())visit(a.get_position(),a.radius());});
    const auto ground=[&](const auto& list,auto radius){
        for(const auto& m:list)if(!m->is_dying())visit(m->get_position(),radius(*m));
    };
    ground(m_pigs,[](const auto& m){return Config::pig_width*.5f*m.breeding().size_factor();});
    const auto passive=[](const auto& m){return m.stats().width*.5f*m.breeding().size_factor();};
    ground(m_cows,passive);ground(m_sheep,passive);ground(m_chickens,passive);
    ground(m_horses,[](const auto& m){return Config::horse_width*.5f*m.breeding().size_factor();});
    ground(m_hostiles,[](const auto& m){return m.stats().width*.5f;});
    for(const auto& a:m_aquatic)if(!a->is_dying())
        visit(a->position,Aquatic::get(a->kind).radius*(a->pet.baby?.6f:1.f));
    const auto bosses=[&](const auto& list){
        for(const auto& b:list)if(!b->is_dying()){
            glm::vec3 lo,hi;b->compute_hitbox(lo,hi);
            visit({(lo.x+hi.x)*.5f,lo.y,(lo.z+hi.z)*.5f},.5f*std::max(hi.x-lo.x,hi.z-lo.z));
        }
    };
    bosses(m_bosses);bosses(m_knights);
}

void Mobs_Update::stage_piston_entities(Piston_Entities::Transaction& tx,
        std::optional<Piston_Entities::Box> rider, const std::function<void(Piston_Entities::Push)>& move_rider){
    using namespace Piston_Entities;
    if(rider&&((m_ridden_horse&&m_ridden_horse->is_dying())||(m_ridden_slime&&m_ridden_slime->is_dying())||
        (m_ridden_pig&&m_ridden_pig->is_dying())))
        tx.consider(*rider,[](Push){},false);
    auto ground=[&](auto& list,auto size){
        for(auto& m:list){if(!tx.valid())return;if(m->is_dying())continue;
            const auto [radius,height]=size(*m);auto* body=m.get();
            const auto box=feet_box(body->get_position(),radius,height);
            const auto* identity=static_cast<const void*>(body);
            const bool ridden=identity==static_cast<const void*>(m_ridden_horse)||
                identity==static_cast<const void*>(m_ridden_pig);
            if(ridden&&rider&&move_rider)tx.consider_pair(box,*rider,[this,body,move_rider](Push p){
                body->piston_displace(p.delta,p.slime);m_last_seat_position+=p.delta;move_rider(p);
            });
            else tx.consider(box,[body](Push p){body->piston_displace(p.delta,p.slime);},!ridden);
        }
    };
    ground(m_pigs,[](const auto& m){return std::pair{Config::pig_width*.5f*m.breeding().size_factor(),Config::pig_height*m.breeding().size_factor()};});
    auto passive=[](const auto& m){return std::pair{m.stats().width*.5f*m.breeding().size_factor(),m.stats().height*m.breeding().size_factor()};};
    ground(m_cows,passive);ground(m_sheep,passive);
    for(auto& bird:m_chickens){
        if(!tx.valid())return;
        auto* body=bird.get();
        if(body->is_dying())continue;
        if(body->bird_carried()&&std::ranges::any_of(m_hostiles,[&](const auto& h){
            return h->bird_riding()&&!h->is_dying()&&h->compound_id()==body->raid_id();}))continue;
        const auto [r,h]=passive(*body);
        tx.consider(feet_box(body->get_position(),r,h),[body](Push p){body->piston_displace(p.delta,p.slime);},true);
    }
    ground(m_horses,[](const auto& m){return std::pair{Config::horse_width*.5f*m.breeding().size_factor(),Config::horse_height*m.breeding().size_factor()};});
    // The piston transaction either moves both linked, currently seated
    // bodies together, or neither. A sleeping/disconnected half is ordinary.
    for(auto& mob:m_hostiles){
        if(!tx.valid())return;
        auto* body=mob.get();
        if(body->is_dying())continue;
        const auto box=feet_box(body->get_position(),body->stats().width*.5f,body->stats().height);
        if(body->bird_riding()){
            Passive_Animal* bird=nullptr;
            for(const auto& candidate:m_chickens)if(candidate->bird_carried()&&!candidate->is_dying()&&
                candidate->raid_id()==body->compound_id()){bird=candidate.get();break;}
            if(bird){
                const auto lower=feet_box(bird->get_position(),bird->stats().width*.5f,bird->stats().height);
                tx.consider_pair(lower,box,[body,bird](Push p){
                    body->piston_displace(p.delta,p.slime);bird->piston_displace(p.delta,p.slime);
                });
                continue;
            }
        }
        Hostile_Mob* partner=nullptr;
        if(body->compound_id()&&(body->web_mount()||body->web_riding())){
            for(auto& other:m_hostiles)if(other.get()!=body&&!other->is_dying()&&
                other->compound_id()==body->compound_id()&&
                (body->web_mount()?other->web_riding():other->web_mount())){partner=other.get();break;}
        }
        if(partner){
            if(body->web_riding())continue;
            const auto rider_box=feet_box(partner->get_position(),partner->stats().width*.5f,partner->stats().height);
            tx.consider_pair(box,rider_box,[body,partner](Push p){
                body->piston_displace(p.delta,p.slime);partner->piston_displace(p.delta,p.slime);
            });
        }else tx.consider(box,[body](Push p){body->piston_displace(p.delta,p.slime);},true);
    }
    for(auto& a:m_aquatic){if(!tx.valid())return;if(a->is_dying())continue;
        const auto& st=Aquatic::get(a->kind);const float scale=a->pet.baby?.6f:1.f;auto* body=a.get();
        const auto box=feet_box(a->position,st.radius*scale,st.height*scale);
        const auto move=[body](Push p){
            body->position+=p.delta;body->model.set_position(body->position);
            if(p.slime)for(int i=0;i<3;++i)if(p.delta[i]!=0)body->velocity[i]=p.delta[i]>0?20.f:-20.f;
        };
        if(body==m_ridden_slime&&rider&&move_rider)tx.consider_pair(box,*rider,[this,move,move_rider](Push p){
            move(p);m_last_seat_position+=p.delta;move_rider(p);
        });
        else tx.consider(box,move,body!=m_ridden_slime);
    }
    // Boss choreography / arena constraints are not yet displacement-aware.
    auto bosses=[&](auto& list){for(auto& b:list){if(!tx.valid())return;if(b->is_dying())continue;glm::vec3 lo,hi;b->compute_hitbox(lo,hi);tx.consider({lo,hi},[](Push){},false);}};
    bosses(m_knights);bosses(m_bosses);
}
