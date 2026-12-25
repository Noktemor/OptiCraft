#include "world/crafting/Double_Flower.h"
#include "world/crafting/Double_Flower_Fertilizer.h"
#include "world/blocks/Ladder_Mount.h"
#include "world/crafting/Mushroom_Growth.h"
#include "world/crafting/Mushroom_Spread.h"
#include "world/crafting/Coarse_Dirt.h"
#include "world/enchanting/Silk_Mining.h"
#include "world/structures/Depth_Hum.h"
#include "world/structures/Stone_Borer_Nest.h"
#include "physics/Liquid_Physics.h"
#include "entities/player/Chorus_Fruit.h"
#include "world/fluids/Waterlogged.h"
#include "world/blocks/Flower_Pot.h"
#include "world/blocks/Snow_Layers.h"
#include "world/blocks/Ice_Mining.h"
#include "world/blocks/Torch_Mount.h"
#include "physics/Web_Contact.h"
#include "world/storage/Coffer_Payload.h"
#include "world/blocks/Banner_Rules.h"
#include "world/blocks/Trophy_Head.h"
#include "world/blocks/Cake_Rules.h"
#include "world/logic/Book_Shelf.h"
#include "world/blocks/Gourd_Carving.h"
#include <cstdlib>
#include "utils/logging/Logger.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_World.h"
#include <array>
#include <random>
#include <set>
#include "physics/Blast_Plan.h"
#include "physics/Tnt_Queue.h"
#include "physics/Falling_Blocks.h"
#include "utils/profiling/Profiler.h"
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Mining_Hand.h"
#include "world/blocks/Mining_Work.h"
#include "entities/player/Golden_Food.h"
#include "entities/player/Bowl_Meals.h"
#include "world/crafting/Cocoa_Pods.h"
#include "world/crafting/Chorus_Cultivation.h"
#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Bed_Mechanics.h"
#include <glad/gl.h>
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Entity.h"
#include "input/Input_Manager.h"
#include "rendering/Renderer.h"
#include "entities/player/Player.h"
#include "entities/player/Inventory.h"
#include "entities/animals/Pig.h"
#include "entities/items/Dropped_Item.h"
#include "math/Math_Helpers.h"
#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Reed_Rules.h"
#include "world/crafting/Plant_Harvest.h"
#include "world/crafting/Farming_Interaction.h"
#include "world/crafting/Grass_Bonemeal.h"
#include "world/crafting/Sapling_Manager.h"
#include "world/logic/Copper_Gates.h"
#include "world/logic/Logic_Manager.h"
#include "world/logic/Hopper.h"
#include "world/logic/Copper_Automation.h"

#include <algorithm>
#include <cmath>

namespace {
    constexpr int MOUSE_BUTTON_LEFT = 0;
    constexpr int MOUSE_BUTTON_RIGHT = 1;

    // Legacy notification used by block actions. Chunk_Manager::set_block_world(),
    // set_block_meta_world() and set_blocks_world_batch() already mark the affected
    // sections and neighbouring chunks dirty and queue the mesh rebuild. Deleting
    // Renderer GPU residency here destroyed BOTH active and pending COW generations,
    // causing an entire chunk section to disappear until the asynchronous upload.
    // Keep this helper as a compatibility shim for existing gameplay call sites;
    // actual GPU cache invalidation is reserved for chunk unload/world replacement.
    void invalidate_chunk_and_neighbors(int wx, int wy, int wz,
                                        Chunk_Manager& chunk_manager,
                                        Renderer& renderer) {
        (void)wx;
        (void)wy;
        (void)wz;
        (void)chunk_manager;
        (void)renderer;
    }

    // Пересечение луча с AABB (slab-метод). Возвращает расстояние вдоль луча или -1, если промах.
    float ray_vs_aabb(const glm::vec3& origin, const glm::vec3& dir,
                      const glm::vec3& box_min, const glm::vec3& box_max) {
        float t_near = 0.0f;
        float t_far = 1e9f;
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(dir[axis]) < 1e-6f) {
                if (origin[axis] < box_min[axis] || origin[axis] > box_max[axis]) return -1.0f;
                continue;
            }
            float t1 = (box_min[axis] - origin[axis]) / dir[axis];
            float t2 = (box_max[axis] - origin[axis]) / dir[axis];
            if (t1 > t2) std::swap(t1, t2);
            t_near = std::max(t_near, t1);
            t_far = std::min(t_far, t2);
            if (t_near > t_far) return -1.0f;
        }
        return t_near;
    }
}

void invalidate_block_mesh(int wx, int wy, int wz, Chunk_Manager& chunk_manager, Renderer& renderer) {
    invalidate_chunk_and_neighbors(wx, wy, wz, chunk_manager, renderer);
}

namespace {
// A procedural fallback is not a writable cell. Never break one half while
// the companion's chunk is absent (including a chunk still registering).
bool furniture_companion_resident(const glm::ivec3& at, Block_Types type,
                                  uint8_t meta, const Chunk_Manager& manager) {
    glm::ivec3 other = at;
    if (Bed_Mechanics::is_bed(type)) other = Bed_Mechanics::companion(at,meta);
    else if(Double_Flower::part(type))other=Double_Flower::companion(at,type);
    else if (get_block_props(type).shape == Block_Shape::Door)
        other.y += (meta & 8u) != 0u ? -1 : 1;
    else return true;
    // A corrupt orphan at a world boundary may still be removed.
    if (other.y < Config::world_min_y || other.y > Config::world_max_y) return true;
    const auto c = manager.get_chunk_coords_for_world(other.x,other.y,other.z);
    return manager.is_chunk_loaded(c.x,c.y,c.z);
}
// Resolve the companion before either primary cell changes. A corrupt orphan
// remains removable, but a loaded matching pair uses the common transaction.
bool break_furniture_or_block(const glm::ivec3& at, Block_Types type, uint8_t meta,
                              Chunk_Manager& manager, bool harvest_crop,
                              std::optional<std::pair<glm::ivec3,Block_Types>>* removed_companion = nullptr) {
    if (removed_companion) removed_companion->reset();
    auto remove_pair = [&](glm::ivec3 other, Block_Types other_type) {
        if (!manager.set_block_pair_world(at,other,Block_Types::Air,0,0)) return false;
        if (removed_companion) removed_companion->emplace(other,other_type);
        return true;
    };
    const auto cell=manager.get_chunk_coords_for_world(at.x,at.y,at.z);
    if(!manager.is_chunk_loaded(cell.x,cell.y,cell.z)||
       manager.get_block_world(at.x,at.y,at.z)!=type||type==Block_Types::Air) return false;
    if (!furniture_companion_resident(at,type,meta,manager)) return false;
    glm::ivec3 other=at;
    const bool bed=Bed_Mechanics::is_bed(type);
    const bool door=get_block_props(type).shape==Block_Shape::Door;
    if (bed) other=Bed_Mechanics::companion(at,meta);
    else if (door) other.y+=(meta&8u)?-1:1;
    if ((bed || door) && other.y>=Config::world_min_y && other.y<=Config::world_max_y &&
        manager.get_block_world(other.x,other.y,other.z)==type) {
        const uint8_t om=manager.get_block_meta_world(other.x,other.y,other.z);
        if (bed ? Bed_Mechanics::paired(meta,om) : ((meta^om)&8u)!=0u)
            return remove_pair(other,type);
    }
    if(Double_Flower::part(type)){
        const auto mate=Double_Flower::companion(at,type);
        if(mate.y>=Config::world_min_y&&mate.y<=Config::world_max_y&&
           manager.get_block_world(mate.x,mate.y,mate.z)==Double_Flower::other(type))
            return remove_pair(mate,Double_Flower::other(type));
    }
    // Piston head/base changes are part of the same primary commit.
    if(type==Block_Types::Piston||type==Block_Types::Sticky_Piston||type==Block_Types::Piston_Head){
        const bool head=type==Block_Types::Piston_Head;
        if(head||(meta&Block_Meta::active_bit)){
            const auto q=at+(head?-Copper_Automation::direction(meta):Copper_Automation::direction(meta));
            if(q.y>=Config::world_min_y&&q.y<=Config::world_max_y){
                const auto c=manager.get_chunk_coords_for_world(q.x,q.y,q.z);
                if(!manager.is_chunk_loaded(c.x,c.y,c.z))return false;
                const auto qt=manager.get_block_world(q.x,q.y,q.z);
                const auto qm=manager.get_block_meta_world(q.x,q.y,q.z);
                if((qm&7u)==(meta&7u)){
                    if(!head&&qt==Block_Types::Piston_Head)
                        return remove_pair(q,qt);
                    if(head&&(qt==Block_Types::Piston||qt==Block_Types::Sticky_Piston)&&(qm&Block_Meta::active_bit))
                        return manager.set_blast_blocks_world({{at,Block_Types::Air},{q,qt}},
                            {0,static_cast<uint8_t>(qm&~Block_Meta::active_bit)});
                }
            }
        }
    }
    if(harvest_crop&&Crop_Manager::is_crop_block(type)&&at.y>Config::world_min_y){
        const auto q=at-glm::ivec3(0,1,0);
        const auto c=manager.get_chunk_coords_for_world(q.x,q.y,q.z);
        if(!manager.is_chunk_loaded(c.x,c.y,c.z))return false;
        if(manager.get_block_world(q.x,q.y,q.z)==Block_Types::Wild_Farmland){
            std::vector<glm::ivec3> changed;
            return manager.set_structure_blocks_world({{at,Block_Types::Air},{q,Block_Types::Grass}},changed);
        }
    }
    if(block_entity_type_for(type)!=Block_Entity_Type::None)
        return manager.set_block_world(at.x,at.y,at.z,Block_Types::Air);
    if(Waterlogged::aquatic(type))
        return manager.set_plant_block_world(at,Block_Types::Water,Waterlogged::level(meta));
    return manager.set_plant_block_world(at,Waterlogged::wet(get_block_props(type).shape,meta)?Block_Types::Water:Block_Types::Air,0);
}
}

Block_Interaction::Block_Interaction() = default;

