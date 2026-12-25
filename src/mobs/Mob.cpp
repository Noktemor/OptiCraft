#include "world/blocks/Chainmail_Armor.h"
#include "mobs/Mob_Armor_Texture.h"
#include "rendering/Beacon_Arrow_Outline.h"
#include "mobs/Skeleton_Riding_Pose.h"
#include "mobs/Bird_Riding_Pose.h"
#include "mobs/Mob.h"
#include "mobs/Boss_Motion.h"
#include "mobs/Skeleton_Rise_Rig.h"
#include "world/chunks/Chunk_Manager.h"
#include "utils/logging/Logger.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <unordered_map>
#include <cctype>
#include <cmath>
#include <string>
#include <glm/gtc/type_ptr.hpp>

namespace {
    std::string to_lower_ascii(std::string text) {
        for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    }
}

namespace {

glm::vec3 sample_vec3(const std::vector<Anim_Key<glm::vec3>>& keys, float time, const glm::vec3& fallback) {
    if (keys.empty()) return fallback;
    if (keys.size() == 1 || time <= keys.front().time) return keys.front().value;
    if (time >= keys.back().time) return keys.back().value;

    for (size_t i = 0; i + 1 < keys.size(); ++i) {
        if (time >= keys[i].time && time <= keys[i + 1].time) {
            const float span = keys[i + 1].time - keys[i].time;
            const float t = span > 0.0001f ? (time - keys[i].time) / span : 0.0f;
            return glm::mix(keys[i].value, keys[i + 1].value, t);
        }
    }
    return keys.back().value;
}

glm::quat sample_quat(const std::vector<Anim_Key<glm::quat>>& keys, float time, const glm::quat& fallback) {
    if (keys.empty()) return fallback;
    if (keys.size() == 1 || time <= keys.front().time) return keys.front().value;
    if (time >= keys.back().time) return keys.back().value;

    for (size_t i = 0; i + 1 < keys.size(); ++i) {
        if (time >= keys[i].time && time <= keys[i + 1].time) {
            const float span = keys[i + 1].time - keys[i].time;
            const float t = span > 0.0001f ? (time - keys[i].time) / span : 0.0f;
            return glm::slerp(keys[i].value, keys[i + 1].value, t);
        }
    }
    return keys.back().value;
}

} // namespace

namespace {
struct Armor_Render_State {
    GLuint vao = 0, vbo = 0;
    std::array<GLuint, 7> textures{};
    bool ready = false;
    uint64_t epoch = 0;
};
Armor_Render_State& armor_state(){ static Armor_Render_State s; return s; }
GLuint make_armor_texture(unsigned material){
    const auto pixels=Mob_Armor_Texture::tile(material);
    GLuint id=0;glGenTextures(1,&id);if(!id)return 0;glBindTexture(GL_TEXTURE_2D,id);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,16,16,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glBindTexture(GL_TEXTURE_2D,0);return id;
}
void release_armor_resources(Armor_Render_State& s) {
    const auto epoch=Mob_Model::gl_owner_epoch();
    if(!epoch) return; // never touch graphics state on a non-owner thread
    if(s.epoch==epoch) {
        if(s.vao) glDeleteVertexArrays(1,&s.vao);
        if(s.vbo) glDeleteBuffers(1,&s.vbo);
        glDeleteTextures(static_cast<GLsizei>(s.textures.size()),s.textures.data());
    }
    s={}; // stale-context names must never be deleted in a new context
}
constexpr float armor_vertices[]={
        -0.5f,-0.5f, 0.5f, 0,0,1, 0,0,  0.5f,-0.5f, 0.5f, 0,0,1, 1,0,  0.5f, 0.5f, 0.5f, 0,0,1, 1,1,
         0.5f, 0.5f, 0.5f, 0,0,1, 1,1, -0.5f, 0.5f, 0.5f, 0,0,1, 0,1, -0.5f,-0.5f, 0.5f, 0,0,1, 0,0,
        -0.5f,-0.5f,-0.5f, 0,0,-1, 1,0, -0.5f, 0.5f,-0.5f, 0,0,-1, 1,1,  0.5f, 0.5f,-0.5f, 0,0,-1, 0,1,
         0.5f, 0.5f,-0.5f, 0,0,-1, 0,1,  0.5f,-0.5f,-0.5f, 0,0,-1, 0,0, -0.5f,-0.5f,-0.5f, 0,0,-1, 1,0,
        -0.5f, 0.5f, 0.5f,-1,0,0, 1,1, -0.5f, 0.5f,-0.5f,-1,0,0, 0,1, -0.5f,-0.5f,-0.5f,-1,0,0, 0,0,
        -0.5f,-0.5f,-0.5f,-1,0,0, 0,0, -0.5f,-0.5f, 0.5f,-1,0,0, 1,0, -0.5f, 0.5f, 0.5f,-1,0,0, 1,1,
         0.5f, 0.5f, 0.5f, 1,0,0, 0,1,  0.5f,-0.5f,-0.5f, 1,0,0, 1,0,  0.5f, 0.5f,-0.5f, 1,0,0, 1,1,
         0.5f,-0.5f,-0.5f, 1,0,0, 1,0,  0.5f, 0.5f, 0.5f, 1,0,0, 0,1,  0.5f,-0.5f, 0.5f, 1,0,0, 0,0,
        -0.5f, 0.5f,-0.5f, 0,1,0, 0,1, -0.5f, 0.5f, 0.5f, 0,1,0, 0,0,  0.5f, 0.5f, 0.5f, 0,1,0, 1,0,
         0.5f, 0.5f, 0.5f, 0,1,0, 1,0,  0.5f, 0.5f,-0.5f, 0,1,0, 1,1, -0.5f, 0.5f,-0.5f, 0,1,0, 0,1,
        -0.5f,-0.5f,-0.5f, 0,-1,0, 1,1,  0.5f,-0.5f, 0.5f, 0,-1,0, 0,0, -0.5f,-0.5f, 0.5f, 0,-1,0, 1,0,
         0.5f,-0.5f, 0.5f, 0,-1,0, 0,0, -0.5f,-0.5f,-0.5f, 0,-1,0, 1,1,  0.5f,-0.5f,-0.5f, 0,-1,0, 0,1
    };
// Helmet shell: open underside and front below the brow, preserving the face.
constexpr auto armor_geometry=[] {
    std::array<float,36*8+30*8> out{};
    for(size_t i=0;i<std::size(armor_vertices);++i)out[i]=armor_vertices[i];
    for(size_t i=0;i<30*8;++i){
        float v=armor_vertices[i];
        if(i<6*8&&i%8==1)v=v*.20f+.40f;
        if(i<6*8&&i%8==7)v=v*.20f+.80f;
        out[36*8+i]=v;
    }
    return out;
}();
bool ensure_armor_resources(){
    const auto epoch=Mob_Model::gl_owner_epoch();
    if(!epoch) return false;
    auto& s=armor_state();
    if(s.epoch!=epoch) {s={};s.epoch=epoch;}
    if(s.ready) return true;

    glGenVertexArrays(1,&s.vao); glGenBuffers(1,&s.vbo);
    if(!s.vao || !s.vbo) {release_armor_resources(s);return false;}
    glBindVertexArray(s.vao); glBindBuffer(GL_ARRAY_BUFFER,s.vbo); glBufferData(GL_ARRAY_BUFFER,sizeof(armor_geometry),armor_geometry.data(),GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)(3*sizeof(float)));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)(6*sizeof(float)));
    glBindVertexArray(0);
    for(size_t i=0;i<s.textures.size();++i)s.textures[i]=make_armor_texture(unsigned(i));
    if(std::any_of(s.textures.begin(),s.textures.end(),[](GLuint id){return id==0;})) {release_armor_resources(s);return false;}
    s.ready=true;return true;
}
glm::vec3 armor_tint(Block_Types type,uint32_t color){return Mob_Armor_Texture::tint(type,color);}
int armor_material_index(Block_Types type,uint32_t color=0){return Mob_Armor_Texture::material_index(type,color);}
using ArmorBox = Mob::GL_Armor_Box;
void draw_armor_box(const Shader& shader, const glm::mat4& root, const ArmorBox& box){
    if (box.type==Block_Types::Air) return;
    if(!ensure_armor_resources()) return;
    const auto& s=armor_state();
    glm::mat4 m = root;
    m = glm::translate(m, box.center);
    m = glm::scale(m, box.size);
    shader.set_mat4("model", m);
    shader.set_int("has_skin", 0);
    glActiveTexture(GL_TEXTURE0);
    shader.set_vec3("material_tint",armor_tint(box.type,box.leather_color));
    glBindTexture(GL_TEXTURE_2D, s.textures[armor_material_index(box.type,box.leather_color)]);
    glBindVertexArray(s.vao);
    glDrawArrays(GL_TRIANGLES,box.shape?36:0,box.shape?30:36);
}
}

namespace {
// static locals имеют static storage duration — живут до конца процесса,
// если их явно не почистить (см. Mob::clear_model_cache и предупреждение в Mob.h).
std::unordered_map<std::string, std::shared_ptr<Mob_Model>>& model_cache() {
    static std::unordered_map<std::string, std::shared_ptr<Mob_Model>> cache;
    return cache;
}
} // namespace

