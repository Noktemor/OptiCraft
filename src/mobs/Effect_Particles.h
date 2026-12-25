#pragma once
#include "entities/effects/Status_Effects.h"
#include "world/chunks/Chunk.h"
#include <glm/glm.hpp>
#include <cmath>
#include <algorithm>
// Visual-only quads, sharing the existing dropped-item batch and atlas.
// No entity allocation, particle simulation, light sampling, or extra draw call.
class Effect_Particles {
    std::vector<Chunk_Vertex>& m_vertices;
    glm::mat4 m_view;
    glm::vec3 m_right,m_up,m_normal;
    float m_time;
    unsigned m_count=0;
public:
    static constexpr unsigned budget=384;
    Effect_Particles(std::vector<Chunk_Vertex>& vertices,const glm::mat4& view,float time)
        :m_vertices(vertices),m_view(view),m_right(view[0][0],view[1][0],view[2][0]),
         m_up(view[0][1],view[1][1],view[2][1]),m_normal(glm::cross(m_right,m_up)),m_time(time){}
    unsigned count() const{return m_count;}
    void append(const Status_Effects& effects,glm::vec3 feet,float height,float radius,bool cloud=false){
        if(m_count>=budget||effects.empty()||(!cloud&&effects.has(Status_Effect::Invisibility)))return;
        const auto eye=glm::vec3(m_view*glm::vec4(feet,1.f));
        if(glm::dot(eye,eye)>48.f*48.f)return;
        // Existing colored wool atlas tiles are fully opaque. Sample their centers.
        constexpr int palette[]={468,465,466,469,475,463,471,262,470,472,463,477,476,473,471,258};
        static_assert(sizeof(palette)/sizeof(*palette)==status_effect_count);
        const auto& slots=effects.slots();
        const double seed=double(feet.x)*.173+double(feet.z)*.319;
        for(unsigned i=0;i<std::min<size_t>(slots.size(),3)&&m_count<budget;++i){
            const auto& slot=slots[(i+unsigned(m_time))%slots.size()];
            const unsigned k=timed_status_effect_index(slot.effect);if(k>=status_effect_count)continue;
            const auto uv=get_block_props(static_cast<Block_Types>(palette[k])).uv_top;
            const unsigned n=cloud?9:2;
            for(unsigned j=0;j<n&&m_count<budget;++j){
                const double t=double(m_time)*.65+seed+i*.29+double(j)/double(n);
                const float phase=float(t-std::floor(t));
                const float angle=phase*6.2831853f+i*2.4f;
                const float spread=cloud?radius*std::sqrt((float(j)+.5f)/float(n)):radius;
                const glm::vec3 p=feet+glm::vec3(std::cos(angle)*spread,height*(.15f+.95f*phase),std::sin(angle)*spread);
                const float h=.035f+.018f*std::sin(phase*3.14159265f);
                const auto r=m_right*h,u=m_up*h;
                auto v=[&](glm::vec3 pos,float x,float y){return Chunk_Vertex{pos.x,pos.y,pos.z,x,y,m_normal.x,m_normal.y,m_normal.z,255.f};};
                const float x=(uv.x+uv.z)*.5f,y=(uv.y+uv.w)*.5f;
                const auto a=v(p-r-u,x,y),b=v(p+r-u,x,y),c=v(p+r+u,x,y),d=v(p-r+u,x,y);
                m_vertices.insert(m_vertices.end(),{a,b,c,a,c,d});++m_count;
            }
        }
    }
};
