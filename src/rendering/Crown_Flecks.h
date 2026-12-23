#pragma once
#include "rendering/Cave_Dust.h"
#include "world/blocks/Block_Types.h"
#include <array>
#include <optional>

namespace Crown_Flecks {
inline constexpr float material=270.f,tau=6.283185307f;
inline constexpr unsigned cap=3, source_cap=6;
inline constexpr int tile_size=3, side=11, surveys=2;
inline constexpr glm::ivec3 above{0,1,0},east{1,0,0};
inline constexpr glm::vec2 wind{.94f,.342f},sidewind{-.342f,.94f};
struct Fleck {glm::vec3 center{};float half=0.f,angle=0.f,roll=0.f,hue=0.f,alpha=0.f;};
struct Frame {std::array<Fleck,cap> flecks{};unsigned count=0;};

inline bool real_leaf(Block_ID id,const Block_Properties& p){
    // Legacy "Blocky" is the oak-leaf material used by Tree_Generator.
    return id!=static_cast<Block_ID>(Block_Types::Air)&&
           p.mesh_type==Block_Mesh_Type::Flora&&p.mesh_style==Block_Mesh_Style::Block&&
           p.shape==Block_Shape::None;
}
inline uint32_t seed(glm::ivec3 p){
    return Cave_Dust::hash(uint32_t(p.x)*0x9e3779b9u^uint32_t(p.y)*0x85ebca6bu^uint32_t(p.z)*0xc2b2ae35u);
}
// Same crest and crosswind as the grass. Only release a leaf near the crest,
// then let the already airborne fleck finish a short finite flight.
inline float gust_age(glm::ivec3 p,double seconds){
    const glm::vec2 anchor(float(p.x),float(p.z));
    const double eddy=std::sin(double(glm::dot(anchor,sidewind))*.10+seconds*.37);
    const double phase=double(glm::dot(anchor,wind))*.105-seconds*.91+.76*eddy;
    constexpr double precise_tau=6.283185307179586;
    double since=std::fmod(1.90-phase,precise_tau);
    if(since<0.)since+=precise_tau;
    return float(since/.91);
}
template<class Block,class Leaf,class Sky>
bool crown(glm::ivec3 p,const Block& block,const Leaf& leaf,const Sky& sky){
    const auto material=block(p);
    if(!material||!leaf(*material)||block(p+above)!=Block_Types::Air||block(p+east)!=Block_Types::Air||
       sky(p+above)<14u)return false;
    unsigned siblings=0;
    for(const auto offset:{-east,-above,glm::ivec3(0,0,-1),glm::ivec3(0,0,1)}){
        const auto b=block(p+offset);
        siblings+=b&&*b==*material;
    }
    return siblings>=2;
}
template<class Block,class Leaf,class Sky,class Outdoor>
std::optional<glm::ivec3> survey(glm::ivec2 tile,int eye_y,const Block& block,const Leaf& leaf,
                                 const Sky& sky,const Outdoor& outdoor){
    const auto offset=seed({tile.x,0,tile.y});
    for(unsigned i=0;i<tile_size*tile_size;++i){
        const int k=int((i+offset)%(tile_size*tile_size));
        const int x=tile.x*tile_size+k%tile_size,z=tile.y*tile_size+k/tile_size;
        for(int y=eye_y+12;y>=eye_y-1;--y){
            const glm::ivec3 p(x,y,z);const auto b=block(p);
            if(!b)break;
            if(*b==Block_Types::Air)continue;
            if(crown(p,block,leaf,sky)){
                // At most one exact roof query per tile survey, even when rejected.
                return outdoor(p+above)?std::optional(p):std::nullopt;
            }
            break;
        }
    }
    return {};
}
inline Fleck flight(glm::ivec3 p,float age,float daylight){
    const auto h=seed(p);
    const float phase=age*(5.8f+2.1f*Cave_Dust::unit(h+7))+tau*Cave_Dust::unit(h+5);
    const auto shift=wind*((.57f+.23f*Cave_Dust::unit(h+12))*age+.37f*age*age);
    const auto drift=sidewind*(.13f*std::sin(phase)*age);
    Fleck f;
    f.center=glm::vec3(p)+glm::vec3(1.04f,.70f+.14f*Cave_Dust::unit(h+2),.24f+.33f*Cave_Dust::unit(h+3))
        +glm::vec3(shift.x+drift.x,-.17f*age-.29f*age*age+.045f*std::sin(phase)*age,shift.y+drift.y);
    f.half=.14f+.036f*Cave_Dust::unit(h+4);
    f.angle=.47f*phase+.52f*std::sin(phase);
    f.roll=.40f+.60f*std::abs(std::cos(phase*.73f));
    f.hue=Cave_Dust::unit(h+16);
    f.alpha=.89f*daylight*Cave_Dust::smooth(.01f,.14f,age)*(1.f-Cave_Dust::smooth(1.68f,2.08f,age));
    return f;
}
class Sampler {
    struct Slot {glm::ivec2 tile{};std::optional<glm::ivec3> source;uint64_t checked=0;};
    std::array<Slot,side*side> m_slots{};
    unsigned m_next=0;
    bool m_active=false;
    uint64_t m_generation=0,m_tick=0;
    static int wrap(int i){return (i%side+side)%side;}
public:
    template<class Block,class Leaf,class Sky,class Outdoor>
    void update(bool active,float daylight,glm::vec3 eye,uint64_t generation,uint64_t tick,
                const Block& block,const Leaf& leaf,const Sky& sky,const Outdoor& outdoor,Frame& frame){
        frame.count=0;
        const glm::ivec3 p(glm::floor(eye));
        if(!active||daylight<.40f||sky(p)<13u){m_active=false;return;}
        const bool reset=!m_active||generation!=m_generation||tick<m_tick;
        if(reset){m_active=true;m_generation=generation;m_slots={};m_next=0;}
        const glm::ivec2 center(int(std::floor(eye.x/tile_size)),int(std::floor(eye.z/tile_size)));
        if(reset||tick!=m_tick){
            m_tick=tick;
            for(int i=0;i<surveys;++i){
                const int k=int(m_next++%(side*side));
                const auto tile=center+glm::ivec2(k%side-side/2,k/side-side/2);
                m_slots[wrap(tile.y)*side+wrap(tile.x)]={tile,survey(tile,p.y,block,leaf,sky,outdoor),tick};
            }
        }
        // Only the nearby candidate set is checked for a moving leaf. A second
        // source in the same small part of a crown will never add another one.
        std::array<Slot*,source_cap> nearest{};
        std::array<float,source_cap> distances{};
        distances.fill(23.f*23.f);
        for(auto& slot:m_slots){
            if(!slot.source||std::abs(slot.tile.x-center.x)>side/2||std::abs(slot.tile.y-center.y)>side/2)continue;
            const auto delta=glm::vec3(*slot.source)+glm::vec3(.5f)-eye;
            float d=glm::dot(delta,delta);
            for(unsigned i=0;i<source_cap;++i)if(d<distances[i]){
                Slot* ptr=&slot;
                for(;i<source_cap;++i){std::swap(nearest[i],ptr);std::swap(distances[i],d);}
                break;
            }
        }
        std::array<glm::ivec3,cap> chosen{};
        unsigned roof_checks=0;
        for(auto* slot:nearest){
            if(!slot||frame.count==cap)break;
            const auto q=*slot->source;
            bool nearby=false;
            for(unsigned i=0;i<frame.count;++i){
                const auto delta=glm::vec3(q-chosen[i]);nearby|=glm::dot(delta,delta)<25.f;
            }
            if(nearby)continue;
            const float age=gust_age(q,double(tick)*.05);
            if(age<=.02f||age>=2.08f||!crown(q,block,leaf,sky))continue;
            if(tick-slot->checked>=8){
                if(roof_checks==2)continue;
                ++roof_checks;
                if(!outdoor(q+above)){slot->source.reset();continue;}
                slot->checked=tick;
            }
            const auto a=flight(q,0.f,daylight).center;
            const auto middle=flight(q,age*.5f,daylight).center;
            const auto f=flight(q,age,daylight);
            const auto air=[&](glm::ivec3 cell){return block(cell)==Block_Types::Air&&sky(cell)>=13u;};
            if(!air(glm::ivec3(glm::floor(a)))||!air(glm::ivec3(glm::floor(f.center)))||
               !Cave_Dust::open_path(a,middle,air)||!Cave_Dust::open_path(middle,f.center,air))continue;
            chosen[frame.count]=q;
            frame.flecks[frame.count++]=f;
        }
    }
};
template<class Vertex>
void append(std::vector<Vertex>& vertices,const Frame& frame,glm::vec3 eye,glm::vec3 right,glm::vec3 up){
    for(unsigned i=0;i<frame.count;++i){
        const auto& f=frame.flecks[i];
        const auto d=f.center-eye;
        const float d2=glm::dot(d,d);
        const float a=f.alpha*Cave_Dust::smooth(1.f,6.f,d2)*(1.f-Cave_Dust::smooth(361.f,576.f,d2));
        if(a<=.015f)continue;
        const float s=std::sin(f.angle),c=std::cos(f.angle);
        const auto r=(right*c+up*s)*(f.half*f.roll);
        const auto u=(up*c-right*s)*f.half;
        const auto v=[&](glm::vec3 p,float x,float y){
            return Vertex{p.x,p.y,p.z,x,y,f.hue,a,0.f,material};
        };
        const auto p=v(f.center-r-u,0,0),q=v(f.center+r-u,1,0),r0=v(f.center+r+u,1,1),s0=v(f.center-r+u,0,1);
        vertices.insert(vertices.end(),{p,q,r0,p,r0,s0});
    }
}
}