bool Mob::load(const std::string& glb_path) {
    return load(glb_path, {});
}

bool Mob::load(const std::string& glb_path, const std::string& scene_name) {
    // Общий кэш моделей по пути к файлу: у 50 зомби на карте — одна Mob_Model
    // и одни GPU-буферы на всех, у каждого Mob своё только состояние анимации.
    auto& cache = model_cache();

    const auto key = scene_name.empty() ? glb_path : glb_path + '\0' + scene_name;
    if (const auto it = cache.find(key); it != cache.end()) {
        m_model = it->second;
        return m_model->is_loaded();
    }

    auto model = Mob_Model::create();
    if (!model->load_from_file(glb_path, scene_name)) {
        return false;
    }
    cache[key] = model;
    m_model = model;
    return true;
}

int Mob::bone_index(const char* name) const {
    if(!m_model)return -1;
    const auto& bones=m_model->get_bones();
    for(size_t i=0;i<bones.size();++i)if(bones[i].name==name)return int(i);
    return -1;
}

bool Mob::set_spider_riding_pose(bool mounted) noexcept {
    if(mounted==m_spider_riding_pose)return true;
    if(mounted){
        if(has_skeleton_override())return false;
        for(std::size_t i=0;i<Skeleton_Riding_Pose::joints.size();++i){
            m_spider_riding_joints[i]=bone_index(Skeleton_Riding_Pose::joints[i]);
            if(m_spider_riding_joints[i]<0)return false;
        }
        // Bounds belong to the shared canonical art; do not first cache them in a seated pose.
        glm::vec3 lo,hi;
        try{(void)get_local_bounds(lo,hi);}catch(...){return false;}
    }
    m_spider_riding_pose=mounted;
    return true;
}

bool Mob::set_bird_riding_pose(bool mounted) noexcept {
    if(mounted==m_bird_riding_pose)return true;
    if(mounted){
        if(has_skeleton_override()||m_spider_riding_pose)return false;
        for(std::size_t i=0;i<Bird_Riding_Pose::joints.size();++i){
            m_bird_riding_joints[i]=bone_index(Bird_Riding_Pose::joints[i]);
            if(m_bird_riding_joints[i]<0)return false;
        }
        glm::vec3 lo,hi;
        try{(void)get_local_bounds(lo,hi);}catch(...){return false;}
    }
    m_bird_riding_pose=mounted;
    return true;
}

bool Mob::set_boat_riding_pose(bool mounted,bool skeleton) noexcept {
    if(mounted==m_boat_riding_pose)return true;
    if(mounted){
        if(has_skeleton_override()||m_spider_riding_pose||m_bird_riding_pose)return false;
        std::array<const char*,5> names=skeleton
            ?std::array<const char*,5>{"Root","Thigh_L","Thigh_R","Shin_L","Shin_R"}
            :std::array<const char*,5>{"Body","Left_Leg","Right_Leg",nullptr,nullptr};
        // Desert zombie has a separate real root shared by torso and legs.
        if(!skeleton&&bone_index("Left_Leg")<0)
            names={"Root","LegL","LegR",nullptr,nullptr};
        for(size_t i=0;i<names.size();++i){
            m_boat_riding_joints[i]=names[i]?bone_index(names[i]):-1;
            if(names[i]&&m_boat_riding_joints[i]<0)return false;
        }
        glm::vec3 lo,hi;
        try{if(!get_local_bounds(lo,hi))return false;}catch(...){return false;}
    }
    m_boat_skeleton=skeleton;m_boat_riding_pose=mounted;return true;
}

bool Mob::set_cart_quadruped_pose(bool mounted) noexcept {
    if(mounted==m_cart_quadruped_pose)return true;
    if(mounted){
        if(has_skeleton_override()||m_boat_riding_pose||m_bird_riding_pose||m_spider_riding_pose)return false;
        constexpr std::array names{"LegFL","LegFR","LegBL","LegBR"};
        for(size_t i=0;i<names.size();++i){
            m_cart_leg_joints[i]=bone_index(names[i]);
            if(m_cart_leg_joints[i]<0)return false;
        }
        glm::vec3 lo,hi;
        try{if(!get_local_bounds(lo,hi))return false;}catch(...){return false;}
    }
    m_cart_quadruped_pose=mounted;return true;
}

void Mob::set_pose_offset(size_t slot,int bone,const glm::quat& rotation) noexcept {
    if(slot>=m_pose_offsets.size() || bone<0)return;
    m_pose_offsets[slot]={bone,rotation};
    m_pose_offset_count=std::max(m_pose_offset_count,slot+1);
}

void Mob::release_gl_armor() {
    if(Mob_Model::gl_owner_epoch()) release_armor_resources(armor_state());
}

void Mob::clear_model_cache() {
    model_cache().clear();
}

class Boss_Motion_State {
public:
    explicit Boss_Motion_State(Boss_Motion_Profile value) : profile(value) {}
    Boss_Motion_Profile profile;
    oa::Pose outgoing;
    float fade = 0.f;
    float jump_compression = 0.f;
    float jump_tuck = 0.f;
    float stride_cycle = 0.f;
    float stride_speed = 0.f;
    float stride_direction = 1.f;
    float stride_lateral = 0.f;
    std::array<float, 2> ground{};
    std::array<float, 2> target_ground{};
    std::array<float, 2> candidate_ground{};
    std::array<float, 2> candidate_time{};
    std::array<float, 2> stance_ground{};
    float stance_width = 1.f;
    float stance_weight = 0.f;
    float terrain_air_weight = 0.f;
};

Boss_Motion_Rig& Mob_Model::boss_motion_rig() const {
    // Модель и кэш ключей готовятся владельцем симуляции; наружу выходят
    // только неизменяемые матрицы/снимки позы, а не этот объект.
    if (!m_boss_motion_rig) m_boss_motion_rig = std::make_shared<Boss_Motion_Rig>(*this);
    return *m_boss_motion_rig;
}

const Skeleton_Wake::Rise_Rig& Mob_Model::skeleton_rise_rig() const {
    if(m_skeleton_rise_rig)return *m_skeleton_rise_rig;
    const auto v=[](glm::vec3 x){return oa::Vec3{x.x,x.y,x.z};};
    const auto q=[](glm::quat x){return oa::Quat{x.x,x.y,x.z,x.w};};
    oa::Skeleton skeleton;
    for(const auto& b:get_bones())
        skeleton.bones.push_back({b.name,b.parent_index,{v(b.bind_translation),q(b.bind_rotation),v(b.bind_scale)},{}});
    oa::Pose neutral;neutral.reset_to(skeleton);
    if(const auto* idle=find_animation("Idle"))for(const auto& c:idle->channels){
        if(c.bone_index<0||std::size_t(c.bone_index)>=neutral.local.size())continue;
        auto& t=neutral.local[c.bone_index];
        const auto& b=get_bones()[c.bone_index];
        t.t=v(sample_vec3(c.translation_keys,0.f,b.bind_translation));
        t.r=q(sample_quat(c.rotation_keys,0.f,b.bind_rotation));
        t.s=v(sample_vec3(c.scale_keys,0.f,b.bind_scale));
    }
    std::vector<Skeleton_Wake::Body_Box> boxes;
    for(const auto& part:get_hit_regions()){
        if(part.bone_index<0||size_t(part.bone_index)>=get_bones().size())continue;
        const auto& name=get_bones()[part.bone_index].name;
        if(name=="Arrow_Prop"||name=="Bowstring_Pull"||name=="Bow")continue;
        boxes.push_back({part.bone_index,{v(part.local_min),v(part.local_max)}});
    }
    m_skeleton_rise_rig=std::make_shared<Skeleton_Wake::Rise_Rig>(std::move(skeleton),std::move(neutral),std::move(boxes));
    return *m_skeleton_rise_rig;
}

bool Mob::set_skeleton_rest(Skeleton_Wake::Rest pose){
    if(!m_model||pose==Skeleton_Wake::Rest::None)return false;
    const auto& rig=m_model->skeleton_rise_rig();
    if(!rig.valid())return false;
    m_skeleton_rest=pose;
    m_skeleton_pose.reset();
    const auto box=rig.rest_bounds(pose);
    m_skeleton_lo={box.lo.x,box.lo.y,box.lo.z};
    m_skeleton_hi={box.hi.x,box.hi.y,box.hi.z};
    return true;
}

void Mob::set_skeleton_rise(float progress,const std::array<float,2>& ground,const std::array<float,3>& pickup){
    if(!has_skeleton_override()||progress<=0.f)return;
    if(!m_skeleton_pose)m_skeleton_pose=std::make_shared<oa::Pose>();
    const auto box=m_model->skeleton_rise_rig().sample(m_skeleton_rest,progress,ground,*m_skeleton_pose,pickup);
    m_skeleton_lo={box.lo.x,box.lo.y,box.lo.z};
    m_skeleton_hi={box.hi.x,box.hi.y,box.hi.z};
}

void Mob::clear_skeleton_pose() noexcept{
    m_skeleton_rest=Skeleton_Wake::Rest::None;
    m_skeleton_pose.reset();
}

