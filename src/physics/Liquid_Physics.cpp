#include "world/logic/Cauldron_Quench.h"
#include "world/blocks/Glass_Panes.h"
#include "utils/configs/Config_Physics.h"
#include "physics/Liquid_Physics.h"
#include "entities/effects/Environment_Damage.h"

#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Types.h"
#include "world/blocks/Block_Shapes.h"
#include "world/fluids/Waterlogged.h"
#include "world/enchanting/Depth_Grip.h"

#include <algorithm>
#include <cmath>

std::optional<Block_Types> Environment_Damage::resident_block(const Chunk_Manager& chunks,int x,int y,int z){
    if(y<Config::world_min_y||y>Config::world_max_y)return {};
    const auto c=chunks.get_chunk_coords_for_world(x,y,z);
    const auto* chunk=chunks.get_chunk(c.x,c.y,c.z);if(!chunk)return {};
    return chunk->get_block(x-c.x*Config::chunk_size,y-c.y*Config::chunk_height,z-c.z*Config::chunk_size);
}
int Environment_Damage::contact_box(const Chunk_Manager& chunks,glm::vec3 lo,glm::vec3 hi,const Status_Effects& effects){
    return contact_box(lo,hi,effects.has(Status_Effect::Fire_Resistance),[&](int x,int y,int z)->std::optional<Block_Types>{
        const auto type=resident_block(chunks,x,y,z);
        if(type==Cauldron_Logic::block&&Cauldron_Quench::lava_overlap(lo,hi,{x,y,z})&&
           chunks.get_block_meta_world(x,y,z)==Cauldron_Logic::lava_full)return Block_Types::Lava;
        return type;
    });
}
namespace Liquid_Physics {

    namespace {
        constexpr glm::ivec3 k_horizontal[4] = {{0, 0, -1}, {1, 0, 0}, {0, 0, 1}, {-1, 0, 0}};

        bool is_liquid(Block_Types type) {
            return get_block_props(type).state == Block_State::Liquid;
        }

        bool inside_logged(const Chunk_Manager& chunks,glm::ivec3 p,glm::vec3 local,Block_Types type) {
            const auto shape=get_block_props(type).shape;
            if(!Waterlogged::supports(shape))return false;
            auto meta=chunks.get_block_meta_world(p.x,p.y,p.z);
            if(!Waterlogged::wet(shape,meta))return false;
            meta=Waterlogged::drain(meta);
            const auto props=[&](glm::ivec3 q)->const Block_Properties&{
                return get_block_props(Environment_Damage::resident_block(chunks,q.x,q.y,q.z).value_or(Block_Types::Air));
            };
            if(shape==Block_Shape::Stairs){
                const auto d=k_horizontal[meta&3u],a=p+d,b=p-d;
                meta=stairs_effective_meta(meta,props(a).shape==Block_Shape::Stairs,
                    chunks.get_block_meta_world(a.x,a.y,a.z),props(b).shape==Block_Shape::Stairs,
                    chunks.get_block_meta_world(b.x,b.y,b.z));
            }else if(shape==Block_Shape::Fence||shape==Block_Shape::Wall||shape==Block_Shape::Pane){
                bool c[4]{};
                for(int d=0;d<4;++d){
                    const auto n=p+k_horizontal[d];
                    const auto type=Environment_Damage::resident_block(chunks,n.x,n.y,n.z).value_or(Block_Types::Air);
                    const auto& q=get_block_props(type);
                    c[d]=shapes_connect(shape,q.shape,(q.is_solid&&!q.is_transparent&&q.shape==Block_Shape::None)||
                        (shape==Block_Shape::Pane&&Glass_Panes::full_glass(type)));
                }
                meta=shape_connection_meta(shape,c[0],c[1],c[2],c[3]);
            }
            Shape_Box boxes[16];const int n=shape_boxes(shape,meta,boxes);
            for(int i=0;i<n;++i)
                if(glm::all(glm::greaterThanEqual(local,boxes[i].lo))&&glm::all(glm::lessThan(local,boxes[i].hi)))
                    return false;
            return true;
        }

