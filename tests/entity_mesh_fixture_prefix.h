// Minimal GLM/block-world substitutes for compiling the *actual* dropped-item
// geometry functions from the project. No GPU or other gameplay code is mocked.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <utility>
#include <vector>
#include "core/game/Game_Entity_Frame_Exchange.h"
namespace glm {
struct vec3 {
    float x=0,y=0,z=0;
    vec3()=default;
    explicit vec3(float v):x(v),y(v),z(v){}
    vec3(float a,float b,float c):x(a),y(b),z(c){}
};
struct vec4 {float x=0,y=0,z=0,w=0;vec4()=default;vec4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}};
inline vec3 operator+(vec3 a,vec3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline vec3 operator-(vec3 a,vec3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline vec3 operator*(vec3 a,float s){return {a.x*s,a.y*s,a.z*s};}
inline vec3 operator*(float s,vec3 a){return a*s;}
inline vec3 operator/(vec3 a,float s){return a*(1.f/s);}
inline vec3 mix(vec3 a,vec3 b,float v){return a*(1.f-v)+b*v;}
inline vec3 cross(vec3 a,vec3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline float length(vec3 a){return std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z);}
inline vec3 normalize(vec3 a){return a/length(a);}
}
struct Config {
    static constexpr float dropped_item_size=.24f;
    static constexpr float dropped_item_spin_speed=1.4f;
};
enum class Block_Types {Air,Stone,Flower,Arrow,Gem,Book};
enum class Block_Mesh_Style {Cube,XStyle};
struct Block_Properties {
    bool is_item=false;
    Block_Mesh_Style mesh_style=Block_Mesh_Style::Cube;
    glm::vec4 uv_top{.1f,.2f,.3f,.4f},uv_side{.4f,.3f,.2f,.1f},uv_bottom{.5f,.6f,.7f,.8f};
};
inline const Block_Properties& get_block_props(Block_Types t){
    static const Block_Properties solid{};
    static const Block_Properties flower{false,Block_Mesh_Style::XStyle};
    static const Block_Properties item{true};
    if(t==Block_Types::Flower)return flower;
    return t==Block_Types::Gem||t==Block_Types::Book||t==Block_Types::Arrow?item:solid;
}
struct Chunk_Vertex {float x,y,z,u,v,nx,ny,nz,light;};
struct Chunk_Manager {
    mutable unsigned light_calls=0;
    int bias=0;
    int get_packed_light_world(int x,int y,int z)const{
        ++light_calls;
        return (x*19+y*11+z*3+bias)&255;
    }
};
struct Item_Stack {Block_Types type=Block_Types::Air;int count=0;bool is_empty()const{return type==Block_Types::Air||count<=0;}};
struct Dropped_Item {
    Item_Stack stack{};
    glm::vec3 position{},velocity{},collect_from{};
    float phase=0,collect_time=0;
    bool thrown=false,collecting=false;
    bool shattered=false;
    Entity_Visual_Id visual_identity;
};
class Dropped_Item_Manager {
public:
    std::vector<Dropped_Item> m_items;
    float m_time=0;
    glm::vec3 m_collect_target{};
    struct Visual_Item {
        Block_Types type = Block_Types::Air;
        int count = 0;
        glm::vec3 position{}, velocity{}, collect_from{};
        float phase = 0.f, collect_time = 0.f, light = 0.f;
        bool thrown = false, collecting = false;
        Entity_Visual_Motion motion;
        float visual_time=0.f,previous_visual_time=0.f;
        bool same_motion_kind(const Visual_Item& other) const noexcept {
            return type==other.type && thrown==other.thrown && collecting==other.collecting;
        }
    };
    struct Visual_Snapshot {
        float time = 0.f;
        glm::vec3 collect_target{};
        std::vector<Visual_Item> items;
    };
    bool is_chunk_loaded_at(const glm::vec3&,const Chunk_Manager&) const { return true; }
    Visual_Snapshot capture_visual(const Chunk_Manager&)const;
    static void build_visual_mesh(std::vector<Chunk_Vertex>&,const Visual_Snapshot&,float alpha=1.f);
    void build_mesh(std::vector<Chunk_Vertex>&,const Chunk_Manager&)const;
    void build_mesh_before(std::vector<Chunk_Vertex>&,const Chunk_Manager&)const;
};