void Mob::enable_boss_motion(Boss_Motion_Profile profile) {
    if (profile == Boss_Motion_Profile::None) disable_boss_motion();
    else m_boss_motion = std::make_shared<Boss_Motion_State>(profile);
}

void Mob::disable_boss_motion() noexcept {
    m_boss_motion.reset();
}

void Mob::set_knight_jump_pose(float compression, float tuck) noexcept {
    if (!m_boss_motion || m_boss_motion->profile != Boss_Motion_Profile::Knight) return;
    m_boss_motion->jump_compression = compression;
    m_boss_motion->jump_tuck = tuck;
}

std::array<glm::vec3, 2> Mob::knight_foot_probes(float width, bool walking) const {
    if (!m_model || !m_boss_motion || m_boss_motion->profile != Boss_Motion_Profile::Knight) return {};
    auto result = m_model->boss_motion_rig().knight_foot_probes(m_scale, width);
    const auto& motion = *m_boss_motion;
    if (walking && motion.stride_speed > .35f && m_scale > .01f) {
        const float stride = std::clamp(.61f * std::max(1.3f, m_scale * 1.12f) / m_scale, .32f, .82f) * m_scale;
        for (std::size_t i = 0; i < result.size(); ++i) {
            const float phase = std::fmod(motion.stride_cycle + .5f * static_cast<float>(i), 1.f);
            const float along = phase < .61f ? .5f - phase / .61f
                : -.5f + oa::smoothstep01((phase - .61f) / .39f);
            result[i].x += along * stride * motion.stride_lateral;
            result[i].z += along * stride * motion.stride_direction;
        }
    }
    return result;
}

void Mob::set_knight_stance(float delta_time, std::array<float, 2> ground, float width, bool active, bool airborne) {
    if (!m_boss_motion || m_boss_motion->profile != Boss_Motion_Profile::Knight) return;
    auto& motion = *m_boss_motion;
    const float gain = 1.f - std::exp(-22.f * std::max(0.f, delta_time));
    const float weight = active ? 1.f : 0.f;
    motion.stance_weight = std::lerp(motion.stance_weight, weight, gain);
    motion.terrain_air_weight = std::lerp(motion.terrain_air_weight, airborne ? 1.f : 0.f, gain);
    motion.stance_width = std::lerp(motion.stance_width, width, gain);
    for (std::size_t i = 0; i < ground.size(); ++i)
        motion.stance_ground[i] = std::lerp(motion.stance_ground[i], ground[i], gain);
}

void Mob::advance_boss_stride(float delta_time, glm::vec3 displacement, std::array<float, 2> ground) {
    if (!m_boss_motion || m_current_animation != "Walk" || !(delta_time > 0.f)) return;
    auto& motion = *m_boss_motion;
    const float root_rise = std::isfinite(displacement.y) ? std::clamp(displacement.y, -1.f, 1.f) : 0.f;
    displacement.y = 0.f;
    const float distance = glm::length(displacement);
    if (!std::isfinite(distance)) return;
    const float yaw = glm::radians(m_yaw_degrees);
    const float gain = 1.f - std::exp(-15.f * delta_time);
    if (distance > .0001f) {
        const float forward = glm::dot(displacement, glm::vec3(std::sin(yaw), 0.f, std::cos(yaw))) / distance;
        const float side = glm::dot(displacement, glm::vec3(std::cos(yaw), 0.f, -std::sin(yaw))) / distance;
        motion.stride_direction = std::lerp(motion.stride_direction, forward, gain);
        motion.stride_lateral = std::lerp(motion.stride_lateral, side, gain);
    }
    motion.stride_speed = std::lerp(motion.stride_speed, distance / delta_time, gain);
    motion.stride_cycle = std::fmod(motion.stride_cycle + distance / std::max(1.3f, m_scale * 1.12f), 1.f);
    // Коллизионная высота меняется сразу при проходе уступа, но
    // запомненная опора ног хранится в мировом пространстве.
    const float support_gain = root_rise > .55f ? gain * .48f : gain;
    for (std::size_t leg = 0; leg < ground.size(); ++leg) {
        // Пересчёт относительной высоты не сдвигает уже подтверждённую
        // опору в мире. Пока щуп мигает у ребра, кандидат не заменяет её.
        float& target = motion.target_ground[leg];
        float& candidate = motion.candidate_ground[leg];
        float& age = motion.candidate_time[leg];
        const float previous = motion.ground[leg] - root_rise;
        target -= root_rise;
        candidate -= root_rise;
        if (std::isfinite(ground[leg]) && std::abs(ground[leg] - target) > .055f) {
            if (std::abs(ground[leg] - candidate) > .075f) {
                candidate = ground[leg];
                age = 0.f;
            }
            age += delta_time;
            const float phase = std::fmod(motion.stride_cycle + .5f * static_cast<float>(leg), 1.f);
            const float delay = phase < .61f ? .115f : .075f;
            if (age >= delay) {
                target = candidate;
                age = 0.f;
            }
        } else age = 0.f;

        const float goal = std::clamp(target, -1.12f, .22f);
        const float change = std::clamp((goal - previous) * support_gain, -3.8f * delta_time, 3.8f * delta_time);
        motion.ground[leg] = previous + change;
    }
}

void Mob::sample_boss_motion(const Animation_Clip& clip, float time, oa::Pose& pose) const {
    const auto& motion = *m_boss_motion;
    auto& rig = m_model->boss_motion_rig();
    const bool walking = motion.profile == Boss_Motion_Profile::Knight && clip.name == "Walk";
    // Верх рыцаря следует за шагами по пройденной дистанции, а не
    // размахивает руками на постоянной скорости перед стеной.
    const auto* idle = motion.profile == Boss_Motion_Profile::Knight
        ? m_model->find_animation("Idle") : nullptr;
    const bool jumping = idle && clip.name == "Jump";
    rig.sample(jumping ? *idle : clip, jumping ? 0.f : walking ? motion.stride_cycle * clip.duration : time, pose);
    if (walking) rig.animate_stride(pose, motion.stride_cycle, motion.stride_speed,
        motion.stride_direction, motion.stride_lateral, m_scale, motion.ground);
    else if (jumping) rig.animate_knight_jump(pose, motion.jump_compression, motion.jump_tuck);
    else if (motion.profile == Boss_Motion_Profile::Knight) {
        rig.animate_knight_windup(pose, clip.name, time);
        if (idle) rig.guard_knight_free_arm(pose, *idle, clip.name);
    }
    else
        rig.animate_flight(pose, motion.profile, clip.name, time, clip.duration);
    if (motion.fade > 0.f && time < motion.fade && motion.outgoing.local.size() == pose.local.size()) {
        const float weight = oa::smoothstep01(time / motion.fade);
        for (std::size_t i = 0; i < pose.local.size(); ++i) {
            // Масштаб, например переключатель глаз Луны, не смешиваем:
            // два состояния лица не должны показываться одновременно.
            const auto scale = pose.local[i].s;
            pose.local[i] = oa::blend(motion.outgoing.local[i], pose.local[i], weight);
            pose.local[i].s = scale;
        }
    }
    if (idle && (clip.name == "Idle" || walking)) {
        // Между нулевой скоростью и шагом не щёлкаем между двумя позами:
        // вес стойки падает плавно. В падении убираем опору и сгибаем ноги.
        const float rest = walking ? 1.f - oa::smoothstep01(motion.stride_speed / 1.15f) : 1.f;
        const float air = motion.terrain_air_weight;
        rig.animate_knight_stance(pose, *idle, motion.stance_ground, motion.stance_width, m_scale,
            m_model->has_bounds() ? m_model->get_bounds_min().y : std::numeric_limits<float>::quiet_NaN(),
            motion.stance_weight * rest * (1.f - air));
        if (air > .001f) {
            thread_local oa::Pose airborne;
            rig.sample(*idle, 0.f, airborne);
            rig.animate_knight_jump(airborne, .08f, .54f);
            for (std::size_t i = 0; i < pose.local.size(); ++i)
                pose.local[i] = oa::blend(pose.local[i], airborne.local[i], air);
        }
    }
}

void Mob::play_animation(const std::string& name, bool loop) {
    if (m_current_animation == name) return; // уже играет — не сбрасываем время

    if (!m_model || !m_model->has_animation(name)) {
        LOG_WARN("Mob::play_animation: animation '" + name + "' not found");
        return;
    }

    if (m_boss_motion) {
        auto& motion = *m_boss_motion;
        if (const auto* previous = m_model->find_animation(m_current_animation)) {
            oa::Pose outgoing;
            sample_boss_motion(*previous, m_animation_time, outgoing);
            motion.outgoing = std::move(outgoing);
            // К моменту активного окна удара входящий клип имеет полный вес.
            motion.fade = (name == "Idle" || name == "Walk" || name.ends_with("_Idle") ||
                           name == "Moon_Swoop") ? .17f : .065f;
        }
        if (name == "Walk") {
            motion.stride_speed = 0.f;
            // Новый цикл начинает с уже принятой стойки, а не с высоты
            // ступени, оставшейся от давней попытки перемещения.
            motion.ground = motion.stance_ground;
            motion.target_ground = motion.candidate_ground = motion.ground;
            motion.candidate_time = {};
        }
    }
    m_current_animation = name;
    m_animation_time = 0.0f;
    m_loop = loop;
}