bool Block_Interaction::explode(const glm::ivec3& center, float radius,
                                Chunk_Manager& chunk_manager, Dropped_Item_Manager& items,
                                Tnt_Queue& tnt, Falling_Blocks& falling, uint64_t tick,bool consume_source_bed) {
    OC_ZONE("Blast::plan_commit");
    if(!std::isfinite(radius)||radius<=0.f||radius>16.f)return false;
    static std::mt19937 rng(std::random_device{}());
    auto next_rng=rng;
    std::vector<glm::ivec3> armed;
    try {
    auto read=[&](glm::ivec3 p)->std::optional<Blast_Plan::Sample>{
        if(p.y<Config::world_min_y||p.y>Config::world_max_y)return {};
        const auto c=chunk_manager.get_chunk_coords_for_world(p.x,p.y,p.z);
        const auto* chunk=chunk_manager.get_chunk(c.x,c.y,c.z);
        if(!chunk)return {}; // Never fall back to procedural worldgen in an explosion.
        const auto l=p-c*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
        const auto type=chunk->get_block(l.x,l.y,l.z);
        const auto& props=get_block_props(type);
        return Blast_Plan::Sample{type,props.blast_resistance,props.unbreakable()};
    };
    const auto source=read(center);if(!source)return false;
    std::optional<glm::ivec3> consumed_companion;
    if(consume_source_bed){
        // An unsafe-dimension bed is the source, not an ordinary drop.
        // Admit both halves from their real sections before planning writes.
        if(!Bed_Mechanics::is_bed(source->type))return false;
        const auto meta=chunk_manager.get_block_meta_world(center.x,center.y,center.z);
        const auto other=Bed_Mechanics::companion(center,meta);
        const auto sample=read(other);
        if(!sample||sample->type!=source->type||
           !Bed_Mechanics::paired(meta,chunk_manager.get_block_meta_world(other.x,other.y,other.z)))return false;
        consumed_companion=other;
    }
    auto plan=Blast_Plan::collect(center,radius,read,next_rng);
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(plan.destroy.size());
    std::set<std::array<int,3>> seen;
    auto add=[&](glm::ivec3 p){if(seen.insert({p.x,p.y,p.z}).second)writes.emplace_back(p,Block_Types::Air);};
    if(consumed_companion){add(center);add(*consumed_companion);}
    std::vector<glm::ivec3> retract;
    for(auto p:plan.destroy){
        auto sample=read(p);if(!sample||sample->type==Block_Types::Air)continue;
        auto type=sample->type;
        const uint8_t initial_meta=chunk_manager.get_block_meta_world(p.x,p.y,p.z);
        if(!furniture_companion_resident(p,type,initial_meta,chunk_manager))continue;
        if(type==Block_Types::Piston||type==Block_Types::Sticky_Piston||type==Block_Types::Piston_Head){
            const auto q=p+(type==Block_Types::Piston_Head?-Copper_Automation::direction(initial_meta):Copper_Automation::direction(initial_meta));
            if((type==Block_Types::Piston_Head||(initial_meta&Block_Meta::active_bit)) &&
               q.y>=Config::world_min_y&&q.y<=Config::world_max_y&&!read(q))continue;
        }
        add(p);
        if(Bed_Mechanics::is_bed(type)){
            const uint8_t meta=chunk_manager.get_block_meta_world(p.x,p.y,p.z);
            const auto q=Bed_Mechanics::companion(p,meta);
            const auto other=read(q);
            if(other&&other->type==type && Bed_Mechanics::paired(meta,
                    chunk_manager.get_block_meta_world(q.x,q.y,q.z)))add(q);
        }else if(get_block_props(type).shape==Block_Shape::Door){
            auto meta=chunk_manager.get_block_meta_world(p.x,p.y,p.z);
            auto q=p+glm::ivec3(0,(meta&8u)?-1:1,0);auto other=read(q);
            if(other&&other->type==type&&((meta^chunk_manager.get_block_meta_world(q.x,q.y,q.z))&8u))add(q);
        }else if(Double_Flower::part(type)){
            const auto q=Double_Flower::companion(p,type);const auto other=read(q);
            if(other&&other->type==Double_Flower::other(type))add(q);
        }else if(type==Block_Types::Piston||type==Block_Types::Sticky_Piston){
            auto meta=chunk_manager.get_block_meta_world(p.x,p.y,p.z);
            auto q=p+Copper_Automation::direction(meta);auto other=read(q);
            if((meta&Block_Meta::active_bit)&&other&&other->type==Block_Types::Piston_Head&&
               (chunk_manager.get_block_meta_world(q.x,q.y,q.z)&7u)==(meta&7u))add(q);
        }else if(type==Block_Types::Piston_Head){
            auto meta=chunk_manager.get_block_meta_world(p.x,p.y,p.z);
            auto q=p-Copper_Automation::direction(meta);auto other=read(q);
            if(other&&(other->type==Block_Types::Piston||other->type==Block_Types::Sticky_Piston)){
                auto bm=chunk_manager.get_block_meta_world(q.x,q.y,q.z);
                if((bm&7u)==(meta&7u)&&(bm&Block_Meta::active_bit))retract.push_back(q);
            }
        }
    }
    std::vector<Dropped_Item_Manager::Blast_Loot> loot;
    loot.reserve(writes.size());
    for(const auto& [p,target]:writes){
        const auto type=read(p)->type;
        auto drop=type;
        const auto meta=chunk_manager.get_block_meta_world(p.x,p.y,p.z);
        // One item per furniture pair; the consumed TNT and piston heads do not drop.
        if(type==Block_Types::Dynamite||type==Block_Types::Piston_Head||
           get_block_props(type).state==Block_State::Liquid)drop=Block_Types::Air;
        if(Bed_Mechanics::is_bed(type)||get_block_props(type).shape==Block_Shape::Door){
            const auto q=Bed_Mechanics::is_bed(type)?Bed_Mechanics::companion(p,meta):p+glm::ivec3(0,(meta&8u)?-1:1,0);
            const auto other=read(q);
            if(other&&other->type==type&&seen.contains({q.x,q.y,q.z})&&
               (Bed_Mechanics::is_bed(type)?Bed_Mechanics::paired(meta,chunk_manager.get_block_meta_world(q.x,q.y,q.z)):
                    ((meta^chunk_manager.get_block_meta_world(q.x,q.y,q.z))&8u)!=0u)&&
               std::array<int,3>{q.x,q.y,q.z}<std::array<int,3>{p.x,p.y,p.z})drop=Block_Types::Air;
        }
        if(consumed_companion&&(p==center||p==*consumed_companion))drop=Block_Types::Air;
        Dropped_Item_Manager::Blast_Loot entry{p,drop,{}};
        if(type==Block_Types::Rift_Coffer){
            const auto* entity=chunk_manager.get_block_entity(p.x,p.y,p.z);
            Item_Stack item;
            if(!entity||!Coffer_Payload::pack(entity->slots,item))return false;
            entry.block=Block_Types::Air;entry.contents.push_back(std::move(item));
        }else if(block_entity_type_for(type)!=Block_Entity_Type::None)
            if(const auto* entity=chunk_manager.get_block_entity(p.x,p.y,p.z))entry.contents=entity->slots;
        loot.push_back(std::move(entry));
        // Wakeups are conservative: if admission later fails, the unchanged cells
        // are simply checked again. No post-commit allocation is needed here.
        falling.notify(p);
    }
    std::vector<uint8_t> metadata(writes.size(),0);
    for(auto p:retract){
        if(!seen.insert({p.x,p.y,p.z}).second)continue;
        auto meta=chunk_manager.get_block_meta_world(p.x,p.y,p.z);
        writes.emplace_back(p,read(p)->type);
        metadata.push_back(static_cast<uint8_t>(meta&~Block_Meta::active_bit));
    }
    std::function<void()> publish_loot;
    if(!items.prepare_blast_drops(loot,glm::vec3(center)+glm::vec3(.5f),radius,publish_loot))return false;
    // Reserve chain entries before the voxel commit. Existing fuses are untouched.
    armed.reserve(plan.chain.size());
    for(auto p:plan.chain)if(tnt.arm(p,tick,3))armed.push_back(p);
    if(!chunk_manager.set_blast_blocks_world(writes,metadata)){
        for(auto p:armed)tnt.cancel(p);
        return false;
    }
    rng=next_rng;
    publish_loot();
    return true;
    }catch(const std::bad_alloc&){
        for(auto p:armed)tnt.cancel(p);
        return false;
    }
}

bool Block_Interaction::can_harvest(Block_Types block, const Item_Stack& held) {
    const Block_Properties& props = get_block_props(block);
    if (props.harvest_tier <= 0) return true;
    if (held.is_empty()) return false;
    const Block_Properties& tool = get_block_props(held.type);
    return tool.tool_type == Tool_Type::Pickaxe && tool.tool_tier >= props.harvest_tier;
}

float Block_Interaction::get_survival_break_time(Block_Types block, const Item_Stack& held) {
    if(held.type==Block_Types::Shears&&Plant_Harvest::leaves(block))return .08f;
    if(block==Web_Contact::block&&(held.type==Block_Types::Shears||get_block_props(held.type).tool_type==Tool_Type::Sword))return .18f;
    const Block_Properties& props = get_block_props(block);
    float time = props.break_time >= 0.0f
        ? props.break_time
        : std::max(0.0f, props.hardness) * Config::survival_break_seconds_per_hardness;
    if (!held.is_empty()) {
        const Block_Properties& tool = get_block_props(held.type);
        if (tool.tool_type != Tool_Type::None && tool.tool_type == props.effective_tool) {
            time /= std::max(1.0f, tool.tool_speed) * (1.0f + 0.35f*held.enchant_efficiency*held.enchant_efficiency);
        }
    }
    // Руду без нужной кирки ломать долго (и дропа не будет).
    if (props.harvest_tier > 0 && !can_harvest(block, held)) time *= 3.0f;
    return time;
}

void Block_Interaction::cancel_actions() {
    m_is_mining = false;
    m_mining_held={};
    m_mining_time = 0.0f;
    m_break_progress = 0.0f;
    m_eat_timer = 0.0f;
    m_eat_progress = 0.0f;
    m_eating_type = Block_Types::Air;
    m_eating_slot = -1;
    m_bed_sleep_request.reset();
}

