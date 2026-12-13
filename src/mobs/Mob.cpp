#include "mobs/Mob.h"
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
    std::array<GLuint, 5> textures{};
    bool ready = false;
    uint64_t epoch = 0;
};
Armor_Render_State& armor_state(){ static Armor_Render_State s; return s; }
GLuint make_color_texture(unsigned char r,unsigned char g,unsigned char b){
    GLuint id=0; const unsigned char pixel[4]{r,g,b,255};
    glGenTextures(1,&id); if(!id) return 0; glBindTexture(GL_TEXTURE_2D,id);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
    glBindTexture(GL_TEXTURE_2D,0); return id;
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
bool ensure_armor_resources(){
    const auto epoch=Mob_Model::gl_owner_epoch();
    if(!epoch) return false;
    auto& s=armor_state();
    if(s.epoch!=epoch) {s={};s.epoch=epoch;}
    if(s.ready) return true;
    constexpr float v[]={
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
    glGenVertexArrays(1,&s.vao); glGenBuffers(1,&s.vbo);
    if(!s.vao || !s.vbo) {release_armor_resources(s);return false;}
    glBindVertexArray(s.vao); glBindBuffer(GL_ARRAY_BUFFER,s.vbo); glBufferData(GL_ARRAY_BUFFER,sizeof(v),v,GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)(3*sizeof(float)));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)(6*sizeof(float)));
    glBindVertexArray(0);
    s.textures[0]=make_color_texture(120,78,54);   // leather
    s.textures[1]=make_color_texture(232,195,56);  // gold
    s.textures[2]=make_color_texture(187,191,198); // iron/chain
    s.textures[3]=make_color_texture(92,219,217);  // diamond
    s.textures[4]=make_color_texture(126,126,126); // fallback
    if(std::any_of(s.textures.begin(),s.textures.end(),[](GLuint id){return id==0;})) {release_armor_resources(s);return false;}
    s.ready=true;return true;
}
int armor_material_index(Block_Types type){
    switch(type){
        case Block_Types::Leather_Helmet: case Block_Types::Leather_Chestplate: case Block_Types::Leather_Leggings: case Block_Types::Leather_Boots: return 0;
        case Block_Types::Gold_Helmet: case Block_Types::Gold_Chestplate: case Block_Types::Gold_Leggings: case Block_Types::Gold_Boots: return 1;
        case Block_Types::Iron_Helmet: case Block_Types::Iron_Chestplate: case Block_Types::Iron_Leggings: case Block_Types::Iron_Boots: return 2;
        case Block_Types::Diamond_Helmet: case Block_Types::Diamond_Chestplate: case Block_Types::Diamond_Leggings: case Block_Types::Diamond_Boots: return 3;
        default: return 4;
    }
}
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
    glBindTexture(GL_TEXTURE_2D, s.textures[armor_material_index(box.type)]);
    glBindVertexArray(s.vao);
    glDrawArrays(GL_TRIANGLES,0,36);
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
    // Общий кэш моделей по пути к файлу: у 50 зомби на карте — одна Mob_Model
    // и одни GPU-буферы на всех, у каждого Mob своё только состояние анимации.
    auto& cache = model_cache();

    if (const auto it = cache.find(glb_path); it != cache.end()) {
        m_model = it->second;
        return m_model->is_loaded();
    }

    auto model = Mob_Model::create();
    if (!model->load_from_file(glb_path)) {
        return false;
    }
    cache[glb_path] = model;
    m_model = model;
    return true;
}