bool Mob::is_animation_finished() const {
    if (m_loop || m_current_animation.empty() || !m_model) return false;
    const Animation_Clip* clip = m_model->find_animation(m_current_animation);
    return clip && m_animation_time >= clip->duration;
}

glm::mat4 Mob::make_model_matrix(glm::vec3 position, float yaw_degrees,
                                  std::optional<float> roll_degrees) const {
    glm::mat4 model_matrix(1.0f);
    model_matrix = glm::translate(model_matrix, position);
    model_matrix = glm::rotate(model_matrix, glm::radians(yaw_degrees), glm::vec3(0.0f, 1.0f, 0.0f));
    const float roll=roll_degrees.value_or(m_roll_degrees);
    if (roll != 0.0f || m_pitch_degrees != 0.f) {
        model_matrix = glm::translate(model_matrix, glm::vec3(0.0f, m_roll_pivot_y, 0.0f));
        model_matrix = glm::rotate(model_matrix, glm::radians(roll), glm::vec3(0.0f, 0.0f, 1.0f));
        if (m_pitch_degrees != 0.f)
            model_matrix = glm::rotate(model_matrix, glm::radians(m_pitch_degrees), glm::vec3(1.f, 0.f, 0.f));
        model_matrix = glm::translate(model_matrix, glm::vec3(0.0f, -m_roll_pivot_y, 0.0f));
    }
    model_matrix = glm::scale(model_matrix, glm::vec3(m_scale));
    return model_matrix;
}

void Mob::seek_animation(float time) {
    if (!m_model || !std::isfinite(time)) return;
    if (const auto* clip = m_model->find_animation(m_current_animation))
        m_animation_time = std::clamp(time, 0.0f, clip->duration);
}

bool Mob::sample_joint_transforms(std::span<const int> joints,float time,glm::vec3 visual_position,
                                  float yaw_degrees,std::span<glm::mat4> world_frames,
                                  std::optional<float> roll_degrees) const {
    if (!m_model || joints.empty() || joints.size()!=world_frames.size()) return false;
    const auto& bones=m_model->get_bones();
    for (int joint:joints)
        if (joint<0 || static_cast<std::size_t>(joint)>=bones.size()) return false;
    const auto* clip=m_model->find_animation(m_current_animation);
    if (!clip) return false;
    thread_local std::vector<glm::mat4> skin;
    compute_bone_matrices(skin,clip,std::clamp(time,0.f,clip->duration));
    const auto model=make_model_matrix(visual_position,yaw_degrees,roll_degrees);
    for (std::size_t i=0;i<joints.size();++i) {
        const auto joint=joints[i];
        // Убираем inverse bind, чтобы вернуть трансформацию самого сустава.
        world_frames[i]=model*skin[joint]*glm::inverse(bones[joint].inverse_bind_matrix);
    }
    return true;
}

bool Mob::sample_joint_points(int bone,float time,glm::vec3 visual_position,float yaw_degrees,
                              std::span<const glm::vec3> local_points,std::span<glm::vec3> world_points,
                              std::optional<float> roll_degrees) const {
    glm::mat4 joint;
    if (local_points.size()!=world_points.size() ||
        !sample_joint_transforms(std::span{&bone,1},time,visual_position,yaw_degrees,
                                 std::span{&joint,1},roll_degrees)) return false;
    for (std::size_t i=0;i<local_points.size();++i)
        world_points[i]=glm::vec3(joint*glm::vec4(local_points[i],1.f));
    return true;
}

void Mob::update(float delta_time) {
    if (!m_model || m_current_animation.empty()) return;

    const Animation_Clip* clip = m_model->find_animation(m_current_animation);
    if (!clip || clip->duration <= 0.0f) return;

    m_animation_time += delta_time * m_animation_speed;
    if (m_boss_motion && m_animation_time >= m_boss_motion->fade)
        m_boss_motion->outgoing.local.clear();
    if (m_animation_time > clip->duration) {
        m_animation_time = m_loop ? std::fmod(m_animation_time, clip->duration) : clip->duration;
    }
}

std::shared_ptr<const OptiCraft::Vulkan::EntityRig> Mob_Model::visual_rig() const {
    using namespace OptiCraft::Vulkan;
    if (m_visual_rig) return m_visual_rig;
    auto rig=std::make_shared<EntityRig>();
    rig->order=m_bone_eval_order;
    rig->joints.resize(m_bones.size());
    for (size_t i=0;i<m_bones.size();++i) {
        auto& dst=rig->joints[i];const auto& src=m_bones[i];
        dst.parent=src.parent_index;
        std::copy_n(glm::value_ptr(src.root_parent_transform),16,dst.root_parent.begin());
        std::copy_n(glm::value_ptr(src.inverse_bind_matrix),16,dst.inverse_bind.begin());
    }
    m_visual_rig=rig;
    return rig;
}

void Mob::compute_bone_matrices(std::vector<glm::mat4>& out_skin_matrices,
    OptiCraft::Vulkan::EntityAnimationSample* capture) const {
    const Animation_Clip* clip = m_current_animation.empty() ? nullptr : m_model->find_animation(m_current_animation);
    compute_bone_matrices(out_skin_matrices, clip, m_animation_time,capture);
}

void Mob::compute_bone_matrices(std::vector<glm::mat4>& out_skin_matrices, const Animation_Clip* clip, float time,
    OptiCraft::Vulkan::EntityAnimationSample* capture) const {
    const std::vector<Mob_Bone>& bones = m_model->get_bones();
    out_skin_matrices.assign(bones.size(), glm::mat4(1.0f));
    if (bones.empty()) return;

    // Рабочие массивы переиспользуются между вызовами (на каждого моба каждый кадр раньше — 2 аллокации).
    thread_local std::vector<glm::mat4> global_matrices;
    global_matrices.assign(bones.size(), glm::mat4(1.0f));

    thread_local oa::Pose boss_pose;
    const oa::Pose* skeleton_pose=has_skeleton_override()
        ? (m_skeleton_pose?m_skeleton_pose.get():&m_model->skeleton_rise_rig().rest(m_skeleton_rest))
        : nullptr;
    const bool use_boss_motion = !skeleton_pose && m_boss_motion && clip && clip->name == m_current_animation;
    if (use_boss_motion) sample_boss_motion(*clip, time, boss_pose);

    // Канал клипа на кость за один проход по каналам (берётся ПЕРВЫЙ найденный, как и раньше):
    // вместо поиска по всем каналам для каждой кости — O(кости × каналы) -> O(каналы).
    thread_local std::vector<const Bone_Animation_Channel*> channel_of_bone;
    if (!use_boss_motion&&!skeleton_pose) channel_of_bone.assign(bones.size(), nullptr);
    if (clip && !use_boss_motion&&!skeleton_pose) {
        for (const Bone_Animation_Channel& channel : clip->channels) {
            if (channel.bone_index < 0 || static_cast<size_t>(channel.bone_index) >= bones.size()) continue;
            if (!channel_of_bone[channel.bone_index]) channel_of_bone[channel.bone_index] = &channel;
        }
    }

    // Скрытые кости (см. set_hidden_bones_matching): совпадение по имени и все потомки.
    // Порядок eval_order гарантирует, что родитель уже помечен, когда доходим до потомка.
    std::vector<bool> hidden(bones.size(), false);
    if (!m_hidden_bone_token.empty()) {
        const std::string token = to_lower_ascii(m_hidden_bone_token);
        for (const int bone_index : m_model->get_bone_eval_order()) {
            const Mob_Bone& bone = bones[bone_index];
            const bool parent_hidden = bone.parent_index >= 0 && hidden[bone.parent_index];
            hidden[bone_index] = parent_hidden || to_lower_ascii(bone.name).find(token) != std::string::npos;
        }
    }

    for (const int bone_index : m_model->get_bone_eval_order()) {
        const Mob_Bone& bone = bones[bone_index];

        glm::vec3 translation = bone.bind_translation;
        glm::quat rotation = bone.bind_rotation;
        glm::vec3 scale = bone.bind_scale;

        if (use_boss_motion||skeleton_pose) {
            const auto& local = (skeleton_pose?*skeleton_pose:boss_pose).local[bone_index];
            translation = {local.t.x, local.t.y, local.t.z};
            rotation = glm::quat{local.r.w, local.r.x, local.r.y, local.r.z};
            scale = {local.s.x, local.s.y, local.s.z};
        } else if (const Bone_Animation_Channel* channel_ptr = channel_of_bone[bone_index]) {
            const Bone_Animation_Channel& channel = *channel_ptr;
            if (!channel.translation_keys.empty()) translation = sample_vec3(channel.translation_keys, time, translation);
            if (!channel.rotation_keys.empty()) rotation = sample_quat(channel.rotation_keys, time, rotation);
            if (!channel.scale_keys.empty()) scale = sample_vec3(channel.scale_keys, time, scale);
        }

        for(size_t n=0;n<m_pose_offset_count;++n)
            if(m_pose_offsets[n].bone==bone_index)rotation=rotation*m_pose_offsets[n].rotation;
        if(m_spider_riding_pose&&!skeleton_pose)
            for(std::size_t i=0;i<m_spider_riding_joints.size();++i)
                if(m_spider_riding_joints[i]==bone_index)
                    rotation=Skeleton_Riding_Pose::limb_rotations()[i];
        if(m_bird_riding_pose&&!skeleton_pose)
            for(std::size_t i=0;i<m_bird_riding_joints.size();++i)
                if(m_bird_riding_joints[i]==bone_index)
                    rotation=Bird_Riding_Pose::limb_rotations()[i];
        if(m_cart_quadruped_pose&&!skeleton_pose){
            for(size_t i=0;i<m_cart_leg_joints.size();++i)if(m_cart_leg_joints[i]==bone_index){
                // Rigid leg segments tuck inward over the cart floor. No bone
                // scale, body scale or vertex changes; the normal bind pose
                // and boat pose are restored as soon as the cart releases it.
                translation=bone.bind_translation;
                translation.z=std::clamp(translation.z,-.27f,.27f);
                translation.y+=.07f;
                rotation=bone.bind_rotation*glm::angleAxis(glm::radians(i<2?12.f:-12.f),glm::vec3(1,0,0));
            }
        }
        if(m_boat_riding_pose&&!skeleton_pose){
            if(bone_index==m_boat_riding_joints[0]){
                translation=bone.bind_translation;
                translation.y-=m_boat_skeleton?.33f:.47f;
                rotation=bone.bind_rotation;
            }
            for(size_t i=1;i<m_boat_riding_joints.size();++i)
                if(bone_index==m_boat_riding_joints[i])
                    rotation=glm::angleAxis(i<=2?-glm::half_pi<float>():glm::half_pi<float>(),glm::vec3(1,0,0));
        }
        if (capture) {
            auto& joint=capture->joints[bone_index];
            joint.translation={translation.x,translation.y,translation.z};
            joint.rotation={rotation.w,rotation.x,rotation.y,rotation.z};
            joint.scale={scale.x,scale.y,scale.z};
            joint.hidden=hidden[bone_index];
        }
        const glm::mat4 local_matrix = glm::translate(glm::mat4(1.0f), translation) * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.0f), scale);
        // Для корневых костей — не identity, а полная трансформация предков
        // выше skin.joints (см. Mob_Bone::root_parent_transform). Для
        // остальных — обычное наследование через уже посчитанного родителя.
        const glm::mat4 parent_global = bone.parent_index >= 0 ? global_matrices[bone.parent_index] : bone.root_parent_transform;

        global_matrices[bone_index] = parent_global * local_matrix;
        if (hidden[bone_index]) {
            // Масштаб 0 в системе кости (до global): вершины схлопываются в сустав, а не в начало мира.
            out_skin_matrices[bone_index] = global_matrices[bone_index] *
                glm::scale(glm::mat4(1.0f), glm::vec3(0.0f)) * bone.inverse_bind_matrix;
        } else {
            out_skin_matrices[bone_index] = global_matrices[bone_index] * bone.inverse_bind_matrix;
        }
    }
}

