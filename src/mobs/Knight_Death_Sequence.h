#pragma once

#include "mobs/Mob.h"
#include <array>
#include <memory>
#include <vector>

class Chunk_Manager;

// Финальная поза общая для рендера и точек появления обломков.
class Knight_Death_Sequence {
public:
    bool load(const Mob& knight);
    void start(float vertical_velocity);
    void advance(float dt,Mob& knight,const Chunk_Manager& chunks,glm::vec3& feet,
                 float visual_origin_y,int phase);
    void render(const Shader& shader,const glm::mat4& view,const glm::mat4& projection,float ambient) const;
    bool body_visible() const {return m_body_visible;}
    bool finished() const {return m_pose_time>=3.15f;}
    float pose_time() const {return m_pose_time;}

private:
    static constexpr std::size_t early_count=6;
    static constexpr std::size_t seed_count=25;
    static constexpr float first_break=1.26f;
    static constexpr float full_break=1.65f;
    struct Shard {
        Mob visual;
        glm::vec3 velocity{0.f};
        float yaw=0.f,roll=0.f,spin=0.f;
        float size=0.f,age=0.f,lifetime=0.f;
    };
    std::array<std::shared_ptr<Mob_Model>,3> m_assets;
    std::array<int,seed_count> m_joints{};
    std::vector<Shard> m_shards;
    float m_pose_time=0.f,m_air_time=0.f,m_vertical_velocity=0.f;
    bool m_landed=false,m_early=false,m_replaced=false,m_body_visible=true;
    bool settle(float dt,const Chunk_Manager& chunks,glm::vec3& feet);
    bool release(const Mob& knight,const Chunk_Manager& chunks,int phase,std::size_t begin,std::size_t end);
    void advance_shards(float dt,const Chunk_Manager& chunks);
};