int Mob::bone_index(const char* name) const {
    if(!m_model)return -1;
    const auto& bones=m_model->get_bones();
    for(size_t i=0;i<bones.size();++i)if(bones[i].name==name)return int(i);
    return -1;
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

void Mob::play_animation(const std::string& name, bool loop) {
    if (m_current_animation == name) return; // уже играет — не сбрасываем время

    if (!m_model || !m_model->has_animation(name)) {
        LOG_WARN("Mob::play_animation: animation '" + name + "' not found");
        return;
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

void Mob::update(float delta_time) {
    if (!m_model || m_current_animation.empty()) return;

    const Animation_Clip* clip = m_model->find_animation(m_current_animation);
    if (!clip || clip->duration <= 0.0f) return;

    m_animation_time += delta_time * m_animation_speed;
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

    // Канал клипа на кость за один проход по каналам (берётся ПЕРВЫЙ найденный, как и раньше):
    // вместо поиска по всем каналам для каждой кости — O(кости × каналы) -> O(каналы).
    thread_local std::vector<const Bone_Animation_Channel*> channel_of_bone;
    channel_of_bone.assign(bones.size(), nullptr);
    if (clip) {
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

        if (const Bone_Animation_Channel* channel_ptr = channel_of_bone[bone_index]) {
            const Bone_Animation_Channel& channel = *channel_ptr;
            if (!channel.translation_keys.empty()) translation = sample_vec3(channel.translation_keys, time, translation);
            if (!channel.rotation_keys.empty()) rotation = sample_quat(channel.rotation_keys, time, rotation);
            if (!channel.scale_keys.empty()) scale = sample_vec3(channel.scale_keys, time, scale);
        }

        for(size_t n=0;n<m_pose_offset_count;++n)
            if(m_pose_offsets[n].bone==bone_index)rotation=rotation*m_pose_offsets[n].rotation;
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
    if (!is_loaded()) return;

    // Optional visual data must never make a previously valid draw fail.
    std::shared_ptr<OptiCraft::Vulkan::EntityAnimationSample> animation;
    if (entitySink || glEntitySink) {
        try {
            animation=std::make_shared<OptiCraft::Vulkan::EntityAnimationSample>();
            animation->position={m_position.x,m_position.y,m_position.z};
            animation->yaw=m_yaw_degrees;animation->roll=m_roll_degrees;
            animation->pivot=m_roll_pivot_y;animation->scale=m_scale;
            if (!m_model->get_bones().empty()) {
                animation->rig=m_model->visual_rig();
                animation->joints.resize(m_model->get_bones().size());
            }
        } catch (const std::bad_alloc&) { animation.reset(); }
    }
    std::vector<glm::mat4> skin_matrices;
    compute_bone_matrices(skin_matrices,animation.get());
    const bool has_skin = !skin_matrices.empty();
    if (!has_skin) skin_matrices.assign(1, glm::mat4(1.0f)); // шейдер всё равно ждёт непустой массив

    glm::mat4 model_matrix(1.0f);
    model_matrix = glm::translate(model_matrix, m_position);
    model_matrix = glm::rotate(model_matrix, glm::radians(m_yaw_degrees), glm::vec3(0.0f, 1.0f, 0.0f));
    if (m_roll_degrees != 0.0f) {
        model_matrix = glm::translate(model_matrix, glm::vec3(0.0f, m_roll_pivot_y, 0.0f));
        model_matrix = glm::rotate(model_matrix, glm::radians(m_roll_degrees), glm::vec3(0.0f, 0.0f, 1.0f));
        model_matrix = glm::translate(model_matrix, glm::vec3(0.0f, -m_roll_pivot_y, 0.0f));
    }
    model_matrix = glm::scale(model_matrix, glm::vec3(m_scale));

    if(entitySink){
        OptiCraft::Vulkan::EntityDraw draw;
        draw.asset=m_model->vulkan_asset();
        std::copy_n(glm::value_ptr(model_matrix),16,draw.pose.model.begin());
        const auto count=has_skin?std::min(skin_matrices.size(),size_t(OptiCraft::Vulkan::EntityBones)):0;
        for(size_t i=0;i<count;++i)std::copy_n(glm::value_ptr(skin_matrices[i]),16,draw.pose.bones[i].begin());
        draw.pose.options={float(count),m_hurt_flash,ambient_intensity,0.f};
        draw.hiddenMaterial=m_hidden_material_token;
        draw.animation=std::move(animation);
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
    for(float f:{a.yaw,a.roll,a.pivot,a.scale,b.yaw,b.roll,b.pivot,b.scale})
        if(!std::isfinite(f)) return false;
    const float yaw=shortest_angle(a.yaw,b.yaw,t),roll=shortest_angle(a.roll,b.roll,t);
    if(!std::isfinite(yaw)||!std::isfinite(roll)) return false;
    const float pivot=glm::mix(a.pivot,b.pivot,t);
    result=glm::translate(glm::mat4(1.f),glm::mix(vec3_of(a.position),vec3_of(b.position),t));
    result=glm::rotate(result,glm::radians(yaw),glm::vec3(0,1,0));
    if(roll!=0.f) {
        result=glm::translate(result,glm::vec3(0,pivot,0));
        result=glm::rotate(result,glm::radians(roll),glm::vec3(0,0,1));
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
        for(const auto& box:draw.armor) draw_armor_box(shader,transform,box);
        glBindVertexArray(0);
    }
}

std::array<Mob::GL_Armor_Box,5> Mob::capture_armor() const {
    if(!m_anthropomorphic) return {};
    const auto* eq=equipment();
    if(!eq) return {};
    bool any=false;
    for(const auto& slot:eq->slots) any=any||!slot.is_empty();
    if(!any) return {};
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

    const ArmorBox helmet{{cx, foot_y + height - head_h * 0.52f, cz}, {width * 0.98f, head_h * 0.92f, depth * 1.45f}, eq->get(Mob_Equipment_Slot::Helmet).type};
    const ArmorBox chest{{cx, foot_y + boot_h + leg_h + torso_h * 0.50f, cz}, {width * 1.10f, torso_h, depth * 1.55f}, eq->get(Mob_Equipment_Slot::Chestplate).type};
    const ArmorBox legs{{cx, foot_y + boot_h + leg_h * 0.50f, cz}, {width * 1.02f, leg_h, depth * 1.45f}, eq->get(Mob_Equipment_Slot::Leggings).type};
    const Block_Types bootsType = eq->get(Mob_Equipment_Slot::Boots).type;
    const ArmorBox bootL{{cx - width * 0.19f, foot_y + boot_h * 0.50f, cz}, {width * 0.34f, boot_h, depth * 0.68f}, bootsType};
    const ArmorBox bootR{{cx + width * 0.19f, foot_y + boot_h * 0.50f, cz}, {width * 0.34f, boot_h, depth * 0.68f}, bootsType};

    return {helmet,chest,legs,bootL,bootR};
}

bool Mob::get_local_bounds(glm::vec3& out_min, glm::vec3& out_max) const {
    if (!is_loaded()) return false;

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
    glm::mat4 model(1.0f);
    model = glm::translate(model, m_position);
    model = glm::rotate(model, glm::radians(m_yaw_degrees), glm::vec3(0.0f, 1.0f, 0.0f));
    if (m_roll_degrees != 0.0f) {
        model = glm::translate(model, glm::vec3(0.0f, m_roll_pivot_y, 0.0f));
        model = glm::rotate(model, glm::radians(m_roll_degrees), glm::vec3(0.0f, 0.0f, 1.0f));
        model = glm::translate(model, glm::vec3(0.0f, -m_roll_pivot_y, 0.0f));
    }
    model = glm::scale(model, glm::vec3(m_scale));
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