namespace {
thread_local const Mob::EntitySink* entitySink=nullptr;
thread_local const Mob::GL_Entity_Sink* glEntitySink=nullptr;
}
Mob::ScopedEntitySink::ScopedEntitySink(const EntitySink& sink):previous_(entitySink){entitySink=&sink;}
Mob::ScopedEntitySink::ScopedEntitySink():previous_(entitySink){entitySink=nullptr;}
Mob::ScopedEntitySink::~ScopedEntitySink(){entitySink=previous_;}
Mob::Scoped_GL_Entity_Sink::Scoped_GL_Entity_Sink(const GL_Entity_Sink& sink):previous_(glEntitySink){glEntitySink=&sink;}
Mob::Scoped_GL_Entity_Sink::~Scoped_GL_Entity_Sink(){glEntitySink=previous_;}

void Mob::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient_intensity) const {
    if(!is_loaded())return;
    const auto* clip=m_current_animation.empty()?nullptr:m_model->find_animation(m_current_animation);
    render_pose(shader,view,projection,ambient_intensity,nullptr,clip,m_animation_time);
}

void Mob::render_at(const Shader& shader,const glm::mat4& view,const glm::mat4& projection,float ambient,
                    const glm::mat4& world,const std::string& clip_name,float time) const {
    if(!is_loaded())return;
    const auto* clip=m_model->find_animation(clip_name);
    render_pose(shader,view,projection,ambient,&world,clip,clip?std::clamp(time,0.f,clip->duration):0.f);
}

void Mob::render_pose(const Shader& shader,const glm::mat4& view,const glm::mat4& projection,float ambient_intensity,
                      const glm::mat4* world,const Animation_Clip* clip,float time) const {
    const glm::mat4 model_matrix=world?*world:make_model_matrix(m_position,m_yaw_degrees);

    // Optional visual data must never make a previously valid draw fail.
    std::shared_ptr<OptiCraft::Vulkan::EntityAnimationSample> animation;
    if (entitySink || glEntitySink) {
        try {
            animation=std::make_shared<OptiCraft::Vulkan::EntityAnimationSample>();
            animation->position={m_position.x,m_position.y,m_position.z};
            animation->yaw=m_yaw_degrees;animation->roll=m_roll_degrees;
            animation->pivot=m_roll_pivot_y;animation->scale=m_scale;animation->pitch=m_pitch_degrees;
            if(world){
                const auto t=glm::vec3((*world)[3]);
                const float scale=glm::length(glm::vec3((*world)[0]));
                if(std::isfinite(scale)&&scale>1e-5f){
                    const auto q=glm::normalize(glm::quat_cast(glm::mat3(*world)/scale));
                    animation->position={t.x,t.y,t.z};animation->scale=scale;
                    animation->quaternion_root=true;animation->root_rotation={q.w,q.x,q.y,q.z};
                }
            }
            if (!m_model->get_bones().empty()) {
                animation->rig=m_model->visual_rig();
                animation->joints.resize(m_model->get_bones().size());
            }
        } catch (const std::bad_alloc&) { animation.reset(); }
    }
    std::vector<glm::mat4> skin_matrices;
    compute_bone_matrices(skin_matrices,clip,time,animation.get());
    const bool has_skin = !skin_matrices.empty();
    if (!has_skin) skin_matrices.assign(1, glm::mat4(1.0f)); // шейдер всё равно ждёт непустой массив

    if(entitySink){
        OptiCraft::Vulkan::EntityDraw draw;
        draw.asset=m_model->vulkan_asset();
        std::copy_n(glm::value_ptr(model_matrix),16,draw.pose.model.begin());
        const auto count=has_skin?std::min(skin_matrices.size(),size_t(OptiCraft::Vulkan::EntityBones)):0;
        for(size_t i=0;i<count;++i)std::copy_n(glm::value_ptr(skin_matrices[i]),16,draw.pose.bones[i].begin());
        draw.pose.options={float(count),m_hurt_flash,ambient_intensity,0.f};
        draw.hiddenMaterial=m_hidden_material_token;
        draw.animation=std::move(animation);
        const auto armor=capture_armor();
        for(size_t i=0;i<armor.size();++i) {
            const auto& b=armor[i];
            draw.armor[i]={{b.center.x,b.center.y,b.center.z},{b.size.x,b.size.y,b.size.z},uint16_t(b.type),b.joint,b.shape,b.leather_color};
        }
        draw.motion={m_visual_identity.get(),{model_matrix[3].x,model_matrix[3].y,model_matrix[3].z}};
        (*entitySink)(std::move(draw));return;
    }
    GL_Draw draw;
    draw.model=m_model;
    draw.transform=model_matrix;
    draw.bones=std::move(skin_matrices);
    draw.has_skin=has_skin;
    draw.hurt_flash=m_hurt_flash;
    draw.hidden_material=m_hidden_material_token;
    draw.armor=capture_armor();
    if(glEntitySink){
        draw.animation=std::move(animation);
        draw.motion={m_visual_identity.get(),{model_matrix[3].x,model_matrix[3].y,model_matrix[3].z}};
        (*glEntitySink)(std::move(draw));return;
    }
    render_gl_draw(draw,shader,view,projection,ambient_intensity);
}