void Block_Interaction::update(float delta_time,
                               const glm::vec3& eye_position,
                               const glm::vec3& look_direction,
                               const Input_Manager& input,
                               Player& player,
                               Chunk_Manager& chunk_manager,
                               Renderer& renderer,
                               Inventory& inventory,
                               Dropped_Item_Manager& items,
                               float entity_hit_distance,
                               const std::function<std::optional<bool>(glm::ivec3)>& assemble_golem,
                               bool* unused_secondary_click,Logic_Manager* logic) {
    if(unused_secondary_click)*unused_secondary_click=false;
    m_action_cooldown = std::max(0.0f, m_action_cooldown - delta_time);
    m_current_hit = Raycast::cast(eye_position, look_direction, k_max_reach, chunk_manager);

    // Моб ближе первого блока на луче — он перехватывает взгляд.
    m_entity_targeted = entity_hit_distance >= 0.0f &&
                        (!m_current_hit.hit || entity_hit_distance < m_current_hit.distance);
    if (m_entity_targeted) {
        m_current_hit.hit = false;
    }

    const bool survival = inventory.get_mode() == Game_Mode::Survival;

    // Slices are used in-place; eating the held item is a separate action.
    const bool target_cake=m_current_hit.hit&&m_current_hit.block_type==Block_Types::Cake&&!player.is_crouching();
    if(target_cake&&input.tick_mouse_button_pressed(MOUSE_BUTTON_RIGHT)){
        cancel_actions();
        if(survival&&player.is_alive()&&m_action_cooldown<=0.f){
            const auto at=glm::ivec3(m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z);
            const auto c=chunk_manager.get_chunk_coords_for_world(at.x,at.y,at.z);
            if(chunk_manager.is_chunk_loaded(c.x,c.y,c.z)){
                const auto bites=chunk_manager.get_block_meta_world(at.x,at.y,at.z);
                if(Cake_Rules::slice(bites,player.can_eat(),
                    [&](Block_Types type,uint8_t meta){return chunk_manager.set_plant_block_world(at,type,meta);},
                    [&](int food,float saturation){player.eat(food,saturation);})) {
                    m_food_consumed=true;
                    m_action_cooldown=k_action_delay;
                    if(std::getenv("OPTICRAFT_CMDFILE")) LOG_INFO("[Cake] Slice "+std::to_string(bites+1));
                }
            }
        }
        return;
    }

    // --- Еда (Survival): ПКМ удерживается на съедобном предмете в активном слоте -------------
    // Работает и когда игрок смотрит в небо (нет блока на луче), поэтому до проверки цели.
    {
        const int selected = inventory.get_selected_index();
        const auto held = inventory.get_selected_block();
        const Block_Properties& held_props = get_block_props(held);
        const bool aimed_at_container = m_current_hit.hit &&
            m_current_hit.block_type!=Block_Types::Dungeon_Spawner && block_entity_type_for(m_current_hit.block_type) != Block_Entity_Type::None;
        // Морковь на грядке сажается, а не съедается; моб на луче кормится (см. Game).
        const bool aimed_at_farmland = m_current_hit.hit && (held == Block_Types::Carrot || held == Block_Types::Potato) &&
            Crop_Manager::is_farmland(m_current_hit.block_type);
        const bool sow_chorus=held==Block_Types::Chorus_Fruit&&m_current_hit.hit&&
            m_current_hit.block_type==Block_Types::End_Stone&&
            m_current_hit.place_x==m_current_hit.block_x&&m_current_hit.place_z==m_current_hit.block_z&&
            m_current_hit.place_y==m_current_hit.block_y+1&&
            (input.is_key_held(GLFW_KEY_LEFT_SHIFT)||input.is_key_held(GLFW_KEY_RIGHT_SHIFT));
        const bool wants_to_eat = survival && inventory.has_selected_resource(held) && held_props.food_points > 0 &&
                                  (player.can_eat()||held==Block_Types::Chorus_Fruit||Golden_Food::can_eat_when_full(held)) && player.is_alive() && !aimed_at_container &&
                                  !target_cake && !aimed_at_farmland && !sow_chorus && !m_entity_targeted &&
                                  input.tick_mouse_button_held(MOUSE_BUTTON_RIGHT);

        if (wants_to_eat && (m_eat_timer == 0.0f || (m_eating_type == held && m_eating_slot == selected))) {
            m_eating_type = held;
            m_eating_slot = selected;
            m_eat_timer += delta_time;
            m_eat_progress = std::clamp(m_eat_timer / Config::eat_duration, 0.0f, 1.0f);
            if (m_eat_timer >= Config::eat_duration) {
                try {
                    auto eat=[&]{
                        if(!player.eat_item(held,held_props.food_points,held_props.food_saturation))return false;
                        if(held==Block_Types::Chorus_Fruit)Chorus_Fruit::try_relocate(player,chunk_manager);
                        return true;
                    };
                    m_food_consumed=Bowl_Meals::is_meal(held)
                        ?Bowl_Meals::consume(inventory,held,eat)
                        :inventory.use_selected_after_commit(held,eat);
                    if(m_food_consumed&&Bowl_Meals::is_meal(held)&&std::getenv("OPTICRAFT_CMDFILE"))
                        LOG_INFO("[Bowl Meal] Ate "+held_props.name+"; bowl returned.");
                } catch(const std::bad_alloc&) { m_food_consumed=false; }
                // Следующая порция начинается заново — как в Minecraft, нужно снова держать ПКМ.
                m_eat_timer = 0.0f;
                m_eat_progress = 0.0f;
                m_eating_type = Block_Types::Air;
                m_eating_slot = -1;
                m_action_cooldown = k_action_delay;
            }
        } else {
            m_eat_timer = 0.0f;
            m_eat_progress = 0.0f;
            m_eating_type = Block_Types::Air;
            m_eating_slot = -1;
        }
    }

    // Пока ест — блоки не ломаем и не ставим.
    if (m_eat_progress > 0.0f) {
        m_is_mining = false;m_mining_held={};m_mining_time=0.f;
        m_break_progress = 0.0f;
        return;
    }

    // --- Добыча ------------------------------------------------------------------------------
    const bool left_held = input.tick_mouse_button_held(MOUSE_BUTTON_LEFT);
    if(survival&&player.is_alive()&&left_held&&m_current_hit.hit&&!m_entity_targeted&&
       m_action_cooldown<=0.f&&m_current_hit.block_type==Block_Types::Rift_Coffer&&
       input.tick_mouse_button_pressed(MOUSE_BUTTON_LEFT)){
        const auto& h=m_current_hit;
        const auto key=chunk_manager.get_chunk_coords_for_world(h.block_x,h.block_y,h.block_z);
        if(chunk_manager.is_chunk_loaded(key.x,key.y,key.z))
            m_coffer_vent=m_coffer_vents.strike({h.block_x,h.block_y,h.block_z},{h.place_x,h.place_y,h.place_z});
    }


    if (survival) {
        // Смотрим на другой блок (или никуда) / отпустили кнопку — прогресс сбрасывается,
        // как в Minecraft: недокопанный блок «зарастает».
        const bool same_target = m_current_hit.hit &&
            m_mining_pos == glm::ivec3(m_current_hit.block_x, m_current_hit.block_y, m_current_hit.block_z) &&
            m_mining_type == m_current_hit.block_type;
        if (!left_held || !m_current_hit.hit || !same_target) {
            m_is_mining = false;
            m_mining_held={};
            m_mining_time = 0.0f;
            m_break_progress = 0.0f;
        }

        if (left_held && m_current_hit.hit && m_action_cooldown <= 0.0f &&
            !get_block_props(m_current_hit.block_type).unbreakable()) {
            const Item_Stack held_stack=inventory.get_selected_stack();
            if(m_is_mining&&!Mining_Hand::matches(m_mining_held,held_stack)){
                if(std::getenv("OPTICRAFT_MINING_TRACE"))LOG_INFO("[Mining] Tool changed discarded="+std::to_string(m_mining_time));
                m_is_mining=false;m_mining_time=0.f;m_break_progress=0.f;
            }
            if (!m_is_mining) {
                m_mining_held=held_stack;
                m_is_mining = true;
                m_mining_pos = glm::ivec3(m_current_hit.block_x, m_current_hit.block_y, m_current_hit.block_z);
                m_mining_type = m_current_hit.block_type;
                m_mining_time = 0.0f;m_mining_elapsed=0.f;
            }
            // Integrate real work per step: crossing a waterline or putting
            // on a helmet must not retroactively reprice the last few steps.
            const bool wet_eyes=inventory.equipped_depth_grip()!=1&&!player.is_riding()&&!player.is_flying()&&
                Liquid_Physics::eye_below_mining_waterline(chunk_manager,eye_position);
            const bool unsupported=!player.is_on_ground()&&!player.is_riding()&&!player.is_flying();
            m_mining_time += Mining_Work::seconds(delta_time,wet_eyes,player.effects().has(Status_Effect::Reef_Pressure),unsupported)*Mining_Work::haste_mining(player.effects().amplifier(Status_Effect::Haste));
            m_mining_elapsed+=delta_time;

            const float required = get_survival_break_time(m_mining_type, held_stack);
            m_break_progress = required > 0.0f ? std::clamp(m_mining_time / required, 0.0f, 1.0f) : 1.0f;

            if (m_mining_time >= required) {
                try {
                Broken_Block_Event event;
                event.position = m_mining_pos;
                event.type = m_mining_type;
                event.harvested = can_harvest(m_mining_type, held_stack);
                event.fortune_level = held_stack.enchant_fortune;
                // Содержимое сундука/печи/верстака снимаем сейчас: set_block_world ниже удалит
                // Block_Entity вместе с блоком. Своя половина двойного сундука — только своя.
                const Block_Entity* entity=chunk_manager.get_block_entity(m_mining_pos.x,m_mining_pos.y,m_mining_pos.z);
                const bool coffer=event.type==Block_Types::Rift_Coffer;
                if(coffer){
                    Item_Stack packed;
                    if(!entity||!Coffer_Payload::pack(entity->slots,packed))return;
                    event.container_contents.push_back(std::move(packed));
                }else if(entity){
                    for(const auto& stack:entity->slots)if(!stack.is_empty())event.container_contents.push_back(stack);
                }

                if(event.type==Web_Contact::block){
                    event.harvested=false; // no ordinary drop for bare hands or explosion
                    if(items.tile_drops()&&held_stack.type==Block_Types::Shears)event.container_contents.push_back({Web_Contact::block,1});
                    else if(items.tile_drops()&&get_block_props(held_stack.type).tool_type==Tool_Type::Sword)
                        event.container_contents.push_back({Block_Types::Woven_Cord,1});
                }

                const uint8_t broken_meta = chunk_manager.get_block_meta_world(
                    m_mining_pos.x, m_mining_pos.y, m_mining_pos.z);
                event.previous_meta=broken_meta;
                if(event.type==Flower_Pot::block){
                    if(const auto plant=Flower_Pot::decode(broken_meta);plant!=Block_Types::Air)
                        event.container_contents.push_back({plant,1});
                }
                event.disarmed_tension=held_stack.type==Block_Types::Shears;
                // Reserve the event before committing the blocks, so a failed
                // allocation cannot discard the only drop/cleanup notification.
                if (m_broken_blocks.capacity()-m_broken_blocks.size()<2)
                    m_broken_blocks.reserve(std::max(m_broken_blocks.size()+2,m_broken_blocks.size()*2));
                std::optional<std::pair<glm::ivec3,Block_Types>> companion;
                std::function<void()> commit_loot;
                const bool nest=event.type==Stone_Borer_Nest::block;
                const auto natural_material=Stone_Borer_Nest::disguise(event.type);
                const bool silk=!entity&&Silk_Mining::captures(natural_material,broken_meta,held_stack,event.harvested);
                auto loot_block=coffer?Block_Types::Air:event.type;
                bool harvested=!coffer&&event.harvested;
                if(Double_Flower::upper(event.type)){
                    const auto mate=Double_Flower::companion(event.position,event.type);
                    const auto mc=chunk_manager.get_chunk_coords_for_world(mate.x,mate.y,mate.z);
                    if(chunk_manager.is_chunk_loaded(mc.x,mc.y,mc.z)&&
                       chunk_manager.get_block_world(mate.x,mate.y,mate.z)==Double_Flower::item(event.type))
                        loot_block=Double_Flower::item(event.type);
                    else {loot_block=Block_Types::Air;harvested=false;}
                }

                const bool tall_grass=Double_Flower::grass_part(event.type);
                // A complete two-cell grass yields two small cuttings, never an upper-half item.
                bool grass_pair=false;
                if(tall_grass&&harvested){
                    const auto mate=Double_Flower::companion(event.position,event.type);
                    const auto mc=chunk_manager.get_chunk_coords_for_world(mate.x,mate.y,mate.z);
                    grass_pair=chunk_manager.is_chunk_loaded(mc.x,mc.y,mc.z)&&
                        chunk_manager.get_block_world(mate.x,mate.y,mate.z)==Double_Flower::other(event.type);
                }
                const bool clipped=held_stack.type==Block_Types::Shears&&
                    held_stack.damage<effective_max_durability(held_stack)&&
                    (Plant_Harvest::shears(event.type)||grass_pair);
                if(clipped){
                    // Publish exactly the collected original plant after the
                    // same world commit. No concurrent seed/sapling/stick roll.
                    if(items.tile_drops())event.container_contents.push_back(grass_pair?Item_Stack{Double_Flower::small_plant(event.type),2}:Item_Stack{event.type,1});
                    loot_block=Block_Types::Air;harvested=false;
                }

                const bool ice=event.type==Block_Types::Ice;
                if(ice&&!silk){loot_block=Block_Types::Air;harvested=false;}
                if(Snow_Layers::snow(event.type)){
                    const bool shovel=event.harvested&&get_block_props(held_stack.type).tool_type==Tool_Type::Shovel;
                    const bool precise=shovel&&held_stack.enchant_silk_touch==1&&valid_silk_touch(held_stack);
                    const auto snow=Snow_Layers::harvest(event.type,broken_meta,shovel,precise);
                    loot_block=Block_Types::Air;harvested=false;
                    if(items.tile_drops()){
                        if(snow.balls)event.container_contents.push_back({Block_Types::Snowball,snow.balls});
                        if(snow.layers)event.container_contents.push_back({Snow_Layers::block,snow.layers});
                        if(snow.blocks)event.container_contents.push_back({Block_Types::Snow_Block,snow.blocks});
                    }
                }
                if(nest){
                    const auto disposition=Stone_Borer_Nest::decide(true,silk);
                    loot_block=disposition.drop;
                    harvested=loot_block!=Block_Types::Air;
                    event.release_stone_borer=disposition.release;
                }
                const auto break_primary=[&]{
                    if(!ice)return break_furniture_or_block(m_mining_pos,m_mining_type,broken_meta,chunk_manager,true,&companion);
                    const auto read=[&](glm::ivec3 q)->std::optional<Block_Types>{
                        if(q.y<Config::world_min_y)return Block_Types::Air;
                        if(q.y>Config::world_max_y)return {};
                        const auto c=chunk_manager.get_chunk_coords_for_world(q.x,q.y,q.z);
                        if(!chunk_manager.is_chunk_loaded(c.x,c.y,c.z))return {};
                        return chunk_manager.get_block_world(q.x,q.y,q.z);
                    };
                    const auto* generator=chunk_manager.world_generator();
                    return Ice_Mining::remove(m_mining_pos,silk,
                        generator&&generator->get_dimension_id()==Dimension_Id::Nether,read,
                        [](Block_Types b){const auto& props=get_block_props(b);return props.is_solid||props.state==Block_State::Liquid;},
                        [&](glm::ivec3 q,Block_Types b,uint8_t meta){return chunk_manager.set_plant_block_world(q,b,meta);});
                };
                if (items.prepare_player_drops(event.position,loot_block,harvested,
                        event.fortune_level,event.container_contents,commit_loot,silk,
                        entity&&entity->type==Block_Entity_Type::Furnace?entity->furnace_xp_hundredths:0u) &&
                    break_primary()) {
                    commit_loot();
                    event.container_contents.clear();
                    m_broken_blocks.push_back(std::move(event));
                    if (companion) {
                        Broken_Block_Event secondary;
                        secondary.position=companion->first;
                        secondary.type=companion->second;
                        secondary.play_sound=false;
                        m_broken_blocks.push_back(std::move(secondary));
                    }
                    player.add_exhaustion(Config::exhaustion_break_block);
                    // Инструмент в руке изнашивается (на добыче «пустышек» вроде травы — нет).
                    if (clipped||get_block_props(m_mining_type).hardness > 0.0f) {
                        inventory.damage_selected_tool(1);
                    }
                    invalidate_chunk_and_neighbors(m_mining_pos.x, m_mining_pos.y, m_mining_pos.z,
                                                   chunk_manager, renderer);
                    if(std::getenv("OPTICRAFT_MINING_TRACE"))LOG_INFO("[Mining] Complete work="+std::to_string(m_mining_time)+" required="+std::to_string(required)+" elapsed="+std::to_string(m_mining_elapsed));
                }
                } catch (const std::bad_alloc&) { /* Preparation failed: retry mining. */ }
                m_is_mining = false;
                m_mining_held={};
                m_mining_time = 0.0f;
                m_break_progress = 0.0f;
                m_action_cooldown = k_break_cooldown;
                m_current_hit.hit = false;
                return;
            }
        }
    } else {
        m_is_mining = false;m_mining_held={};m_mining_time=0.f;
        m_break_progress = 0.0f;
    }

    // A lily pad targets the existing source surface, not the solid bed
    // behind water. Ordinary targeting still sees the leaf's precise box.
    if(inventory.get_selected_block()==Lily_Pad::block&&!left_held&&player.is_alive()&&
       m_action_cooldown<=0.f&&input.tick_mouse_button_pressed(MOUSE_BUTTON_RIGHT)){
        const auto hit=Raycast::cast(eye_position,look_direction,k_max_reach,chunk_manager,Raycast::Mode::Bucket_Source);
        if(hit.hit&&hit.block_type==Block_Types::Water&&
           (entity_hit_distance<0.f||hit.distance<entity_hit_distance)){
            const glm::ivec3 p(hit.block_x,hit.block_y,hit.block_z);
            if(hit.place_y==p.y+1&&!player.intersects_block_aabb(p.x,p.y,p.z)&&
               inventory.use_selected_after_commit(Lily_Pad::block,[&]{
                   return chunk_manager.place_player_block_world(p,Lily_Pad::block,0);
               })){
                m_sound_event=Block_Sound_Event{p,Lily_Pad::block};
                invalidate_chunk_and_neighbors(p.x,p.y,p.z,chunk_manager,renderer);
                m_action_cooldown=k_action_delay;
            }
            return;
        }
    }
    if(!m_current_hit.hit&&!m_entity_targeted&&m_action_cooldown<=0.f&&
       unused_secondary_click&&!left_held&&input.tick_mouse_button_pressed(MOUSE_BUTTON_RIGHT))
        *unused_secondary_click=true;
    if (!m_current_hit.hit || m_action_cooldown > 0.0f) {
        return;
    }

    // Creative: мгновенно ломает любой блок, включая блоки с отрицательной прочностью,
    // но не удаляет жидкости. Событие ниже очищает служебное состояние растений и логики,
    // не создавая дроп — в Creative предметы из сломанных блоков не выпадают.
    if (!survival && input.tick_mouse_button_pressed(MOUSE_BUTTON_LEFT)) {
        const Block_Properties& target_props = get_block_props(m_current_hit.block_type);
        if (target_props.state == Block_State::Liquid) {
            // Жидкость остаётся нетронутой; не запускаем повторное разрушение на следующем кадре.
            m_action_cooldown = k_action_delay;
            return;
        }

        const glm::ivec3 broken_pos(m_current_hit.block_x, m_current_hit.block_y, m_current_hit.block_z);
        const Block_Types broken_type = m_current_hit.block_type;
        const uint8_t broken_meta = chunk_manager.get_block_meta_world(
            broken_pos.x, broken_pos.y, broken_pos.z);
        std::optional<std::pair<glm::ivec3,Block_Types>> companion;
        try {
            if (m_broken_blocks.capacity()-m_broken_blocks.size()<2)
                m_broken_blocks.reserve(std::max(m_broken_blocks.size()+2,m_broken_blocks.size()*2));
            Item_Stack packed;
            std::function<void()> fallback;
            if(broken_type==Block_Types::Record_Player||broken_type==Block_Types::Lectern){
                const auto* entity=chunk_manager.get_block_entity(broken_pos.x,broken_pos.y,broken_pos.z);
                if(entity&&!entity->slots.empty()&&!entity->slots[0].is_empty()){
                    packed=entity->slots[0];
                    if(!items.prepare_mob_drop(glm::vec3(broken_pos)+glm::vec3(.5f),packed,fallback))return;
                }
            }
            if(broken_type==Block_Types::Rift_Coffer){
                const auto* entity=chunk_manager.get_block_entity(broken_pos.x,broken_pos.y,broken_pos.z);
                if(!entity||!Coffer_Payload::pack(entity->slots,packed))return;
                if(packed.coffer&&!items.prepare_mob_drop(glm::vec3(broken_pos)+glm::vec3(.5f),packed,fallback))return;
            }
            if (!break_furniture_or_block(broken_pos,broken_type,broken_meta,chunk_manager,false,&companion)) return;
            if(fallback){
                try{if(!inventory.try_add_stack_exact(packed))fallback();}
                catch(const std::bad_alloc&){fallback();}
            }
        } catch(const std::bad_alloc&) {return;}
        Broken_Block_Event event;
        event.position = broken_pos;
        event.type = broken_type;
        event.harvested = false;
        event.allow_drops = false;
        event.previous_meta=broken_meta;
        event.disarmed_tension=inventory.get_selected_block()==Block_Types::Shears;
        m_broken_blocks.push_back(std::move(event));
        if (companion) {
            Broken_Block_Event secondary;
            secondary.position=companion->first;
            secondary.type=companion->second;
            secondary.harvested=false;
            secondary.allow_drops=false;
            secondary.play_sound=false;
            m_broken_blocks.push_back(std::move(secondary));
        }

        invalidate_chunk_and_neighbors(
            broken_pos.x, broken_pos.y, broken_pos.z, chunk_manager, renderer);
        m_action_cooldown = k_action_delay;
        m_current_hit.hit = false;
        return;
    }

    if (input.tick_mouse_button_pressed(MOUSE_BUTTON_RIGHT)) {
        // Блок, на который сейчас смотрит игрок (а не клетка, куда встал бы новый блок) —
        // если это контейнер, ПКМ его открывает, как в Minecraft, а не ставит блок ему на грань.
        const bool sneak_place = input.is_key_held(GLFW_KEY_LEFT_SHIFT) || input.is_key_held(GLFW_KEY_RIGHT_SHIFT);
        if(inventory.get_selected_block()==Snow_Layers::block&&m_current_hit.block_type==Snow_Layers::block){
            const glm::ivec3 p(m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z);
            const glm::ivec3 place(m_current_hit.place_x,m_current_hit.place_y,m_current_hit.place_z);
            if(place==p+glm::ivec3(0,1,0)){
                const auto read=[&](glm::ivec3 q)->std::optional<Block_Types>{
                    const auto c=chunk_manager.get_chunk_coords_for_world(q.x,q.y,q.z);
                    if(q.y<Config::world_min_y||q.y>Config::world_max_y||
                       !chunk_manager.is_chunk_loaded(c.x,c.y,c.z))return {};
                    return chunk_manager.get_block_world(q.x,q.y,q.z);
                };
                if(inventory.use_selected_after_commit(Snow_Layers::block,[&]{
                    return Snow_Layers::stack(p,place,read,
                        [&](glm::ivec3 q){return chunk_manager.get_block_meta_world(q.x,q.y,q.z);},
                        [](Block_Types b){return get_block_props(b).is_solid;},
                        [&](glm::ivec3 q){return player.intersects_block_aabb(q.x,q.y,q.z);},
                        [&](glm::ivec3 q,Block_Types b,uint8_t meta){return chunk_manager.set_plant_block_world(q,b,meta);});
                })){
                    invalidate_chunk_and_neighbors(p.x,p.y,p.z,chunk_manager,renderer);
                    m_sound_event=Block_Sound_Event{p,Snow_Layers::block};
                    m_action_cooldown=k_action_delay;
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Snow Layers] Stacked");
                }
                return;
            }
        }
        if(m_crop_manager){
            using B=Block_Types;
            const glm::ivec3 p(m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z);
            const glm::ivec3 place(m_current_hit.place_x,m_current_hit.place_y,m_current_hit.place_z);
            const auto held=inventory.get_selected_block();
            if(held==B::Sugar_Cane&&place==p+glm::ivec3(0,1,0)&&
               (m_current_hit.block_type==B::Reed||Reed_Rules::soil(m_current_hit.block_type))){
                if(!player.intersects_block_aabb(place.x,place.y,place.z)&&
                   inventory.use_selected_after_commit(held,[&]{return m_crop_manager->plant_reed_world(place,chunk_manager);})){
                    invalidate_chunk_and_neighbors(place.x,place.y,place.z,chunk_manager,renderer);
                    m_sound_event=Block_Sound_Event{place,B::Reed};
                    m_action_cooldown=k_action_delay;
                }
                return;
            }
            if(sneak_place&&held==B::Chorus_Fruit&&m_current_hit.block_type==B::End_Stone&&
               place==p+glm::ivec3(0,1,0)){
                if(!player.intersects_block_aabb(place.x,place.y,place.z)&&
                   inventory.use_selected_after_commit(held,[&]{return m_crop_manager->plant_chorus_world(place,chunk_manager);})){
                    invalidate_chunk_and_neighbors(place.x,place.y,place.z,chunk_manager,renderer);
                    m_sound_event=Block_Sound_Event{place,B::Chorus_Plant};
                    m_action_cooldown=k_action_delay;
                }
                return;
            }
            if(held==B::Air&&m_current_hit.block_type==B::Chorus_Plant&&
               Chorus_Cultivation::is_crown(chunk_manager.get_block_meta_world(p.x,p.y,p.z))){
                std::function<void()> drop;
                if(items.prepare_mob_drop(glm::vec3(p)+glm::vec3(.5f),{B::Chorus_Fruit,1},drop)&&
                   m_crop_manager->harvest_chorus_world(p,chunk_manager)){
                    drop();
                    invalidate_chunk_and_neighbors(p.x,p.y,p.z,chunk_manager,renderer);
                    m_sound_event=Block_Sound_Event{p,B::Chorus_Plant};
                    m_action_cooldown=k_action_delay;
                }
                return;
            }
        }
        if(!sneak_place&&m_current_hit.block_type==Flower_Pot::block){
            const auto held=inventory.get_selected_block();
            const auto code=Flower_Pot::encode(held);
            if(code||held==Block_Types::Air){
                const glm::ivec3 p(m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z);
                const auto meta=chunk_manager.get_block_meta_world(p.x,p.y,p.z);
                const auto plant=Flower_Pot::decode(meta);
                const auto edit=[&](uint8_t next){
                    return chunk_manager.get_block_world(p.x,p.y,p.z)==Flower_Pot::block&&
                        chunk_manager.set_plant_block_world(p,Flower_Pot::block,next);
                };
                bool committed=false;
                try {
                    if(held==Block_Types::Air&&plant!=Block_Types::Air){
                        // The selected slot is empty. The owner-thread edit does
                        // not reenter inventory; the click swaps in the prepared stack.
                        Item_Stack recovered{plant,1};
                        committed=edit(0);
                        if(committed&&survival)inventory.click_external_cursor(
                            size_t(inventory.get_selected_grid_index()),recovered,false);
                    }else if(code&&!meta){
                        // The block stores the species, not an anvil name.
                        if(!survival||inventory.get_selected_stack().custom_name.empty())
                            committed=inventory.use_selected_after_commit(held,[&]{return edit(code);});
                    }
                }catch(const std::bad_alloc&){}
                if(committed){
                    m_action_cooldown=k_action_delay;
                    m_sound_event=Block_Sound_Event{p,Flower_Pot::block};
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(code?"[Flower Pot] Planted":"[Flower Pot] Retrieved");
                }
                return;
            }
        }
        if(m_place_block==Block_Types::Shears&&m_current_hit.block_type==Block_Types::Pumpkin){
            using B=Block_Types;
            const glm::ivec3 p(m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z);
            const auto c=chunk_manager.get_chunk_coords_for_world(p.x,p.y,p.z);
            if(!chunk_manager.is_chunk_loaded(c.x,c.y,c.z)||chunk_manager.get_block_world(p.x,p.y,p.z)!=B::Pumpkin)return;
            const auto held=inventory.get_selected_stack();
            if(survival&&(!inventory.has_selected_resource(B::Shears)||held.damage>=effective_max_durability(held)))return;
            const auto direction=Gourd_Carving::facing(m_current_hit.place_x-p.x,m_current_hit.place_z-p.z,look_direction.x,look_direction.z);
            std::function<void()> publish;
            try {
                if(Gourd_Carving::carve(survival,
                    [&]{return items.prepare_mob_drop(glm::vec3(p)+glm::vec3(.5f,.85f,.5f),
                        {B::Pumpkin_Seeds,Gourd_Carving::seed_count},publish);},
                    [&]{return chunk_manager.set_plant_block_world(p,B::Carved_Pumpkin,direction);},
                    [&]{publish();},[&]{inventory.damage_selected_tool(1);})) {
                    m_sound_event=Block_Sound_Event{p,B::Carved_Pumpkin};
                    m_action_cooldown=k_action_delay;
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Pumpkin] Carved");
                }
            } catch(const std::bad_alloc&){}
            return;
        }
        if(!sneak_place&&m_current_hit.block_type==Block_Types::Scribe_Shelf){
            const glm::ivec3 pos{m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z};
            const glm::ivec3 place{m_current_hit.place_x,m_current_hit.place_y,m_current_hit.place_z};
            const auto hit=eye_position+glm::normalize(look_direction)*m_current_hit.distance;
            const int index=Book_Shelf::slot(place-pos,hit-glm::vec3(pos));
            auto* shelf=chunk_manager.get_block_entity(pos.x,pos.y,pos.z);
            if(index<0||!shelf||shelf->type!=Block_Entity_Type::Scribe_Shelf||shelf->slots.size()!=6)return;
            auto& slot=shelf->slots[index];
            const auto old=chunk_manager.get_block_meta_world(pos.x,pos.y,pos.z);
            const auto mark=[&]{return chunk_manager.set_block_meta_world(pos.x,pos.y,pos.z,Book_Shelf::changed(old,index));};
            if(slot.is_empty()){
                auto stack=inventory.get_hotbar_slot(size_t(inventory.get_selected_index()));
                if(!Book_Shelf::accepts(stack))return;
                stack.count=1;
                if(!inventory.use_selected_after_commit(stack.type,[&]{
                    if(!mark())return false;
                    slot=std::move(stack);return true;
                }))return;
            }else{
                if(!inventory.try_add_stack_exact(slot))return;
                slot={};mark();
            }
            m_sound_event=Block_Sound_Event{pos,Block_Types::Scribe_Shelf};
            m_action_cooldown=k_action_delay;
            return;
        }
        if (!sneak_place && (m_current_hit.block_type==Block_Types::Anchor_Vault ||
            (m_current_hit.block_type!=Block_Types::Dungeon_Spawner&&block_entity_type_for(m_current_hit.block_type)!=Block_Entity_Type::None))) {
            if(m_current_hit.block_type==Block_Types::Hopper) chunk_manager.ensure_hopper({m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z});
            m_container_open_request = glm::ivec3(
                m_current_hit.block_x, m_current_hit.block_y, m_current_hit.block_z);
            m_action_cooldown = k_action_delay;
            m_current_hit.hit = false;
            return;
        }

        // An empty hand toggles an isolated floor wire; a held block still
        // uses the usual placement path. Sneaking never toggles the wire.
        const bool tweak_wire=!sneak_place&&m_place_block==Block_Types::Air&&
            m_current_hit.block_type==Block_Types::Copper_Wire;
        if (tweak_wire||(Logic_Manager::is_interactable(m_current_hit.block_type)&&
            (!sneak_place||(m_current_hit.block_type!=Block_Types::Copper_Resonator&&m_current_hit.block_type!=Block_Types::Bell)))) {
            m_copper_logic_interact = glm::ivec3(m_current_hit.block_x, m_current_hit.block_y, m_current_hit.block_z);
            m_action_cooldown = k_action_delay;
            m_current_hit.hit = false;
            return;
        }

        // The bed interaction must win over block placement and item use.
        if (Bed_Mechanics::is_bed(m_current_hit.block_type)) {
            m_bed_sleep_request=glm::ivec3(m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z);
            m_action_cooldown=k_action_delay;
            m_current_hit.hit=false;
            return;
        }

        // Двери, калитки и люки переключаются по ПКМ: bit 2 of meta = open.
        // Для дверей переключаются обе половины атомарно по отношению к их сохранённым координатам.
        const Block_Shape clicked_shape = get_block_props(m_current_hit.block_type).shape;
        if (clicked_shape == Block_Shape::Door || clicked_shape == Block_Shape::FenceGate ||
            clicked_shape == Block_Shape::Trapdoor) {
            if(!Copper_Gates::manually_openable(m_current_hit.block_type))return;
            const glm::ivec3 at(m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z);
            const uint8_t meta = chunk_manager.get_block_meta_world(at.x,at.y,at.z);
            if (!furniture_companion_resident(at,m_current_hit.block_type,meta,chunk_manager)) return;
            const uint8_t new_meta = static_cast<uint8_t>(meta ^ 4u);
            bool paired=false, accepted=false;
            if (clicked_shape==Block_Shape::Door) {
                const glm::ivec3 other=at+glm::ivec3(0,(meta&8u)?-1:1,0);
                if (other.y>=Config::world_min_y && other.y<=Config::world_max_y &&
                    chunk_manager.get_block_world(other.x,other.y,other.z)==m_current_hit.block_type) {
                    const uint8_t om=chunk_manager.get_block_meta_world(other.x,other.y,other.z);
                    if (((om^meta)&8u)!=0u) {
                        paired=true;
                        accepted=chunk_manager.set_block_pair_world(at,other,m_current_hit.block_type,new_meta,
                            static_cast<uint8_t>((om&~4u)|(new_meta&4u)));
                    }
                }
            }
            if (!paired) accepted=chunk_manager.set_block_world(at.x,at.y,at.z,m_current_hit.block_type,new_meta);
            if (accepted) {
                invalidate_chunk_and_neighbors(at.x,at.y,at.z,chunk_manager,renderer);
                m_sound_event=Block_Sound_Event{at,m_current_hit.block_type,true};
                m_action_cooldown=k_action_delay;
            }
            return;
        }

        // --- Земледелие -----------------------------------------------------------------------
        {
            const Block_Properties& held_props = get_block_props(m_place_block);
            const glm::ivec3 target(m_current_hit.block_x, m_current_hit.block_y, m_current_hit.block_z);
            const glm::ivec3 above = target + glm::ivec3(0, 1, 0);
            if (m_current_hit.block_type == Block_Types::Composter && m_crop_manager) {
                const auto c=chunk_manager.get_chunk_coords_for_world(target.x,target.y,target.z);
                if (!chunk_manager.is_chunk_loaded(c.x,c.y,c.z) ||
                    chunk_manager.get_block_world(target.x,target.y,target.z)!=Block_Types::Composter) return;
                const auto level=Farming_Rules::composter_level(chunk_manager.get_block_meta_world(target.x,target.y,target.z));
                const auto outcome=Farming_Interaction::compost(level,m_place_block,inventory,items,target,[&]{
                    return m_crop_manager->use_composter(target,m_place_block,chunk_manager);
                });
                if (outcome != Crop_Manager::Compost_Result::Ignored) {
                    m_sound_event=Block_Sound_Event{target,Block_Types::Composter};
                    m_action_cooldown=k_action_delay;
                }
                return;
            }
            const bool top_face = m_current_hit.place_x == above.x && m_current_hit.place_y == above.y &&
                                  m_current_hit.place_z == above.z;
            if(m_place_block==Block_Types::Bone_Meal&&Sapling_Manager::is_sapling(m_current_hit.block_type)){
                if(m_sapling_manager&&inventory.use_selected_after_commit(m_place_block,[&]{
                    return m_sapling_manager->fertilize(target,chunk_manager);
                })){
                    m_sound_event=Block_Sound_Event{target,m_current_hit.block_type};m_action_cooldown=k_action_delay;
                }
                return;
            }
            if(m_place_block==Block_Types::Cocoa_Beans&&m_crop_manager){
                const glm::ivec3 spot(m_current_hit.place_x,m_current_hit.place_y,m_current_hit.place_z);
                if(m_current_hit.block_type==Block_Types::Jungle_Log&&!player.intersects_block_aabb(spot.x,spot.y,spot.z)&&
                   inventory.use_selected_after_commit(m_place_block,[&]{return m_crop_manager->plant_cocoa_world(spot,target,chunk_manager);})){
                    m_sound_event=Block_Sound_Event{spot,chunk_manager.get_block_world(spot.x,spot.y,spot.z)};
                    invalidate_chunk_and_neighbors(spot.x,spot.y,spot.z,chunk_manager,renderer);
                    m_action_cooldown=k_action_delay;
                }
                return;
            }
            if (m_place_block == Block_Types::Bone_Meal) {
                const auto plan=Double_Flower::fertilizer_plan(target,m_current_hit.block_type,[&](glm::ivec3 q)->std::optional<Block_Types>{
                    const auto c=chunk_manager.get_chunk_coords_for_world(q.x,q.y,q.z);
                    if(!chunk_manager.is_chunk_loaded(c.x,c.y,c.z))return {};
                    return chunk_manager.get_block_world(q.x,q.y,q.z);
                });
                using Flower_Action=Double_Flower::Fertilizer_Action;
                if(plan.action!=Flower_Action::Not_Applicable){
                    if(plan.action==Flower_Action::Grow&&inventory.use_selected_after_commit(m_place_block,[&]{
                        std::vector<glm::ivec3> changed;
                        return chunk_manager.set_structure_blocks_world({{plan.base,plan.lower},
                            {plan.base+glm::ivec3(0,1,0),Double_Flower::other(plan.lower)}},changed);
                    })){
                        m_sound_event=Block_Sound_Event{target,plan.lower};m_action_cooldown=k_action_delay;
                    }else if(plan.action==Flower_Action::Duplicate&&inventory.use_selected_after_commit(m_place_block,[&]{
                        std::function<void()> publish;
                        if(!items.prepare_mob_drop(glm::vec3(target)+glm::vec3(.5f),{plan.lower,1},publish))return false;
                        publish();return true;
                    })){
                        m_sound_event=Block_Sound_Event{target,m_current_hit.block_type};m_action_cooldown=k_action_delay;
                    }
                    return;
                }

                if(Mushroom_Growth::small(m_current_hit.block_type)){
                    if(inventory.use_selected_after_commit(m_place_block,[&]{
                        return Mushroom_Growth::grow(chunk_manager,target,[&](glm::ivec3 q){return player.intersects_block_aabb(q.x,q.y,q.z);});
                    })){
                        m_sound_event=Block_Sound_Event{target,m_current_hit.block_type};
                        m_action_cooldown=k_action_delay;
                    }
                    return;
                }
                if(m_current_hit.block_type==Block_Types::Kelp){
                    // Treat the clicked tip as a cutting. The ordinary placement transaction
                    // insists on a resident water voxel and carries its exact fluid level.
                    if(inventory.use_selected_after_commit(m_place_block,[&]{
                        return chunk_manager.place_player_block_world(above,Block_Types::Kelp,0);
                    })){
                        m_sound_event=Block_Sound_Event{above,Block_Types::Kelp};
                        m_action_cooldown=k_action_delay;
                    }
                    return;
                }
                if (m_current_hit.block_type == Block_Types::Grass) {
                    if (top_face && inventory.use_selected_after_commit(m_place_block,[&] {
                        return Grass_Bonemeal::grow(chunk_manager,target)==Grass_Bonemeal::Result::Grew;
                    })) {
                        m_sound_event=Block_Sound_Event{target,Block_Types::Grass};
                        m_action_cooldown=k_action_delay;
                    }
                    return;
                }
                const glm::ivec3 crop = Crop_Manager::is_farmland(m_current_hit.block_type) ? above : target;
                if (m_crop_manager && inventory.use_selected_after_commit(m_place_block,[&]{
                    return m_crop_manager->fertilize(crop,chunk_manager);
                })) {
                    invalidate_chunk_and_neighbors(crop.x,crop.y,crop.z,chunk_manager,renderer);
                    m_sound_event=Block_Sound_Event{crop,chunk_manager.get_block_world(crop.x,crop.y,crop.z)};
                    m_action_cooldown=k_action_delay;
                }
                return;
            }
            // Only farming actions need the overhead cell. Missing data must not
            // be interpreted as air (especially at a vertical chunk boundary).
            const bool above_resident = above.y<=Config::world_max_y && [&]{
                const auto c=chunk_manager.get_chunk_coords_for_world(above.x,above.y,above.z);
                return chunk_manager.is_chunk_loaded(c.x,c.y,c.z);
            }();
            const Block_Types above_block = above_resident ? chunk_manager.get_block_world(above.x, above.y, above.z) : Block_Types::Air;
            const bool above_free = above_resident && (above_block == Block_Types::Air ||
                                    (!get_block_props(above_block).is_solid &&
                                     get_block_props(above_block).state != Block_State::Liquid &&
                                     !Crop_Manager::is_crop_block(above_block) &&
                                     !Sapling_Manager::is_sapling(above_block)));

            // Лопата утрамбовывает верх травяного блока, только если он открыт.
            if(held_props.tool_type==Tool_Type::Shovel&&m_current_hit.block_type==Block_Types::Grass){
                if(!top_face||!above_resident||above_block!=Block_Types::Air)return;
                const auto ground=chunk_manager.get_chunk_coords_for_world(target.x,target.y,target.z);
                if(!chunk_manager.is_chunk_loaded(ground.x,ground.y,ground.z)||
                   chunk_manager.get_block_world(target.x,target.y,target.z)!=Block_Types::Grass||
                   (survival&&!inventory.has_selected_resource(m_place_block)))return;
                if(chunk_manager.set_plant_block_world(target,Block_Types::Tamped_Path,0)){
                    if(survival) inventory.damage_selected_tool(1);
                    m_sound_event=Block_Sound_Event{target,Block_Types::Tamped_Path};
                    m_action_cooldown=k_action_delay;
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Path] Tamped");
                }
                return;
            }

            // Coarse ground first loosens to Dirt; a second normal hoe
            // interaction may till it as usual. No wear on an invalid edit.
            if(held_props.tool_type==Tool_Type::Hoe&&m_current_hit.block_type==Soil_Blocks::coarse_dirt){
                if(!top_face||!above_resident||above_block!=Block_Types::Air||
                   (survival&&!inventory.has_selected_resource(m_place_block)))return;
                if(Coarse_Dirt::till(chunk_manager,target)){
                    if(survival)inventory.damage_selected_tool(1);
                    m_sound_event=Block_Sound_Event{target,Block_Types::Dirt};
                    m_action_cooldown=k_action_delay;
                }
                return;
            }

            // Мотыга: трава/земля -> грядка.
            if (held_props.tool_type == Tool_Type::Hoe &&
                (m_current_hit.block_type == Block_Types::Grass || m_current_hit.block_type == Block_Types::Dirt) &&
                above_free) {
                const Block_Types farmland = Crop_Manager::has_water_nearby(chunk_manager, target)
                    ? Block_Types::Farmland_Wet : Block_Types::Farmland;
                if (survival && !inventory.has_selected_resource(m_place_block)) return;
                const auto c=chunk_manager.get_chunk_coords_for_world(target.x,target.y,target.z);
                if (!chunk_manager.is_chunk_loaded(c.x,c.y,c.z) ||
                    chunk_manager.get_block_world(target.x,target.y,target.z)!=m_current_hit.block_type) return;
                if (m_crop_manager && m_crop_manager->till_world(target,farmland,chunk_manager,above_block!=Block_Types::Air)) {
                    if (survival) inventory.damage_selected_tool(1);
                    invalidate_chunk_and_neighbors(target.x, target.y, target.z, chunk_manager, renderer);
                    m_sound_event=Block_Sound_Event{target,farmland};
                    m_action_cooldown = k_action_delay;
                }
                return;
            }

            // Семена / морковь: посадка на грядку сверху.
            const auto seed=Crop_Manager::seed_kind(m_place_block);
            if (seed && m_crop_manager && Crop_Manager::accepts_player_soil(*seed,m_current_hit.block_type)) {
                if (top_face && above_free && !player.intersects_block_aabb(above.x, above.y, above.z) &&
                    (*seed==Crop_Kind::Nether_Wart||Farming_Rules::can_plant(chunk_manager.get_packed_light_world(above.x,above.y,above.z)))) {
                    const Crop_Kind kind=*seed;
                    if (inventory.use_selected_after_commit(m_place_block,[&]{
                        return m_crop_manager->plant_world(above,kind,chunk_manager);
                    })) {
                        m_sound_event=Block_Sound_Event{above,Crop_Manager::crop_block(kind,0)};
                        invalidate_chunk_and_neighbors(above.x, above.y, above.z, chunk_manager, renderer);
                        m_action_cooldown = k_action_delay;
                    }
                }
                return;
            }
        }

        // Offhand torches are a fallback, after primary use, entity targeting,
        // containers, mechanisms and crop interactions have had first refusal.
        // Never swap the action slot: left-click wear still belongs to the tool.
        const auto hand_tool=get_block_props(m_place_block).tool_type;
        const bool fallback_torch=inventory.offhand().type==Block_Types::Torch&&
            (m_place_block==Block_Types::Air||hand_tool==Tool_Type::Pickaxe||hand_tool==Tool_Type::Sword);
        if(fallback_torch){
            const glm::ivec3 at{m_current_hit.place_x,m_current_hit.place_y,m_current_hit.place_z};
            const glm::ivec3 support{m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z};
            const int mount_meta=Torch_Mount::placed(support-at);
            const auto c=chunk_manager.get_chunk_coords_for_world(at.x,at.y,at.z);
            const auto sc=chunk_manager.get_chunk_coords_for_world(support.x,support.y,support.z);
            const auto range=eye_position-glm::vec3(at);
            if(mount_meta<0||
               at.y<Config::world_min_y||at.y>Config::world_max_y||
               !chunk_manager.is_chunk_loaded(c.x,c.y,c.z)||!chunk_manager.is_chunk_loaded(sc.x,sc.y,sc.z)||
               glm::dot(range,range)<=1.75f*1.75f||player.intersects_block_aabb(at.x,at.y,at.z))return;
            const auto& mount=get_block_props(chunk_manager.get_block_world(support.x,support.y,support.z));
            if(!mount.is_solid||mount.shape!=Block_Shape::None||
               chunk_manager.get_block_world(at.x,at.y,at.z)!=Block_Types::Air)return;
            if(!inventory.use_offhand_after_commit(Block_Types::Torch,[&]{
                return chunk_manager.place_player_block_world(at,Block_Types::Torch,uint8_t(mount_meta));
            }))return;
            m_sound_event=Block_Sound_Event{at,Block_Types::Torch,false,true};
            invalidate_chunk_and_neighbors(at.x,at.y,at.z,chunk_manager,renderer);
            m_action_cooldown=k_action_delay;
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Offhand] Torch placed");
            return;
        }

        // Предметы (мясо, уголь) — не блоки: в мир они не ставятся.
        if (m_place_block == Block_Types::Air || m_place_block == Block_Types::Nether_Portal ||
            m_place_block == Block_Types::End_Portal || m_place_block == Block_Types::Fire ||
            get_block_props(m_place_block).is_item) {
            if(unused_secondary_click&&!left_held)*unused_secondary_click=true;
            return;
        }

        // Саженец ели ставится только сверху на землю или дёрн.
        if (Sapling_Manager::is_sapling(m_place_block)) {
            const bool on_top = m_current_hit.place_x == m_current_hit.block_x &&
                                m_current_hit.place_y == m_current_hit.block_y + 1 &&
                                m_current_hit.place_z == m_current_hit.block_z;
            if (!on_top || !Sapling_Manager::can_grow_on(m_current_hit.block_type)) {
                return;
            }
        }

        const glm::vec3 place_pos(
            static_cast<float>(m_current_hit.place_x),
            static_cast<float>(m_current_hit.place_y),
            static_cast<float>(m_current_hit.place_z)
        );

        const float dx = eye_position.x - place_pos.x;
        const float dy = eye_position.y - place_pos.y;
        const float dz = eye_position.z - place_pos.z;
        const float dist_sq = dx * dx + dy * dy + dz * dz;

        if (dist_sq > 1.75f * 1.75f &&
            !player.intersects_block_aabb(
                m_current_hit.place_x, m_current_hit.place_y, m_current_hit.place_z)) {
            // Survival: нечего ставить — пустой/несовпадающий слот хотбара.
            if (survival && !inventory.has_selected_resource(m_place_block)) {
                return;
            }
            // Метаданные при постановке: бревно ложится вдоль оси грани, на которую его
            // поставили (на бок соседнего блока -> ствол горизонтально), а печь/сундук/верстак
            // разворачиваются лицом к игроку.
            uint8_t placed_meta = 0;
            const Block_Properties& place_props = get_block_props(m_place_block);
            if (place_props.orientation == Block_Orientation::Axis) {
                const int nx = m_current_hit.place_x - m_current_hit.block_x;
                const int nz = m_current_hit.place_z - m_current_hit.block_z;
                if (nx != 0)      placed_meta = Block_Meta::axis_x;
                else if (nz != 0) placed_meta = Block_Meta::axis_z;
                else              placed_meta = Block_Meta::axis_y;
            } else if (place_props.orientation == Block_Orientation::Facing || place_props.orientation == Block_Orientation::Pattern) {
                const float to_player_x = eye_position.x - (place_pos.x + 0.5f);
                const float to_player_z = eye_position.z - (place_pos.z + 0.5f);
                if (std::abs(to_player_x) > std::abs(to_player_z)) {
                    placed_meta = to_player_x > 0.0f ? Block_Meta::facing_east : Block_Meta::facing_west;
                } else {
                    placed_meta = to_player_z > 0.0f ? Block_Meta::facing_south : Block_Meta::facing_north;
                }
                // Ступеньки: высокая сторона — от игрока (по ней идут вверх, к игроку — вниз).
                if (place_props.shape == Block_Shape::Stairs) {
                    placed_meta = opposite_facing(placed_meta);
                }
            }

            if (Half_Block::supported(place_props.shape)) {
                const int face_y = m_current_hit.place_y - m_current_hit.block_y;
                const float hit_y = eye_position.y + glm::normalize(look_direction).y * m_current_hit.distance;
                placed_meta |= Half_Block::placement(face_y, hit_y - float(m_current_hit.block_y));
            }

            if(place_props.shape==Block_Shape::Banner||place_props.shape==Block_Shape::TrophyHead){
                const glm::ivec3 normal(m_current_hit.place_x-m_current_hit.block_x,
                                        m_current_hit.place_y-m_current_hit.block_y,
                                        m_current_hit.place_z-m_current_hit.block_z);
                const auto& support=get_block_props(m_current_hit.block_type);
                const float x=eye_position.x-(place_pos.x+.5f),z=eye_position.z-(place_pos.z+.5f);
                const uint8_t facing=std::abs(x)>std::abs(z)?(x>0.f?1u:3u):(z>0.f?2u:0u);
                const bool full_support=support.is_solid&&support.shape==Block_Shape::None;
                const auto mount=place_props.shape==Block_Shape::TrophyHead
                    ?Trophy_Head::attach(normal,facing,full_support)
                    :Banner_Rules::attach(normal,facing,full_support);
                if(!mount)return;
                placed_meta=*mount;
            }

            // Bed foot faces towards its pillow, away from the placer.
            if (place_props.shape == Block_Shape::Bed)
                placed_meta=opposite_facing(placed_meta);

            // Тонкие напольные формы должны иметь опору снизу, а лестница крепится
            // строго к боковой грани твёрдого блока (meta задаёт грань крепления).
            if (place_props.shape == Block_Shape::Ladder) {
                const int sx = m_current_hit.block_x - m_current_hit.place_x;
                const int sy = m_current_hit.block_y - m_current_hit.place_y;
                const int sz = m_current_hit.block_z - m_current_hit.place_z;
                if(m_place_block==Wall_Vine::block&&m_current_hit.block_type==Wall_Vine::block&&
                   sy==1&&sx==0&&sz==0)
                    placed_meta=chunk_manager.get_block_meta_world(m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z)&3u;
                else {
                    if (sy != 0 || (std::abs(sx) + std::abs(sz)) != 1 ||
                        !Ladder_Mount::supports(m_current_hit.block_type)) return;
                    if (sx != 0) placed_meta = sx > 0 ? Block_Meta::facing_east : Block_Meta::facing_west;
                    else placed_meta = sz > 0 ? Block_Meta::facing_south : Block_Meta::facing_north;
                }
            }
            if (place_props.shape == Block_Shape::PressurePlate || place_props.shape == Block_Shape::Carpet ||
                place_props.shape == Block_Shape::Rail || place_props.shape == Block_Shape::SnowLayer ||
                place_props.shape==Block_Shape::Cake) {
                if (m_current_hit.place_y != m_current_hit.block_y + 1 ||
                    !get_block_props(m_current_hit.block_type).is_solid) return;
            }

            if(m_place_block==Block_Types::Torch){
                const glm::ivec3 on{m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z};
                const auto& mount=get_block_props(m_current_hit.block_type);
                const int tag=Torch_Mount::placed(on-glm::ivec3(place_pos));
                if(tag<0||!mount.is_solid||mount.shape!=Block_Shape::None)return;
                placed_meta=uint8_t(tag);
            }

            // Медная логика: рычаг/кнопка/зажиматель — на грань опоры, повторитель — выходом от игрока,
            // провод — на твёрдую опору снизу. Без опоры не ставится (см. Logic_Manager::placement).
            const bool is_copper_logic_node = Logic_Manager::is_node(m_place_block);
            if (is_copper_logic_node) {
                const float to_player_x = eye_position.x - (place_pos.x + 0.5f);
                const float to_player_z = eye_position.z - (place_pos.z + 0.5f);
                uint8_t toward_player = Block_Meta::facing_north;
                if (std::abs(to_player_x) > std::abs(to_player_z)) {
                    toward_player = to_player_x > 0.0f ? Block_Meta::facing_east : Block_Meta::facing_west;
                } else {
                    toward_player = to_player_z > 0.0f ? Block_Meta::facing_south : Block_Meta::facing_north;
                }
                uint8_t facing=opposite_facing(toward_player);
                const bool six_way=Copper_Automation::actuator(m_place_block)||m_place_block==Block_Types::Piston||m_place_block==Block_Types::Sticky_Piston||m_place_block==Block_Types::Observer;
                if(six_way){
                    facing=m_place_block==Block_Types::Observer?opposite_facing(toward_player):toward_player;
                    const float dy=eye_position.y-(place_pos.y+.5f);
                    if(std::abs(dy)>std::max(std::abs(to_player_x),std::abs(to_player_z)))
                        facing=m_place_block==Block_Types::Observer?(dy>0?5u:4u):(dy>0?4u:5u);
                }
                auto world = make_chunk_world(chunk_manager);
                uint8_t node_meta = 0;
                if (!Logic_Manager::placement(
                        m_place_block, world,
                        glm::ivec3(m_current_hit.place_x, m_current_hit.place_y, m_current_hit.place_z),
                        glm::ivec3(m_current_hit.block_x, m_current_hit.block_y, m_current_hit.block_z),
                        facing, node_meta)) {
                    return;
                }
                placed_meta = node_meta;
            }

            if(m_place_block==Block_Types::Hopper) placed_meta=Hopper::direction(glm::ivec3(m_current_hit.block_x,m_current_hit.block_y,m_current_hit.block_z)-glm::ivec3(m_current_hit.place_x,m_current_hit.place_y,m_current_hit.place_z));
            const bool placing_bed = place_props.shape == Block_Shape::Bed;
            glm::ivec3 bed_head{};
            if(placing_bed){
                // Beds are floor furniture: both halves require a solid support.
                if(m_current_hit.place_x!=m_current_hit.block_x||
                   m_current_hit.place_y!=m_current_hit.block_y+1||
                   m_current_hit.place_z!=m_current_hit.block_z||
                   !get_block_props(m_current_hit.block_type).is_solid)return;
                const glm::ivec3 foot(m_current_hit.place_x,m_current_hit.place_y,m_current_hit.place_z);
                bed_head=Bed_Mechanics::companion(foot,placed_meta);
                const auto head_chunk=chunk_manager.get_chunk_coords_for_world(bed_head.x,bed_head.y,bed_head.z);
                const auto support_chunk=chunk_manager.get_chunk_coords_for_world(bed_head.x,bed_head.y-1,bed_head.z);
                if(foot.y<=Config::world_min_y||!chunk_manager.is_chunk_loaded(head_chunk.x,head_chunk.y,head_chunk.z)||
                   !chunk_manager.is_chunk_loaded(support_chunk.x,support_chunk.y,support_chunk.z)||
                   chunk_manager.get_block_world(bed_head.x,bed_head.y,bed_head.z)!=Block_Types::Air||
                   !get_block_props(chunk_manager.get_block_world(bed_head.x,bed_head.y-1,bed_head.z)).is_solid||
                   player.intersects_block_aabb(bed_head.x,bed_head.y,bed_head.z)) return;
            }
            const bool placing_door = place_props.shape == Block_Shape::Door;
            if (placing_bed || placing_door) {
                const auto base_chunk = chunk_manager.get_chunk_coords_for_world(
                    m_current_hit.place_x,m_current_hit.place_y,m_current_hit.place_z);
                if (!chunk_manager.is_chunk_loaded(base_chunk.x,base_chunk.y,base_chunk.z)) return;
            }
            if (placing_door) {
                const int upper_y = m_current_hit.place_y + 1;
                const auto upper_chunk = chunk_manager.get_chunk_coords_for_world(
                    m_current_hit.place_x,upper_y,m_current_hit.place_z);
                if (upper_y > Config::world_max_y ||
                    !chunk_manager.is_chunk_loaded(upper_chunk.x,upper_chunk.y,upper_chunk.z) ||
                    chunk_manager.get_block_world(m_current_hit.place_x,upper_y,m_current_hit.place_z) != Block_Types::Air ||
                    player.intersects_block_aabb(m_current_hit.place_x, upper_y, m_current_hit.place_z)) {
                    return;
                }
            }
            const glm::ivec3 base{m_current_hit.place_x,m_current_hit.place_y,m_current_hit.place_z};
            // A ray can pass through the empty part of a door's cell and find
            // a backing block. Its adjacent cell is not free for placement.
            const auto base_chunk=chunk_manager.get_chunk_coords_for_world(base.x,base.y,base.z);
            if(!chunk_manager.is_chunk_loaded(base_chunk.x,base_chunk.y,base_chunk.z))return;
            const auto existing=chunk_manager.get_block_world(base.x,base.y,base.z);
            const auto original_shape=get_block_props(existing).shape;
            if(original_shape==Block_Shape::Door||original_shape==Block_Shape::Bed||Double_Flower::part(existing)){
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Furniture] Placement blocked: occupied pair cell");
                return;
            }
            if(placing_door&&(base.y<=Config::world_min_y||
               m_current_hit.block_x!=base.x||m_current_hit.block_y+1!=base.y||m_current_hit.block_z!=base.z||
               !get_block_props(m_current_hit.block_type).is_solid||
               get_block_props(m_current_hit.block_type).shape!=Block_Shape::None))return;
            // Only a successful primary world commit can spend the selected item.
            // All these setters recover secondary effects instead of throwing
            // after the primary commit. No other inventory is consulted.
            if(m_place_block==Block_Types::Rift_Coffer){
                if(!inventory.place_selected_coffer([&](const Item_Stack& item){return chunk_manager.place_coffer_world(base,item);}))return;
                m_sound_event=Block_Sound_Event{base,m_place_block,false,true};
                m_action_cooldown=k_action_delay;
                return;
            }
            if (!inventory.use_selected_after_commit(m_place_block,[&]() -> bool {
                if(m_place_block==Block_Types::Carved_Pumpkin&&assemble_golem)
                    if(const auto result=assemble_golem(base);result.has_value())return *result;
                if (placing_bed || placing_door) {
                    const glm::ivec3 other=placing_bed?bed_head:base+glm::ivec3(0,1,0);
                    const uint8_t other_meta=static_cast<uint8_t>(placed_meta|(placing_bed?Bed_Mechanics::kHead:8u));
                    if (chunk_manager.get_block_world(base.x,base.y,base.z)==m_place_block) return false;
                    return chunk_manager.set_block_pair_world(base,other,m_place_block,placed_meta,other_meta);
                }
                if(Mushroom_Growth::small(m_place_block))return Mushroom_Spread::plant(chunk_manager,base,m_place_block);
                if(m_place_block==Block_Types::Cactus)return m_crop_manager&&m_crop_manager->plant_cactus_world(base,chunk_manager);
                if (Sapling_Manager::is_sapling(m_place_block))
                    return m_sapling_manager && m_sapling_manager->plant_world(base,m_place_block,chunk_manager);
                if (m_place_block==Block_Types::Farmland || m_place_block==Block_Types::Farmland_Wet)
                    return m_crop_manager && m_crop_manager->till_world(base,m_place_block,chunk_manager,false);
                const bool retain_source=Waterlogged::supports(place_props.shape)&&existing==Block_Types::Water&&
                    chunk_manager.get_block_meta_world(base.x,base.y,base.z)==0;
                const auto final_meta=retain_source?Waterlogged::fill(placed_meta):placed_meta;
                if(logic&&m_place_block==Block_Types::Repeater){
                    const auto world=make_chunk_world(chunk_manager);
                    return logic->apply_player_repeater_edit(world,base,final_meta,[&]{
                        return chunk_manager.place_player_block_world(base,m_place_block,final_meta);
                    });
                }
                return chunk_manager.place_player_block_world(base,m_place_block,final_meta);
            })) return;
            m_sound_event=Block_Sound_Event{base,m_place_block,false,true};
            if (is_copper_logic_node) m_copper_logic_placed = base;
            invalidate_chunk_and_neighbors(
                m_current_hit.place_x, m_current_hit.place_y, m_current_hit.place_z,
                chunk_manager, renderer);
            m_action_cooldown = k_action_delay;
        }
    }
}