        // Уровень жидкости клетки: источник и падающая вода — 8, течение — 8 - level, не жидкость — 0.
        int fluid_amount(const Chunk_Manager& chunks, int x, int y, int z) {
            const Block_Types type = Environment_Damage::resident_block(chunks,x,y,z).value_or(Block_Types::Air);
            if (!is_liquid(Waterlogged::medium(type))) return 0;
            const uint8_t meta = chunks.get_block_meta_world(x, y, z);
            if (meta & Block_Meta::fluid_falling_bit) return 8;
            const int level = meta & Block_Meta::fluid_level_mask;
            return level == 0 ? 8 : 8 - level;
        }
    }

    bool point_in_water(const Chunk_Manager& chunks,glm::vec3 at) {
        const glm::ivec3 p(glm::floor(at));
        const auto type=Environment_Damage::resident_block(chunks,p.x,p.y,p.z).value_or(Block_Types::Air);
        if(type==Lily_Pad::block)return at.y-float(p.y)<Lily_Pad::bottom;
        return Waterlogged::medium(type)==Block_Types::Water||inside_logged(chunks,p,at-glm::vec3(p),type);
    }

    namespace {
        bool below_waterline(const Chunk_Manager& chunks,glm::ivec3 p,glm::vec3 local,Block_Types type) {
            if(type==Lily_Pad::block)return local.y<Lily_Pad::bottom;
            const bool free=Waterlogged::medium(type)==Block_Types::Water;
            if (!free&&!inside_logged(chunks,p,local,type)) return false;
            const auto above=Environment_Damage::resident_block(chunks,p.x,p.y+1,p.z);
            const bool column_above=above&&Waterlogged::any_water(*above,get_block_props(*above).shape,
                                           chunks.get_block_meta_world(p.x,p.y+1,p.z));
            // Same logical waterline used by the existing eye-mining test.
            // It does not depend on rendering or on camera interpolation.
            return Depth_Grip::below_waterline(local.y,chunks.get_block_meta_world(p.x,p.y,p.z),column_above,!free);
        }
    }

    bool eye_below_mining_waterline(const Chunk_Manager& chunks,glm::vec3 eye) {
        const glm::ivec3 p(glm::floor(eye));
        const auto type=Environment_Damage::resident_block(chunks,p.x,p.y,p.z);
        return type&&below_waterline(chunks,p,eye-glm::vec3(p),*type);
    }

    bool tide_tread_water(const Chunk_Manager& chunks,const glm::vec3& feet,float height) {
        using B=Block_Types;
        const auto body=feet+glm::vec3(0,height*.5f,0), foot=feet+glm::vec3(0,.06f,0);
        const glm::ivec3 bc(glm::floor(body)),fc(glm::floor(foot));
        const auto read=[&](glm::ivec3 p){return Environment_Damage::resident_block(chunks,p.x,p.y,p.z);};
        const auto body_type=read(bc),foot_type=fc==bc?body_type:read(fc);
        if(!body_type||!foot_type||Waterlogged::medium(*body_type)==B::Lava||
            Waterlogged::medium(*foot_type)==B::Lava)return false;
        if(below_waterline(chunks,bc,body-glm::vec3(bc),*body_type))return true;
        // The old movement solver also considers the fluid gap around the
        // boots in waterlogged shapes, but not a mere puddle touching a toe.
        return fc!=bc&&Waterlogged::supports(get_block_props(*foot_type).shape)&&
            below_waterline(chunks,fc,foot-glm::vec3(fc),*foot_type);
    }