namespace {
using OptiCraft::Vulkan::EntityAnimationSample;
// Interpolate local TRS, then evaluate the original hierarchy and inverse bind
// transforms. Linear interpolation of final skin matrices would shorten limbs.
float shortest_angle(float a,float b,float t) noexcept {
    return a+std::remainder(b-a,360.f)*t;
}
glm::vec3 vec3_of(const std::array<float,3>& a) {return {a[0],a[1],a[2]};}
glm::quat quat_of(const std::array<float,4>& a) {return {a[0],a[1],a[2],a[3]};}
bool finite3(const std::array<float,3>& a) {
    return std::all_of(a.begin(),a.end(),[](float f){return std::isfinite(f);});
}
bool valid_quat(const glm::quat& q) {
    const float n=glm::dot(q,q);return std::isfinite(n)&&n>1e-12f;
}
bool sample_root(const EntityAnimationSample& a,const EntityAnimationSample& b,float t,glm::mat4& result) {
    if (!finite3(a.position)||!finite3(b.position)) return false;
    if(a.quaternion_root||b.quaternion_root){
        if(!a.quaternion_root||!b.quaternion_root||!std::isfinite(a.scale)||!std::isfinite(b.scale))return false;
        const auto qa=quat_of(a.root_rotation),qb=quat_of(b.root_rotation);
        if(!valid_quat(qa)||!valid_quat(qb))return false;
        const auto pos=glm::mix(vec3_of(a.position),vec3_of(b.position),t);
        result=glm::translate(glm::mat4(1.f),pos)*glm::mat4_cast(glm::normalize(glm::slerp(qa,qb,t)));
        result=glm::scale(result,glm::vec3(glm::mix(a.scale,b.scale,t)));
        return true;
    }
    for(float f:{a.yaw,a.roll,a.pivot,a.scale,a.pitch,b.yaw,b.roll,b.pivot,b.scale,b.pitch})
        if(!std::isfinite(f)) return false;
    const float yaw=shortest_angle(a.yaw,b.yaw,t),roll=shortest_angle(a.roll,b.roll,t);
    const float pitch=shortest_angle(a.pitch,b.pitch,t);
    if(!std::isfinite(yaw)||!std::isfinite(roll)||!std::isfinite(pitch)) return false;
    const float pivot=glm::mix(a.pivot,b.pivot,t);
    result=glm::translate(glm::mat4(1.f),glm::mix(vec3_of(a.position),vec3_of(b.position),t));
    result=glm::rotate(result,glm::radians(yaw),glm::vec3(0,1,0));
    if(roll!=0.f||pitch!=0.f) {
        result=glm::translate(result,glm::vec3(0,pivot,0));
        result=glm::rotate(result,glm::radians(roll),glm::vec3(0,0,1));
        if (pitch != 0.f) result=glm::rotate(result,glm::radians(pitch),glm::vec3(1,0,0));
        result=glm::translate(result,glm::vec3(0,-pivot,0));
    }
    result=glm::scale(result,glm::vec3(glm::mix(a.scale,b.scale,t)));
    return true;
}
bool sample_skeleton(const EntityAnimationSample& a,const EntityAnimationSample& b,float t,
    std::vector<glm::mat4>& skin) {
    if(!a.rig||a.rig!=b.rig||a.joints.size()!=b.joints.size()||b.joints.empty()) return false;
    const auto& rig=*b.rig;const size_t count=b.joints.size();
    if(rig.joints.size()!=count||rig.order.size()!=count) return false;
    thread_local std::vector<glm::mat4> global;
    try {global.resize(count);skin.resize(count);} catch(const std::bad_alloc&) {return false;}
    // The rig was validated by the same loader used by compute_bone_matrices.
    for(int i:rig.order) {
        const auto& x=a.joints[i];const auto& y=b.joints[i];const auto& joint=rig.joints[i];
        auto q0=quat_of(x.rotation),q1=quat_of(y.rotation);
        if(!finite3(x.translation)||!finite3(y.translation)||!finite3(x.scale)||!finite3(y.scale)||
           !valid_quat(q0)||!valid_quat(q1)) return false;
        // Keep authored endpoints; shortest-arc normalized SLERP between them.
        const auto q=t<=0.f?q0:(x.rotation==y.rotation?q1:glm::normalize(glm::slerp(glm::normalize(q0),glm::normalize(q1),t)));
        const auto local=glm::translate(glm::mat4(1.f),glm::mix(vec3_of(x.translation),vec3_of(y.translation),t))*
            glm::mat4_cast(q)*glm::scale(glm::mat4(1.f),glm::mix(vec3_of(x.scale),vec3_of(y.scale),t));
        global[i]=(joint.parent>=0?global[joint.parent]:glm::make_mat4(joint.root_parent.data()))*local;
        // Visibility is discrete and always follows the current tick; hidden
        // parents still supply their ordinary transform to their children.
        skin[i]=(y.hidden?global[i]*glm::scale(glm::mat4(1.f),glm::vec3(0.f)):global[i])*
            glm::make_mat4(joint.inverse_bind.data());
    }
    return true;
}
template<class Draw>
bool can_sample(const Draw& draw,float alpha) {
    return draw.motion.matched&&draw.animation&&draw.previous_animation&&std::isfinite(alpha)&&alpha<1.f;
}
}

void Mob::interpolate_vulkan_draw(OptiCraft::Vulkan::EntityDraw& draw,float alpha) {
    const auto offset=draw.motion.offset_at(alpha);
    for(size_t axis=0;axis<3;++axis) draw.pose.model[12+axis]+=offset[axis];
    if(!can_sample(draw,alpha)) return;
    const float t=std::clamp(alpha,0.f,1.f);
    const auto& a=*draw.previous_animation;const auto& b=*draw.animation;
    glm::mat4 root;
    if(sample_root(a,b,t,root)) std::copy_n(glm::value_ptr(root),16,draw.pose.model.begin());
    thread_local std::vector<glm::mat4> skin;
    if(draw.interpolate_skeleton&&draw.pose.options[0]>0.f&&sample_skeleton(a,b,t,skin)) {
        const size_t count=std::min(skin.size(),size_t(OptiCraft::Vulkan::EntityBones));
        for(size_t i=0;i<count;++i) std::copy_n(glm::value_ptr(skin[i]),16,draw.pose.bones[i].begin());
    }
}

void Mob::emit_vulkan_armor(const OptiCraft::Vulkan::EntityDraw& body,const EntitySink& sink) {
    using namespace OptiCraft::Vulkan;
    if(!body.asset||!std::any_of(body.armor.begin(),body.armor.end(),[](const auto& b){return b.type!=0;}))return;
    // Each material owns one immutable cube. The entity batcher instances these
    // across mobs; no geometry or textures are allocated per frame.
    static const auto assets=[]{
        std::array<std::shared_ptr<const EntityAsset>,14> result;
        for(size_t variant=0;variant<result.size();++variant){
            const size_t material=variant%7;const bool helmet=variant>=7;
            auto a=std::make_shared<EntityAsset>();
            for(size_t i=helmet?36*8:0;i<(helmet?armor_geometry.size():36*8);i+=8){
                const auto* v=armor_geometry.data()+i;
                EntityVertex vertex{};
                std::copy_n(v,3,vertex.position);std::copy_n(v+3,3,vertex.normal);std::copy_n(v+6,2,vertex.uv);
                a->indices.push_back(uint32_t(a->vertices.size()));a->vertices.push_back(vertex);
            }
            EntityTexture texture;
            texture.width=texture.height=16;
            const auto pixels=Mob_Armor_Texture::tile(unsigned(material));
            texture.rgba.assign(pixels.begin(),pixels.end());
            a->textures.push_back(std::move(texture));
            a->primitives.push_back({0,uint32_t(a->indices.size()),0,"armor"});
            result[variant]=std::move(a);
        }
        return result;
    }();
    const auto root=glm::make_mat4(body.pose.model.data());
    for(const auto& b:body.armor){
        if(!b.type)continue;
        EntityDraw piece{};
        piece.asset=assets[armor_material_index(Block_Types(b.type),b.leather_color)+(b.shape?7:0)];
        const auto tint=armor_tint(Block_Types(b.type),b.leather_color);piece.pose.material_tint={tint.r,tint.g,tint.b,1.f};
        auto jointRoot=root;
        if(b.joint>=0&&size_t(b.joint)<EntityBones&&float(b.joint)<body.pose.options[0])
            jointRoot*=glm::make_mat4(body.pose.bones[size_t(b.joint)].data());
        const auto model=glm::scale(glm::translate(jointRoot,glm::make_vec3(b.center.data())),glm::make_vec3(b.size.data()));
        std::copy_n(glm::value_ptr(model),16,piece.pose.model.begin());
        piece.pose.options=body.pose.options;piece.pose.options[0]=0.f;
        sink(std::move(piece));
    }
}

