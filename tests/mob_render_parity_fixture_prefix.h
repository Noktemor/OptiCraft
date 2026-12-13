// Original and updated render loops compiled inside a restricted C++ fixture.
// Proves draw/particle selection parity, not OpenGL/Vulkan shader execution.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>
namespace glm {
struct vec4;
struct vec3 {
    float x=0,y=0,z=0;
    vec3()=default;
    explicit vec3(float a):x(a),y(a),z(a){}
    vec3(float a,float b,float c):x(a),y(b),z(c){}
    explicit vec3(const vec4& v);
};
struct vec4 {float x=0,y=0,z=0,w=0;vec4(vec3 v,float t):x(v.x),y(v.y),z(v.z),w(t){};};
inline vec3::vec3(const vec4& v):x(v.x),y(v.y),z(v.z){}
inline vec3 operator+(vec3 a,vec3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline vec3 operator-(vec3 a,vec3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline float dot(vec3 a,vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
struct mat4 {vec4 operator*(vec4 v)const{return v;}};
inline float radians(float d){return d*.01745329252f;}
}
struct Shader{};
enum class Status_Effect { Invisibility };
struct Status_Effects {
    int id=0;
    bool invisible=false;
    bool empty()const{return id==0;}
    bool has(Status_Effect)const{return invisible;}
};
struct Effect_Record {int id=0;glm::vec3 p;float height=0,radius=0;};
inline bool operator==(const Effect_Record& a,const Effect_Record& b){
    auto near=[](float x,float y){return std::abs(x-y)<1e-4f;};
    return a.id==b.id&&near(a.p.x,b.p.x)&&near(a.p.y,b.p.y)&&near(a.p.z,b.p.z)&&near(a.height,b.height)&&near(a.radius,b.radius);
}
struct Mob_Effect_Source {Status_Effects effects;glm::vec3 feet;float height=0,radius=0;};
struct Effect_Particles {
    std::vector<Effect_Record> entries;
    void append(const Status_Effects& e,glm::vec3 p,float h,float r){
        if(!e.empty()&&!e.invisible)entries.push_back({e.id,p,h,r});
    }
};
static thread_local std::vector<int>* active_draws=nullptr;
struct FakeMob {
    int draw_id=0;
    Status_Effects status;
    glm::vec3 position;
    bool dying=false,tamed=false,alive_flag=true;
    void render(const Shader&,const glm::mat4&,const glm::mat4&,float)const{
        if(active_draws)active_draws->push_back(draw_id);
    }
    const Status_Effects& effects()const{return status;}
    bool is_dying()const{return dying;}
    bool is_tamed()const{return tamed;}
    bool alive()const{return alive_flag;}
    glm::vec3 get_position()const{return position;}
    glm::vec3 get_hitbox_min()const{return position;}
    glm::vec3 get_hitbox_max()const{return position+glm::vec3(.9f,2.1f,.75f);}
    void compute_hitbox(glm::vec3& lo,glm::vec3& hi)const{lo=get_hitbox_min();hi=get_hitbox_max();}
    void set_position(glm::vec3 p){position=p;}
    void set_yaw_degrees(float){}
};
struct Cargo {std::vector<int> slots;};
struct AquaticCreature {
    int kind=0;
    bool owned=false,dying=false;
    struct Pet{bool baby=false;}pet;
    FakeMob model,chest_model;
    glm::vec3 position;
    float yaw=15.f;
    Status_Effects status;
    std::shared_ptr<Cargo> cargo;
    bool is_dying()const{return dying;}
    const Status_Effects& effects()const{return status;}
};
namespace Aquatic {
struct Stats{float height=.8f,radius=.4f;};
inline const Stats& get(int){static Stats s;return s;}
}
struct TestMobCollection {
    std::vector<std::shared_ptr<AquaticCreature>> m_aquatic;
    std::vector<std::shared_ptr<FakeMob>> m_bosses,m_knights,m_pigs,m_cows,m_sheep,m_chickens,m_horses,m_hostiles;
};
struct Baseline_Mobs_Update:TestMobCollection{
    void render(const Shader&,const glm::mat4&,const glm::mat4&,float,Effect_Particles*)const;
};
struct Modern_Mobs_Update:TestMobCollection{
    void render(const Shader&,const glm::mat4&,const glm::mat4&,float,Effect_Particles*,std::vector<Mob_Effect_Source>*)const;
};
struct Resident {FakeMob mob;Status_Effects effects;bool live=true,adult_flag=true;
    bool alive()const{return live;}bool adult()const{return adult_flag;}};
struct Golem {FakeMob mob;Status_Effects effects;float health=100.f;};
struct VillageCollection {
    std::vector<std::shared_ptr<Resident>> m_residents;
    std::vector<std::shared_ptr<Golem>> m_golems;
};
struct Baseline_Village_System:VillageCollection{
    void render(const Shader&,const glm::mat4&,const glm::mat4&,float,Effect_Particles*)const;
};
struct Modern_Village_System:VillageCollection{
    void render(const Shader&,const glm::mat4&,const glm::mat4&,float,Effect_Particles*,std::vector<Mob_Effect_Source>*)const;
};