    Sample sample(const Chunk_Manager& chunks, const glm::vec3& feet, float height) {
        Sample s;
        const int x = static_cast<int>(std::floor(feet.x));
        const int z = static_cast<int>(std::floor(feet.z));
        const int body_y = static_cast<int>(std::floor(feet.y + height * 0.5f));
        const int head_y = static_cast<int>(std::floor(feet.y + height * 0.9f));

        const auto body=Environment_Damage::resident_block(chunks,x,body_y,z).value_or(Block_Types::Air);
        const auto head=Environment_Damage::resident_block(chunks,x,head_y,z);
        s.head_resident=head.has_value();
        const glm::ivec3 bc{x,body_y,z}, hc{x,head_y,z};
        const auto bp=feet+glm::vec3(0,height*.5f,0), hp=feet+glm::vec3(0,height*.9f,0);
        const bool body_logged=inside_logged(chunks,bc,bp-glm::vec3(bc),body);
        const auto foot=feet+glm::vec3(0,.06f,0);
        const glm::ivec3 fc(glm::floor(foot));
        const auto foot_type=Environment_Damage::resident_block(chunks,fc.x,fc.y,fc.z).value_or(Block_Types::Air);
        s.body_in_liquid = (body==Lily_Pad::block?point_in_water(chunks,bp):is_liquid(Waterlogged::medium(body)))||body_logged||inside_logged(chunks,fc,foot-glm::vec3(fc),foot_type);
        s.head_in_liquid = (head&&(*head==Lily_Pad::block?point_in_water(chunks,hp):Waterlogged::medium(*head)==Block_Types::Water)) ||
            (head&&inside_logged(chunks,hc,hp-glm::vec3(hc),*head));
        // Water within a shape is a still source locally.
        if (!is_liquid(Waterlogged::medium(body))||(body==Lily_Pad::block&&!point_in_water(chunks,bp))) return s;

        // Течение: тянет к соседним клеткам жидкости с меньшим уровнем (только между жидкостями).
        const int here = fluid_amount(chunks, x, body_y, z);
        glm::vec3 flow(0.0f);
        for (const glm::ivec3& d : k_horizontal) {
            const int there_amount = Waterlogged::medium(Environment_Damage::resident_block(chunks,x+d.x,body_y,z+d.z).value_or(Block_Types::Air))==Waterlogged::medium(body)
                ? fluid_amount(chunks, x + d.x, body_y, z + d.z)
                : -1;
            if (there_amount < 0) continue;
            flow += glm::vec3(static_cast<float>(d.x), 0.0f, static_cast<float>(d.z)) *
                    static_cast<float>(here - there_amount);
        }
        s.flow = flow * (Config::water_flow_speed / 8.0f);
        return s;
    }

    float swim_vertical_velocity(const Sample& s, bool can_swim, bool wants_up, float vertical_velocity, float dt,
                                 bool wants_down, bool sink_when_idle) {
        (void)s;
        // Сглаживание к целевой скорости (не резкий скачок), чтобы всплытие и погружение были плавными.
        const float blend = 1.0f - std::exp(-8.0f * dt);
        float target;
        if (wants_up) {
            // Удерживаемый прыжок даёт активный гребок; значение выше обычного прыжкового
            // ускорения воды позволяет выйти на поверхность и выпрыгнуть наружу.
            target = Config::water_swim_up_speed;
        } else if (wants_down) {
            target = Config::water_sink_speed;
        } else if (can_swim) {
            // Обычные плавающие мобы удерживают высоту; для игрока можно включить
            // лёгкое погружение, чтобы без гребков на него продолжала действовать вода.
            target = sink_when_idle ? Config::water_sink_speed * 0.35f : 0.0f;
        } else {
            target = Config::water_sink_speed;
        }
        return vertical_velocity + (target - vertical_velocity) * blend;
    }

    float horizontal_drag(const Sample& s) {
        return s.body_in_liquid ? Config::water_horizontal_drag : 1.0f;
    }

    int Breath::tick(float dt, bool head_in_liquid, float max_air) {
        return tick_with_helmet(dt, head_in_liquid, max_air, 0);
    }

    int Breath::tick_with_helmet(float dt, bool head_in_liquid, float max_air, int breath_level) {
        if (head_in_liquid) {
            const int duration_multiplier = 1 + std::clamp(breath_level, 0, 3);
            // Keep air in gauge units; only the cost of breathing changes. Buying,
            // removing or swapping a helmet must never credit air to a swimmer.
            const float spent = std::min(air * duration_multiplier, dt);
            air = std::max(0.0f, air - spent / duration_multiplier);
            if (spent < dt) air = 0.0f; // crosses the empty boundary in this tick
            dt -= spent; // unscaled real time: armor does not delay damage at zero
        } else {
            air = std::min(max_air, air + dt * Config::breath_refill_per_second);
            drown_timer = 0.0f;
            return 0;
        }
        if (air > 0.0f) {
            drown_timer = 0.0f;
            return 0;
        }
        drown_timer += dt;
        int events = 0;
        while (drown_timer >= Config::drown_damage_interval) {
            drown_timer -= Config::drown_damage_interval;
            ++events;
        }
        return events;
    }

} // namespace Liquid_Physics