void Mob::render_gl_draw(const GL_Draw& draw,const Shader& shader,const glm::mat4& view,
                         const glm::mat4& projection,float ambient_intensity,const glm::mat4* transform_override,float alpha,
                         const glm::vec3& viewer,const glm::vec4& held) {
    if(!draw.model || !draw.model->ensure_gl_uploaded()) return;
    shader.use();
    auto transform=transform_override?*transform_override:draw.transform;
    if(!transform_override) {
        const auto offset=draw.motion.offset_at(alpha);
        transform[3]+=glm::vec4(offset[0],offset[1],offset[2],0.f);
    }
    const auto* bones=&draw.bones;
    thread_local std::vector<glm::mat4> sampled;
    if(!transform_override&&can_sample(draw,alpha)) {
        const float t=std::clamp(alpha,0.f,1.f);
        sample_root(*draw.previous_animation,*draw.animation,t,transform);
        if(draw.interpolate_skeleton&&draw.has_skin&&sample_skeleton(*draw.previous_animation,*draw.animation,t,sampled)) bones=&sampled;
    }
    shader.set_mat4("model", transform);
    shader.set_mat4("view", view);
    shader.set_mat4("projection", projection);
    shader.set_int("has_skin", draw.has_skin ? 1 : 0);
    shader.set_mat4_array("bones", *bones);
    shader.set_float("ambient", ambient_intensity);
    shader.set_float("hurt_flash", draw.hurt_flash);
    shader.set_vec3("material_tint",glm::vec3(1.f));
    shader.set_int("world_light",draw.world_light);
    shader.set_vec3("light_viewer",viewer);
    shader.set_vec4("held_light",held);

    if (Texture* albedo = draw.model->get_texture("albedo")) {
        albedo->bind(0);
        shader.set_int("albedo_texture", 0);
    }

    glBindVertexArray(draw.model->get_vao());
    const auto& ranges = draw.model->get_primitive_ranges();
    if (ranges.empty()) {
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(draw.model->get_index_count()), GL_UNSIGNED_INT, nullptr);
    } else {
        for (const auto& range : ranges) {
            if (!draw.hidden_material.empty() &&
                range.material_name.find(draw.hidden_material) != std::string::npos) continue;
            Texture* tex = draw.model->get_texture(range.texture_role);
            if (!tex) tex = draw.model->get_texture("albedo");
            if (tex) { tex->bind(0); shader.set_int("albedo_texture", 0); }
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(range.index_count), GL_UNSIGNED_INT,
                           reinterpret_cast<const void*>(range.first_index * sizeof(uint32_t)));
        }
    }
    glBindVertexArray(0);
    if(std::any_of(draw.armor.begin(),draw.armor.end(),[](const auto& box){return box.type!=Block_Types::Air;})) {
        // Armor uses unskinned boxes, so bone uniforms are irrelevant.
        shader.set_int("albedo_texture",0);
        for(const auto& box:draw.armor){
            auto jointRoot=transform;
            if(box.joint>=0&&draw.has_skin&&size_t(box.joint)<bones->size())jointRoot*=(*bones)[size_t(box.joint)];
            draw_armor_box(shader,jointRoot,box);
        }
        shader.set_vec3("material_tint",glm::vec3(1.f));
        glBindVertexArray(0);
    }
}

std::array<Mob::GL_Armor_Box,12> Mob::capture_armor() const {
    if(!m_anthropomorphic) return {};
    const auto* eq=equipment();
    if(!eq) return {};
    bool any=false;
    for(size_t i=size_t(Mob_Equipment_Slot::Helmet);i<eq->slots.size();++i) any=any||!eq->slots[i].is_empty();
    if(!any) return {};
    // A rigid armor section follows the dominant bind-space bone of the
    // underlying voxel body. Use the existing per-model hit-region cache.
    if(m_model&&m_model->get_bones().size()<=OptiCraft::Vulkan::EntityBones){
        std::array<ArmorBox,12> fitted{};size_t count=0;
        bool headFound=false,bodyFound=false,legFound=false;
        const auto& rig=m_model->get_bones();
        for(const auto& region:m_model->get_hit_regions()){
            if(region.bone_index<0||size_t(region.bone_index)>=rig.size())continue;
            const auto name=to_lower_ascii(rig[size_t(region.bone_index)].name);
            const auto localCenter=(region.local_min+region.local_max)*.5f;
            const auto half=(region.local_max-region.local_min)*.5f;
            const auto& bind=region.bind_joint_matrix;
            const auto center=glm::vec3(bind*glm::vec4(localCenter,1.f));
            glm::vec3 extent{};
            for(int axis=0;axis<3;++axis)extent+=glm::abs(glm::vec3(bind[axis]))*half[axis];
            const auto low=center-extent,high=center+extent;
            if(glm::any(glm::lessThanEqual(extent,glm::vec3(.008f)))||glm::any(glm::greaterThan(extent,glm::vec3(2.f))))continue;
            auto append=[&](Mob_Equipment_Slot slot,float bottom,float top,float pad,uint8_t shape=0,float widthFraction=1.f){
                const auto type=eq->get(slot).type;
                if(type==Block_Types::Air||count==fitted.size())return;
                auto lo=low,hi=high;
                lo.x=center.x-extent.x*widthFraction;hi.x=center.x+extent.x*widthFraction;
                lo.y=glm::mix(low.y,high.y,bottom);hi.y=glm::mix(low.y,high.y,top);
                fitted[count++]={(lo+hi)*.5f,hi-lo+glm::vec3(pad*2.f),type,int8_t(region.bone_index),shape,eq->get(slot).leather_color};
            };
            if(name=="head"||name=="skull"){
                headFound=true;append(Mob_Equipment_Slot::Helmet,0,1,.035f,1);
            }else if(name=="body"||name=="torso"||(name=="root"&&rig.size()>8)){
                bodyFound=true;
                // The archer root includes the cloth/hip trim and shoulders;
                // independently animated sleeves must not inflate its cuirass.
                append(Mob_Equipment_Slot::Chestplate,name=="root"?.24f:0.f,1,.035f,0,name=="root"?.60f:1.f);
            }else if(name.find("forearm")!=std::string::npos||name.find("hand")!=std::string::npos){
                continue;
            }else if(name.find("arm")!=std::string::npos){
                append(Mob_Equipment_Slot::Chestplate,.62f,1,.027f);
            }else if(name.find("thigh")!=std::string::npos){
                legFound=true;append(Mob_Equipment_Slot::Leggings,0,1,.025f);
            }else if(name.find("shin")!=std::string::npos){
                legFound=true;append(Mob_Equipment_Slot::Leggings,.43f,1,.025f);
                append(Mob_Equipment_Slot::Boots,0,.43f,.036f);
            }else if(name.find("leg")!=std::string::npos){
                legFound=true;append(Mob_Equipment_Slot::Leggings,.27f,1,.025f);
                append(Mob_Equipment_Slot::Boots,0,.27f,.036f);
            }
        }
        if(headFound&&bodyFound&&legFound)return fitted;
    }
    glm::vec3 lo(-0.3f, 0.0f, -0.15f), hi(0.3f, 1.8f, 0.15f);
    (void)get_local_bounds(lo, hi);
    const float width = std::max(0.55f, hi.x - lo.x);
    const float depth = std::max(0.25f, hi.z - lo.z);
    const float height = std::max(1.6f, hi.y - lo.y);
    const float cx = 0.5f * (lo.x + hi.x);
    const float cz = 0.5f * (lo.z + hi.z);
    const float foot_y = lo.y;
    const float head_h = height * 0.26f;
    const float torso_h = height * 0.36f;
    const float leg_h = height * 0.28f;
    const float boot_h = height * 0.13f;

    const ArmorBox helmet{{cx, foot_y + height - head_h * 0.52f, cz}, {width * 0.98f, head_h * 0.92f, depth * 1.45f}, eq->get(Mob_Equipment_Slot::Helmet).type,-1,1,eq->get(Mob_Equipment_Slot::Helmet).leather_color};
    const ArmorBox chest{{cx, foot_y + boot_h + leg_h + torso_h * 0.50f, cz}, {width * 1.10f, torso_h, depth * 1.55f}, eq->get(Mob_Equipment_Slot::Chestplate).type,-1,0,eq->get(Mob_Equipment_Slot::Chestplate).leather_color};
    const ArmorBox legs{{cx, foot_y + boot_h + leg_h * 0.50f, cz}, {width * 1.02f, leg_h, depth * 1.45f}, eq->get(Mob_Equipment_Slot::Leggings).type,-1,0,eq->get(Mob_Equipment_Slot::Leggings).leather_color};
    const Block_Types bootsType = eq->get(Mob_Equipment_Slot::Boots).type;
    const ArmorBox bootL{{cx - width * 0.19f, foot_y + boot_h * 0.50f, cz}, {width * 0.34f, boot_h, depth * 0.68f}, bootsType,-1,0,eq->get(Mob_Equipment_Slot::Boots).leather_color};
    const ArmorBox bootR{{cx + width * 0.19f, foot_y + boot_h * 0.50f, cz}, {width * 0.34f, boot_h, depth * 0.68f}, bootsType,-1,0,eq->get(Mob_Equipment_Slot::Boots).leather_color};

    return {helmet,chest,legs,bootL,bootR};
}

