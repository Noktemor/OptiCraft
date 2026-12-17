#pragma once

#include "mobs/Boss_Ground_Wave.h"
#include "mobs/Mob.h"
#include <functional>

class Chunk_Manager;

class Boss_Wave_Effect {
public:
    bool load(bool solar);
    bool start(glm::vec3 origin,float range,float speed,std::size_t count,float yaw,int damage);
    using Authorize_Contact=std::function<bool(float,glm::vec3)>;
    int update(float dt,const Chunk_Manager* chunks,glm::vec3 old_feet,glm::vec3 new_feet,
               float body_height,bool alive,const Authorize_Contact& authorize={});
    bool active() const {return !m_front.tiles().empty();}
    void render(const Shader& shader,const glm::mat4& view,const glm::mat4& projection) const;
    void cancel() {m_front.cancel();}
    glm::vec3 origin() const {return m_origin;}

    // Высота верхней грани твёрдого блока непосредственно под точкой.
    static std::optional<float> ground_under(const Chunk_Manager& chunks,glm::vec3 point,float probe_depth);

private:
    Boss_Ground_Wave::Front m_front;
    std::shared_ptr<Mob_Model> m_model;
    std::vector<Mob> m_visual;
    glm::vec3 m_origin{0.f};
    int m_damage=0;
};
