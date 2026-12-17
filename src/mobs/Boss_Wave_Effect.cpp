#include "mobs/Boss_Wave_Effect.h"
#include "entities/effects/Environment_Damage.h"
#include "utils/configs/Config_Player.h"
#include "world/blocks/Block_Types.h"

namespace {
    oa::Vec3 anim_point(glm::vec3 v) {return {v.x,v.y,v.z};}
    glm::vec3 world_point(oa::Vec3 v) {return {v.x,v.y,v.z};}

    bool is_solid(const Chunk_Manager& chunks,int x,int y,int z) {
        const auto block=Environment_Damage::resident_block(chunks,x,y,z);
        return !block||get_block_props(*block).is_solid;
    }

    bool clear_tile(const Chunk_Manager& chunks,oa::Vec3 point) {
        constexpr oa::Vec3 margin{.001f,.001f,.001f};
        const glm::ivec3 low=glm::floor(world_point(point+Boss_Ground_Wave::tile_min+margin));
        const glm::ivec3 high=glm::floor(world_point(point+Boss_Ground_Wave::tile_max-margin));
        for (int x=low.x;x<=high.x;++x)
            for (int y=low.y;y<=high.y;++y)
                for (int z=low.z;z<=high.z;++z)
                    if (is_solid(chunks,x,y,z)) return false;
        // Волна привязана к своему уровню пола. На краю или у ступени
        // осколки гаснут, а не летят по воздуху через пропасть.
        const float y=point.y-.32f;
        const auto support=Environment_Damage::resident_block(chunks,static_cast<int>(std::floor(point.x)),
            static_cast<int>(std::floor(y)),static_cast<int>(std::floor(point.z)));
        return support&&get_block_props(*support).is_solid;
    }
}

std::optional<float> Boss_Wave_Effect::ground_under(const Chunk_Manager& chunks,glm::vec3 point,float probe_depth) {
    const int from=static_cast<int>(std::floor(point.y-.001f));
    const int to=static_cast<int>(std::floor(point.y-probe_depth));
    for (int y=from;y>=to;--y) {
        const glm::ivec3 cell=glm::floor(point);
        const auto block=Environment_Damage::resident_block(chunks,cell.x,y,cell.z);
        if (!block) return std::nullopt;
        const float top=static_cast<float>(y+1);
        if (get_block_props(*block).is_solid && top<=point.y+.002f && top>=point.y-probe_depth)
            return top;
    }
    return std::nullopt;
}

bool Boss_Wave_Effect::load(bool solar) {
    Mob tile;
    if (!tile.load("assets/mobs/boss_ground_wave.glb",solar?"Sun":"Knight")) return false;
    m_model=tile.model_asset();
    return true;
}

bool Boss_Wave_Effect::start(glm::vec3 origin,float range,float speed,std::size_t count,float yaw,int damage) {
    if (!m_model) return false; // Без видимой модели не создаём невидимый урон.
    m_origin=origin;
    m_damage=damage;
    m_front.start(anim_point(origin),range,speed,count,yaw);
    m_visual.clear();
    m_visual.resize(m_front.tiles().size());
    for (auto& tile:m_visual) {
        tile.use_model_asset(m_model);
        tile.set_position(origin);
    }
    return true;
}

int Boss_Wave_Effect::update(float dt,const Chunk_Manager* chunks,glm::vec3 old_feet,glm::vec3 new_feet,
                            float body_height,bool alive,const Authorize_Contact& authorize) {
    if (m_front.tiles().empty()) return 0;
    if (glm::distance(old_feet,new_feet)>=1.5f) old_feet=new_feet;
    const float half=Config::player_width*.5f;
    const oa::Translating_Box target{anim_point(old_feet+glm::vec3(-half,0,-half)),
        anim_point(old_feet+glm::vec3(half,body_height,half)),anim_point(new_feet-old_feet)};
    const bool hit=m_front.advance(dt,alive?&target:nullptr,[&](oa::Vec3 point) {
        return !chunks||clear_tile(*chunks,point);
    },[&](float fraction) {
        return !authorize||authorize(fraction,glm::mix(old_feet,new_feet,fraction));
    });
    const auto tiles=m_front.tiles();
    for (std::size_t i=0;i<tiles.size();++i)
        if (tiles[i].visible) m_visual[i].set_position(world_point(tiles[i].position));
    return hit?m_damage:0;
}

void Boss_Wave_Effect::render(const Shader& shader,const glm::mat4& view,const glm::mat4& projection) const {
    const auto tiles=m_front.tiles();
    for (std::size_t i=0;i<tiles.size();++i)
        if (tiles[i].visible) m_visual[i].render(shader,view,projection,1.f);
}