bool Mob::get_local_bounds(glm::vec3& out_min, glm::vec3& out_max) const {
    if (!is_loaded()) return false;
    if(has_skeleton_override()){out_min=m_skeleton_lo;out_max=m_skeleton_hi;return true;}

    if (!m_model->has_bounds()) {
        const std::vector<Mob_Vertex>& vertices = m_model->get_cpu_vertices();
        if (vertices.empty()) return false;

        // Габариты берём в позе Idle в t=0 (если такого клипа нет — в bind-позе): в ней моб стоит
        // ровно, а размах ног/головы при ходьбе хитбокс не раздувает.
        const Animation_Clip* pose = m_model->find_animation("Idle");
        std::vector<glm::mat4> skin;
        compute_bone_matrices(skin, pose, 0.0f);
        const bool has_skin = !skin.empty();

        // Защита от битых моделей: вершины, которые скиннинг унёс дальше k_max_extent блоков от
        // начала координат моба (сломанный экспорт FBX->glTF, см. предупреждения «bind-pose
        // sanity check» при загрузке), в габариты не входят — иначе хитбокс стал бы огромным.
        constexpr float k_max_extent = 8.0f;
        int used_vertices = 0;
        glm::vec3 lo(1e30f), hi(-1e30f);
        for (const Mob_Vertex& v : vertices) {
            glm::vec4 p(v.position, 1.0f);
            if (has_skin) {
                glm::mat4 m(0.0f);
                for (int i = 0; i < 4; ++i) {
                    const float w = v.joint_weights[i];
                    const int j = v.joint_indices[i];
                    if (w > 0.0f && j >= 0 && j < static_cast<int>(skin.size())) m += skin[j] * w;
                }
                p = m * p;
            }
            const glm::vec3 q(p);
            if (std::abs(q.x) > k_max_extent || std::abs(q.y) > k_max_extent || std::abs(q.z) > k_max_extent) continue;
            lo = glm::min(lo, q);
            hi = glm::max(hi, q);
            ++used_vertices;
        }
        if (used_vertices < 8) return false;
        if (!(lo.x < hi.x && lo.y < hi.y && lo.z < hi.z)) return false;
        m_model->set_bounds(lo, hi);
        LOG_INFO("Mob: model bounds min(" + std::to_string(lo.x) + ", " + std::to_string(lo.y) + ", " + std::to_string(lo.z) +
                 ") max(" + std::to_string(hi.x) + ", " + std::to_string(hi.y) + ", " + std::to_string(hi.z) + ")");
    }

    out_min = m_model->get_bounds_min();
    out_max = m_model->get_bounds_max();
    return true;
}

std::shared_ptr<const Beacon_Arrow::Body> Mob::capture_beacon_body(float remaining) const {
    if(!(remaining>0.f)||!is_loaded())return {};
    try {
        auto body=std::make_shared<Beacon_Arrow::Body>();
        body->actor=m_visual_identity.get();body->remaining=remaining;
        const auto model=make_model_matrix(m_position,m_yaw_degrees);
        const auto append=[&](glm::vec3 low,glm::vec3 high,const glm::mat4& at){
            if(body->count>=Beacon_Arrow::Body::cap||low.x>=high.x||low.y>=high.y||low.z>=high.z)return;
            auto& part=body->parts[body->count++];
            for(unsigned k=0;k<part.size();++k){
                const glm::vec3 p(k&1u?high.x:low.x,k&2u?high.y:low.y,k&4u?high.z:low.z);
                part[k]=glm::vec3(at*glm::vec4(p,1.f));
            }
        };
        const auto& regions=m_model->get_hit_regions();
        if(!regions.empty()){
            std::vector<glm::mat4> pose;compute_bone_matrices(pose);
            for(const auto& region:regions){
                const auto i=static_cast<std::size_t>(region.bone_index);
                if(i<pose.size())append(region.local_min,region.local_max,model*pose[i]*region.bind_joint_matrix);
            }
        }
        if(body->count==0) {
            glm::vec3 lo,hi;
            if(get_local_bounds(lo,hi)) {
                // Unrigged models use three actual geometry slices, not a global
                // collision box or a marker for nearby entities.
                const auto& vertices=m_model->get_cpu_vertices();
                for(unsigned s=0;s<3;++s){
                    const float y1=glm::mix(lo.y,hi.y,float(s)/3.f),y2=glm::mix(lo.y,hi.y,float(s+1)/3.f);
                    glm::vec3 a(1.e9f),b(-1.e9f);
                    for(const auto& vertex:vertices) {
                        const auto p=vertex.position;
                        if(p.y>=y1-.002f&&p.y<=y2+.002f){a=glm::min(a,p);b=glm::max(b,p);}
                    }
                    if(a.x<b.x&&a.z<b.z){a.y=y1;b.y=y2;append(a,b,model);}
                }
                if(body->count==0)append(lo,hi,model);
            }
        }
        return body->count?body:nullptr;
    }catch(const std::bad_alloc&){return {};}
}

Mob_Hit_Result Mob::raycast_body_part(const glm::vec3& origin, const glm::vec3& dir, float max_distance) const {
    Mob_Hit_Result best;
    if (!is_loaded()) return best;
    // Very cheap broad phase: for most mobs no animation/bone evaluation at all.
    glm::vec3 broad_low, broad_high;
    if (get_local_bounds(broad_low, broad_high)) {
        const float model_radius = std::max(glm::length(broad_low), glm::length(broad_high)) * std::abs(m_scale) + 0.75f;
        const glm::vec3 separation = m_position - origin;
        const float reach_radius = max_distance + model_radius;
        if (glm::dot(separation, separation) > reach_radius * reach_radius) return best;
    }
    const glm::mat4 model = make_model_matrix(m_position, m_yaw_degrees);
    constexpr float margin = 0.10f;
    const auto evaluate = [&](const glm::vec3& low, const glm::vec3& high,
                              const glm::mat4& transform, Mob_Hit_Zone zone) {
        glm::vec3 min_world(1e30f), max_world(-1e30f);
        for (int corner = 0; corner < 8; ++corner) {
            const glm::vec3 pt((corner & 1) ? high.x : low.x,
                               (corner & 2) ? high.y : low.y,
                               (corner & 4) ? high.z : low.z);
            const glm::vec3 p(transform * glm::vec4(pt, 1.0f));
            min_world = glm::min(min_world, p);
            max_world = glm::max(max_world, p);
        }
        const float hit = mob_ray_aabb(origin, dir, min_world - glm::vec3(margin),
                                       max_world + glm::vec3(margin), max_distance);
        if (hit >= 0.0f && (best.distance < 0.0f || hit < best.distance - 1e-4f ||
            (std::abs(hit - best.distance) < 1e-4f &&
             mob_hit_zone_damage_multiplier(zone) > mob_hit_zone_damage_multiplier(best.zone)))) {
            best.distance = hit;
            best.zone = zone;
        }
    };
    const auto& regions = m_model->get_hit_regions();
    if (!regions.empty()) {
        std::vector<glm::mat4> pose;
        compute_bone_matrices(pose);
        for (const auto& region : regions) {
            const size_t i = static_cast<size_t>(region.bone_index);
            if (i >= pose.size()) continue;
            // pose[i] = current_joint_global * inverse_bind; restore joint-global.
            const glm::mat4 joint = model * pose[i] * region.bind_joint_matrix;
            evaluate(region.local_min, region.local_max, joint, region.zone);
        }
        return best;
    }
    // No skin (horse and unrigged future mobs): split true geometry into body levels.
    glm::vec3 low, high;
    if (!get_local_bounds(low, high)) return best;
    const float h = high.y - low.y;
    if (h <= 0.0f) return best;
    glm::vec3 part_low = low, part_high = high;
    part_high.y = low.y + h * 0.33f;
    evaluate(part_low, part_high, model, Mob_Hit_Zone::Leg);
    part_low.y = part_high.y;
    part_high.y = low.y + h * 0.78f;
    evaluate(part_low, part_high, model, Mob_Hit_Zone::Torso);
    part_low.y = part_high.y;
    part_high.y = high.y;
    evaluate(part_low, part_high, model, Mob_Hit_Zone::Head);
    return best;
}

// Simple collision-aware 3D locomotion usable by any new flying mob type.
// Navigation/obstacle planning is separate; this is only the physical step.
void Mob::move_flying(float dt, const glm::vec3& desired_velocity,
                      const std::function<bool(const glm::vec3&)>& collides) {
    if (m_movement_mode != Movement_Mode::Flying || dt <= 0.0f) return;
    dt = std::min(dt, 0.05f);
    const float factor = 1.0f - std::exp(-6.0f * dt);
    m_flight_velocity += (desired_velocity - m_flight_velocity) * factor;
    glm::vec3 candidate = m_position;
    for (int axis = 0; axis < 3; ++axis) {
        candidate[axis] += m_flight_velocity[axis] * dt;
        if (collides(candidate)) {
            candidate[axis] = m_position[axis];
            m_flight_velocity[axis] = 0.0f;
        }
    }
    m_position = candidate;
    const glm::vec2 planar(m_flight_velocity.x, m_flight_velocity.z);
    if (glm::dot(planar, planar) > 0.02f) {
        m_yaw_degrees = glm::degrees(std::atan2(m_flight_velocity.x, m_flight_velocity.z));
    }
}

void Mob::navigate_flying(float dt, const glm::vec3& target, float speed, float width, float height,
                          Mob_Nav::Agent& agent, Mob_Nav::System& nav, const Chunk_Manager& chunks) {
    set_movement_mode(Movement_Mode::Flying);
    const auto steer=agent.steer(nav,chunks,dt,get_position(),target,width,height,Mob_Nav::Travel::Flying,1);
    move_flying(dt,steer.direction*speed,[&](const glm::vec3& feet) {
        return !nav.passable(chunks,feet,width,height,Mob_Nav::Travel::Flying);
    });
    if (glm::length(glm::vec2(steer.direction.x,steer.direction.z))>0.05f)
        set_yaw_degrees(glm::degrees(std::atan2(steer.direction.x,steer.direction.z)));
}
