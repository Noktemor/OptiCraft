#include "mobs/Effect_Perception.h"
#include "core/game/Tick.h"
#include "utils/configs/Config_World.h"
#include "mobs/Knight_Ai.h"
#include "mobs/Knight_Axe_Contact.h"
#include "mobs/Knight_Charge_Contact.h"
#include "utils/configs/Config_Player.h"
#include "entities/effects/Environment_Damage.h"

#include "mobs/Mob_Voxel_Vision.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>

#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Types.h"
#include "rendering/Shader.h"
#include "utils/logging/Logger.h"

namespace {
constexpr float kPi = glm::pi<float>();
constexpr float kTwoPi = glm::two_pi<float>();
constexpr float kHurtSeconds = 0.42f;
constexpr float k_jump_prepare_seconds = .25f;
constexpr float kDegToRad = kPi / 180.0f;

// Приводит угол к диапазону [-PI, PI], чтобы разворот всегда шёл по кратчайшей дуге.
float wrap_angle(float angle) {
    while (angle > kPi) angle -= kTwoPi;
    while (angle < -kPi) angle += kTwoPi;
    return angle;
}

// Возвращает кратчайшую знаковую разницу между двумя углами yaw.
float angle_delta(float from, float to) {
    return wrap_angle(to - from);
}

// Горизонтальная дистанция без разницы высот; используется для дальности атак и преследования.
float horizontal_distance(const glm::vec3& a, const glm::vec3& b) {
    return glm::length(glm::vec2(a.x - b.x, a.z - b.z));
}

// Переводит yaw в единичное направление взгляда по плоскости XZ.
glm::vec3 forward_from_yaw(float yaw) {
    return {std::sin(yaw), 0.0f, std::cos(yaw)};
}

// Проверяет опору/препятствие по свойству блока; за пределами мира считается твёрдой границей.
bool solid_block(const Chunk_Manager& chunks, int x, int y, int z) {
    if (y < Config::world_min_y || y > Config::world_max_y) return true;
    const Block_Types block = chunks.get_block_world(x, y, z);
    return get_block_props(block).is_solid;
}

// Единый набор временных и боевых параметров каждой атаки.
struct Attack_Properties {
    float range;
    float damage;
    float windup;
    float active;
    float recovery;
    float cooldown;
};

// Таблица характеристик атаки: дальность, урон, подготовка, активная фаза, восстановление и перезарядка.
Attack_Properties attack_properties(Knight_Attack attack) {
    switch (attack) {
        case Knight_Attack::Swipe:        return {2.62f, 19.0f, 0.62f, 0.32f, 0.72f, 1.35f};
        case Knight_Attack::Double_Swipe: return {3.0f, 14.0f, 0.75f, 0.76f, 0.82f, 2.7f};
        case Knight_Attack::Ground_Slam:  return {8.5f, 29.0f, 1.05f, 0.35f, 1.10f, 4.4f};
        case Knight_Attack::Charge:       return {19.0f, 28.0f, 0.72f, 0.95f, 1.05f, 4.8f};
        case Knight_Attack::Leap_Strike:  return {23.0f, 34.0f, 0.92f, 1.1f, 1.12f, 5.4f};
        case Knight_Attack::Shockwave:    return {16.0f, 32.0f, 1.22f, 0.36f, 1.25f, 6.0f};
        case Knight_Attack::Spin_Attack:  return {3.05f, 13.0f, 0.82f, 1.10f, 0.95f, 4.2f};
        case Knight_Attack::Rage_Strike:  return {3.65f, 43.0f, 1.10f, 0.40f, 1.35f, 6.8f};
        default:                          return {0, 0, 0, 0, 0, 0};
    }
}

const Knight_Axe_Contact::Profile* axe_profile(Knight_Attack attack) {
    using namespace Knight_Axe_Contact;
    switch (attack) {
        case Knight_Attack::Swipe: return &swipe;
        case Knight_Attack::Double_Swipe: return &double_swipe;
        case Knight_Attack::Spin_Attack: return &spin;
        case Knight_Attack::Rage_Strike: return &rage;
        default: return nullptr; // Волна, приземление и таран пока используют прежние правила.
    }
}

oa::Vec3 anim_vector(glm::vec3 v) { return {v.x, v.y, v.z}; }
glm::vec3 game_vector(oa::Vec3 v) { return {v.x, v.y, v.z}; }

// Связывает логический тип удара с именем анимации внутри knight.glb.
const char* attack_animation(Knight_Attack attack) {
    switch (attack) {
        case Knight_Attack::Swipe: return "Attack_Slash";
        case Knight_Attack::Double_Swipe: return "Attack_Double";
        case Knight_Attack::Ground_Slam:
        case Knight_Attack::Shockwave: return "Attack_Slam";
        case Knight_Attack::Rage_Strike: return "Attack_Rage";
        case Knight_Attack::Charge: return "Charge";
        case Knight_Attack::Leap_Strike: return "Jump";
        case Knight_Attack::Spin_Attack: return "Spin";
        default: return "Idle";
    }
}
}

// Проверяет, находится ли точка внутри боевой арены с учётом срезанных углов и габарита босса.
bool Knight_Ai::Arena::contains(const glm::vec3& p, float margin) const {
    const float rx = std::max(1.0f, half_x - margin);
    const float rz = std::max(1.0f, half_z - margin);
    const float dx = std::abs(p.x - center.x);
    const float dz = std::abs(p.z - center.z);
    if (dx > rx || dz > rz || p.y > floor_y + ARENA_HEIGHT - BODY_HEIGHT)
        return false;

    const float cut = std::min(corner_cut, std::min(rx, rz) * 0.45f);
    if (dx > rx - cut && dz > rz - cut) {
        const float nx = (dx - (rx - cut)) / cut;
        const float nz = (dz - (rz - cut)) / cut;
        if (nx * nx + nz * nz > 1.0f) return false;
    }
    return true;
}

// Возвращает ближайшую допустимую точку арены: ограничивает стены, потолок и диагональные углы. Земля определяется блоками.
glm::vec3 Knight_Ai::Arena::clamp(const glm::vec3& input, float margin) const {
    glm::vec3 p = input;
    const float rx = std::max(1.0f, half_x - margin);
    const float rz = std::max(1.0f, half_z - margin);
    p.x = glm::clamp(p.x, center.x - rx, center.x + rx);
    p.z = glm::clamp(p.z, center.z - rz, center.z + rz);
    p.y = std::min(p.y, floor_y + ARENA_HEIGHT - BODY_HEIGHT);

    const float cut = std::min(corner_cut, std::min(rx, rz) * 0.45f);
    const float dx = std::abs(p.x - center.x);
    const float dz = std::abs(p.z - center.z);
    if (dx > rx - cut && dz > rz - cut) {
        const float ox = dx - (rx - cut);
        const float oz = dz - (rz - cut);
        const float len = std::sqrt(ox * ox + oz * oz);
        if (len > cut && len > 0.0001f) {
            const float scale = cut / len;
            const float sign_x = p.x >= center.x ? 1.0f : -1.0f;
            const float sign_z = p.z >= center.z ? 1.0f : -1.0f;
            p.x = center.x + sign_x * (rx - cut + ox * scale);
            p.z = center.z + sign_z * (rz - cut + oz * scale);
        }
    }
    return p;
}

// Создаёт босса, фиксирует центр арены в точке призыва и корректирует начальную позицию внутрь неё.
Knight_Ai::Knight_Ai(std::string name, const glm::vec3& spawn_position)
    : m_name(std::move(name)), m_position(spawn_position), m_last_seen_position(spawn_position) {
    m_arena.center = spawn_position;
    m_arena.floor_y = spawn_position.y;
    m_position = m_arena.clamp(spawn_position, BODY_HALF_X+.1f);
}

// Мгновенно разворачивает модель к заданной точке; используется при постановке босса/сценарном появлении.
void Knight_Ai::face_towards(const glm::vec3& target) {
    glm::vec3 direction = target - m_position;
    direction.y = 0.0f;
    if (glm::dot(direction, direction) < 0.0001f) return;
    m_yaw = std::atan2(direction.x, direction.z);
    m_model.set_yaw_degrees(glm::degrees(m_yaw));
}

// Загружает обязательную модель, проверяет скелет и все клипы, без которых поведение босса неполноценно.
bool Knight_Ai::load_model() {
    m_model.set_anthropomorphic(true);
    static constexpr const char* scenes[] = {"Armor", "Cracked", "Fur"};
    static constexpr const char* required_animations[] = {
        "Idle", "Walk", "Attack_Slash", "Attack_Double", "Attack_Slam",
        "Jump", "Charge", "Spin", "Attack_Rage", "Hit", "Death_Kneel"
    };
    static constexpr const char* cloth[] = {
        "Cloth_Cape_Upper", "Cloth_Cape_Middle", "Cloth_Cape_Hem", "Cloth_Scarf"
    };
    for(size_t phase=0;phase<m_phase_models.size();++phase){
        const std::string path = std::string(MODEL_PATH) + "#" + scenes[phase];
        if(!m_model.load(MODEL_PATH, scenes[phase]) || !m_model.has_skeleton()){
            LOG_ERROR(std::string("Knight_Ai: required skinned phase model failed: ") + path);
            return false;
        }
        for(const char* clip:required_animations)if(!m_model.has_animation(clip)){
            LOG_ERROR(std::string("Knight_Ai: missing animation '") + clip + "' in " + path);
            return false;
        }
        const int axe = m_model.bone_index("Prop_Axe");
        if (axe < 0 || (phase && axe != m_axe_joint)) {
            LOG_ERROR("Knight_Ai: missing or incompatible axe joint in " + path);
            return false;
        }
        m_axe_joint = axe;
        constexpr std::array gaze_names{"Neck","Head"};
        for (std::size_t i=0;i<m_gaze_joints.size();++i) {
            const int joint=m_model.bone_index(gaze_names[i]);
            if (joint<0 || (phase && joint!=m_gaze_joints[i])) {
                LOG_ERROR("Knight_Ai: missing or incompatible gaze joints in " + path);
                return false;
            }
            m_gaze_joints[i]=joint;
        }
        for(size_t i=0;i<m_cloth_joints.size();++i){
            const int joint=m_model.bone_index(cloth[i]);
            if(joint<0 || (phase && joint!=m_cloth_joints[i])){
                LOG_ERROR(std::string("Knight_Ai: incompatible cloth rig in ") + path);
                return false;
            }
            m_cloth_joints[i]=joint;
        }
        glm::vec3 low,high;
        const auto fit=m_model.get_local_bounds(low,high)
            ?Knight_Visual_Fit::from_idle_bounds(low.y,high.y,VISUAL_HEIGHT):std::nullopt;
        if(!fit){
            LOG_ERROR(std::string("Knight_Ai: cannot size phase model: ")+path);
            return false;
        }
        m_phase_models[phase]=m_model.model_asset();
        m_phase_visual_fit[phase]=*fit;
        LOG_INFO("Knight_Ai: phase "+std::to_string(phase+1)+" visual height "+
                 std::to_string((high.y-low.y)*fit->scale)+" blocks (Idle, feet to crown; scale "+
                 std::to_string(fit->scale)+")");
    }
    select_phase_model();
    m_model.enable_boss_motion(Boss_Motion_Profile::Knight);
    m_model.set_yaw_degrees(glm::degrees(m_yaw));
    set_animation("Idle", true);
    return m_ground_wave.load(false)&&m_death_sequence.load(m_model);
}

size_t Knight_Ai::phase_model_index() const noexcept {
    return static_cast<size_t>(std::clamp(m_phase,1,3)-1);
}

void Knight_Ai::sync_visual_position() noexcept {
    m_model.set_position(m_position+glm::vec3(0.f,m_phase_visual_fit[phase_model_index()].origin_y,0.f));
}

void Knight_Ai::select_phase_model() noexcept {
    const auto phase=phase_model_index();
    m_model.use_model_asset(m_phase_models[phase]);
    m_model.set_scale(m_phase_visual_fit[phase].scale);
    sync_visual_position();
}

void Knight_Ai::step_cloth(float dt,float speed) {
    const float step=std::clamp(dt,0.f,0.05f);
    m_cloth_time+=step;
    const float target=std::clamp(speed*.040f,0.f,.48f);
    m_cloth_velocity+=(45.f*(target-m_cloth_pitch)-11.f*m_cloth_velocity)*step;
    m_cloth_pitch+=m_cloth_velocity*step;
    const float ripple=.052f*std::sin(m_cloth_time*5.6f);
    const float sway=.053f*std::sin(m_cloth_time*3.8f);
    for(size_t i=0;i<3;++i){
        const float wave=i==0?ripple:i==1?-ripple*.40f:ripple*.70f;
        const auto pitch=glm::angleAxis((i==0?m_cloth_pitch:m_cloth_pitch*.16f)+wave,glm::vec3(1.f,0.f,0.f));
        const auto roll=glm::angleAxis(sway*(i==0?.3f:.64f),glm::vec3(0.f,0.f,1.f));
        m_model.set_pose_offset(i,m_cloth_joints[i],pitch*roll);
    }
    const auto scarf=glm::angleAxis(.21f*std::sin(m_cloth_time*4.7f)+m_cloth_pitch*.64f,glm::vec3(0.f,1.f,0.f))*
        glm::angleAxis(-ripple*1.4f,glm::vec3(1.f,0.f,0.f));
    m_model.set_pose_offset(3,m_cloth_joints[3],scarf);
}

void Knight_Ai::reset_gaze() {
    m_gaze_angles={};
    m_gaze_hold=0.f;
    m_gaze_weight=0.f;
    m_model.set_pose_offset(gaze_slot,m_gaze_joints[0],glm::quat(1,0,0,0));
}

void Knight_Ai::update_gaze(float dt,const Knight_Player_View& player,const Chunk_Manager& chunks) {
    if (m_gaze_joints[0]<0 || m_gaze_joints[1]<0) return;
    const bool visible=can_see_player(player,chunks);
    if (visible) {
        m_gaze_target=player.position+glm::vec3(0,player.eye_height,0);
        m_gaze_hold=.22f;
    } else m_gaze_hold=std::max(0.f,m_gaze_hold-dt);
    const bool tracking=player.alive&&m_gaze_hold>0.f;
    m_gaze_weight=std::lerp(m_gaze_weight,tracking?1.f:0.f,1.f-std::exp(-dt*(tracking?16.f:8.f)));

    // Выборка базовой позы не включает поправку прошлого тика, поэтому
    // не возникает накопительного поворота. Изменение идёт только в шею.
    m_model.set_pose_offset(gaze_slot,m_gaze_joints[0],glm::quat(1,0,0,0));
    if (m_gaze_weight<.001f) {m_gaze_angles={};return;}
    std::array<glm::mat4,2> frames;
    if (!m_model.sample_joint_transforms(m_gaze_joints,m_model.animation_time(),
                    m_model.get_position(),m_model.get_yaw_degrees(),frames)) return;
    const glm::vec3 head_center=glm::vec3(frames[1][3]);
    const auto desired=tracking?Knight_Gaze::toward(m_gaze_target-head_center,m_yaw):Knight_Gaze::Angles{};
    m_gaze_angles=Knight_Gaze::approach(m_gaze_angles,desired,dt,tracking);
    const auto direction=Knight_Gaze::direction(m_gaze_angles,m_yaw);
    m_model.set_pose_offset(gaze_slot,m_gaze_joints[0],
        Knight_Gaze::neck_offset(frames[0],frames[1],direction,m_gaze_weight));
}

// Проверяет физическую видимость игрока: луч от корпуса рыцаря к глазам игрока блокируют только непрозрачные блоки.
bool Knight_Ai::has_line_of_sight_at(const Knight_Player_View& player,const Chunk_Manager& chunks,
                                       glm::vec3 observer) const {
    if (!player.alive) return false;

    const glm::vec3 from = observer + glm::vec3(0.0f, BODY_HEIGHT * 0.72f, 0.0f);
    const glm::vec3 to = player.position + glm::vec3(0.0f, player.eye_height * 0.82f, 0.0f);
    // Query only crossed voxels; no procedural generation for unowned sections.
    glm::ivec3 section{0}; const Chunk* resident=nullptr; bool initialized=false;
    return Mob_Vision::clear({from.x,from.y,from.z},{to.x,to.y,to.z},[&](int x,int y,int z){
        if(y<Config::world_min_y || y>Config::world_max_y) return true;
        const auto key=chunks.get_chunk_coords_for_world(x,y,z);
        if(!initialized || key!=section) {section=key;resident=chunks.get_chunk(key.x,key.y,key.z);initialized=true;}
        if(!resident) return true;
        return get_block_props(resident->get_block(x-key.x*Config::chunk_size,y-key.y*Config::chunk_height,z-key.z*Config::chunk_size)).is_opaque;
    });
}

// Полное условие захвата цели: игрок жив, в дальности, виден через блоки и находится в угле обзора текущей фазы.
bool Knight_Ai::can_see_player_at(const Knight_Player_View& player,const Chunk_Manager& chunks,
                                  glm::vec3 observer,float yaw) const {
    if (!player.alive || !facing_player_at(player.position,observer,yaw)) return false;
    const float distance=glm::distance(observer+glm::vec3(0,1.5f,0),player.position);
    const float range=Effect_Perception::range(m_phase==1?48.f:(m_phase==2?56.f:64.f),player.visibility_factor);
    return distance<=range && has_line_of_sight_at(player,chunks,observer);
}

bool Knight_Ai::can_see_player(const Knight_Player_View& player,const Chunk_Manager& chunks) const {
    return can_see_player_at(player,chunks,m_position,m_yaw);
}

// Проверяет, помещается ли весь объём тела рыцаря в точке, не пересекая твёрдые блоки.
bool Knight_Ai::can_occupy(const glm::vec3& feet,const Chunk_Manager& chunks,bool require_resident) const {
    const glm::vec3 lo(feet.x - BODY_HALF_X + .002f, feet.y + 0.05f, feet.z - BODY_HALF_Z + .002f);
    const glm::vec3 hi(feet.x + BODY_HALF_X - .002f, feet.y + BODY_HEIGHT - 0.05f, feet.z + BODY_HALF_Z - .002f);
    const int min_x = static_cast<int>(std::floor(lo.x));
    const int max_x = static_cast<int>(std::floor(hi.x));
    const int min_y = static_cast<int>(std::floor(lo.y));
    const int max_y = static_cast<int>(std::floor(hi.y));
    const int min_z = static_cast<int>(std::floor(lo.z));
    const int max_z = static_cast<int>(std::floor(hi.z));
    if (require_resident) {
        // При таране отсутствующий чанк не считается пустым пространством.
        const auto first=chunks.get_chunk_coords_for_world(min_x,min_y,min_z);
        const auto last=chunks.get_chunk_coords_for_world(max_x,max_y,max_z);
        for (int x=first.x;x<=last.x;++x)
            for (int y=first.y;y<=last.y;++y)
                for (int z=first.z;z<=last.z;++z)
                    if (!chunks.is_chunk_loaded(x,y,z)) return false;
    }
    for (int x = min_x; x <= max_x; ++x)
        for (int y = min_y; y <= max_y; ++y)
            for (int z = min_z; z <= max_z; ++z)
                if (solid_block(chunks, x, y, z)) return false;
    return true;
}

// Ищем верхнюю грань под всем пятном коллизии, в том числе под серединой
// ног и у переднего края. Опора и столкновения используют один габарит.
std::optional<float> Knight_Ai::terrain_support(const glm::vec3& feet, float low, float high,
                                                const Chunk_Manager& chunks) const {
    constexpr float epsilon = .002f;
    const int x0 = static_cast<int>(std::floor(feet.x - BODY_HALF_X + epsilon));
    const int x1 = static_cast<int>(std::floor(feet.x + BODY_HALF_X - epsilon));
    const int z0 = static_cast<int>(std::floor(feet.z - BODY_HALF_Z + epsilon));
    const int z1 = static_cast<int>(std::floor(feet.z + BODY_HALF_Z - epsilon));
    const int y0 = static_cast<int>(std::ceil(low - epsilon)) - 1;
    const int y1 = static_cast<int>(std::floor(high + epsilon)) - 1;
    for (int y = y1; y >= y0; --y)
        for (int x = x0; x <= x1; ++x)
            for (int z = z0; z <= z1; ++z)
                if (solid_block(chunks, x, y, z)) return static_cast<float>(y + 1);
    return std::nullopt;
}

bool Knight_Ai::has_ground_below(const glm::vec3& feet, const Chunk_Manager& chunks) const {
    return terrain_support(feet, feet.y - .002f, feet.y, chunks).has_value();
}

void Knight_Ai::integrate_vertical(float dt, const Chunk_Manager& chunks) {
    m_velocity.y = std::max(-40.f, m_velocity.y - GRAVITY * dt);
    const auto next = m_arena.clamp(m_position + glm::vec3(0.f, m_velocity.y * dt, 0.f), 1.5f);
    m_grounded = false;
    if (m_velocity.y <= 0.f) {
        // Проверяем весь пройденный по вертикали отрезок. Даже быстрое падение
        // останавливается точно на верхней грани первого твёрдого блока.
        if (const auto floor = terrain_support(m_position, next.y, m_position.y, chunks)) {
            m_position.y = *floor;
            m_velocity.y = 0.f;
            m_grounded = true;
            return;
        }
        m_position.y = next.y;
        return;
    }

    // Снизу Земля проверена отдельным проходом, сверху дробим подъём так,
    // чтобы корпус не проскочил через низкий потолок при сильном прыжке.
    const float from = m_position.y;
    const int slices = std::max(1, static_cast<int>(std::ceil((next.y - from) / .24f)));
    for (int i = 1; i <= slices; ++i) {
        auto pose = m_position;
        pose.y = std::lerp(from, next.y, static_cast<float>(i) / static_cast<float>(slices));
        if (!can_occupy(pose, chunks)) {
            m_velocity.y = 0.f;
            return;
        }
        m_position.y = pose.y;
    }
    if (next.y < from + .001f) m_velocity.y = 0.f;
}

// Коллизия корпуса не даёт пройти сквозь край, но сама по себе не ставит
// ступни на землю. Ищем две поверхности внутри ботинок, а не под AABB.
void Knight_Ai::update_foot_support(float dt, glm::vec3 previous_position, const Chunk_Manager& chunks) {
    const auto& clip = m_model.get_current_animation();
    const bool walking = clip == "Walk";
    if (!m_grounded || (clip != "Idle" && !walking)) {
        m_model.set_knight_stance(dt, {}, 1.f, false, !m_grounded);
        m_walk_stall = 0.f;
        return;
    }
    const glm::vec3 right(std::cos(m_yaw), 0.f, -std::sin(m_yaw));
    const glm::vec3 forward = forward_from_yaw(m_yaw);
    using Foot_Support = std::array<std::optional<float>, 2>;
    constexpr float narrow = .52f;
    const float travel = horizontal_distance(previous_position, m_position);
    const auto wide_probes = m_model.knight_foot_probes(1.f, walking && travel >= .03f);
    const auto narrow_probes = m_model.knight_foot_probes(narrow);
    // При поиске стойки соседние щупы попадают в одни и те же столбцы.
    // Запоминаем их на один тик; правки блоков видны уже на следующем.
    constexpr int cache_side = 9;
    std::array<std::optional<float>, cache_side * cache_side> floor_cache{};
    std::array<bool, cache_side * cache_side> known{};
    const int left = static_cast<int>(std::floor(m_position.x)) - cache_side / 2;
    const int back = static_cast<int>(std::floor(m_position.z)) - cache_side / 2;
    const auto read_floor = [&](glm::vec3 point) -> std::optional<float> {
        const int x = static_cast<int>(std::floor(point.x)) - left;
        const int z = static_cast<int>(std::floor(point.z)) - back;
        if (x < 0 || z < 0 || x >= cache_side || z >= cache_side)
            return Boss_Wave_Effect::ground_under(chunks, point, 1.30f);
        const auto index = static_cast<std::size_t>(z * cache_side + x);
        if (!known[index]) {
            floor_cache[index] = Boss_Wave_Effect::ground_under(chunks, point, 1.30f);
            known[index] = true;
        }
        return floor_cache[index];
    };
    const auto support_at = [&](const glm::vec3& root, const auto& probes) {
        Foot_Support result{};
        for (std::size_t i = 0; i < result.size(); ++i) {
            const auto center = root + right * probes[i].x + forward * probes[i].z + glm::vec3(0.f, .20f, 0.f);
            const std::array points{center, center + right * .13f, center - right * .13f,
                                    center + forward * .14f, center - forward * .14f};
            std::array<std::optional<float>, 5> heights{};
            for (std::size_t k = 0; k < points.size(); ++k)
                heights[k] = read_floor(points[k]);
            for (const auto surface : heights) {
                if (!surface) continue;
                // Касание одного угла подошвы не считается устойчивой опорой.
                const auto count = std::count(heights.begin(), heights.end(), surface);
                if (count >= 3) { result[i] = *surface; break; }
            }
        }
        return result;
    };
    const auto stable = [&](const Foot_Support& support, float y) {
        return support[0] && support[1] && std::max(*support[0], *support[1]) >= y - .07f;
    };
    float width = 1.f;
    auto support = support_at(m_position, wide_probes);
    // Когда есть цель ходьбы, щупы могут менять позу ног, но не
    // направление корпуса. Возврат с края нужен только в настоящей стойке.
    const bool resting = m_state == Knight_State::Dormant || m_state == Knight_State::Recovery;
    m_walk_stall = travel < .03f && m_step_remaining <= .001f
        ? std::min(.4f, m_walk_stall + dt) : 0.f;
    const bool stalled_beyond_edge = m_walk_stall >= .32f && m_step_approach_time <= 0.f &&
        !support[0] && !support[1];
    if (((!walking && resting) || stalled_beyond_edge) && !stable(support, m_position.y) && travel < .03f) {
        auto narrow_support = support_at(m_position, narrow_probes);
        if (stable(narrow_support, m_position.y)) {
            width = narrow;
            support = narrow_support;
        } else {
            // Стоять на выступе только боком коллизионного корпуса нельзя:
            // подтягиваем центр к ближайшей доступной устойчивой стойке.
            // Пробуем короткие переносы, не перенося тело сквозь препятствия.
            const std::array axes{right, -right, forward, -forward,
                (right + forward) * .707107f, (right - forward) * .707107f,
                (-right + forward) * .707107f, (-right - forward) * .707107f};
            std::optional<glm::vec3> safe;
            for (float radius = .24f; radius <= 2.17f && !safe; radius += .24f) {
                for (const auto& axis : axes) {
                    const auto candidate = m_arena.clamp(m_position + axis * radius, BODY_HALF_X + .1f);
                    if (!has_ground_below(candidate, chunks)) continue;
                    const auto candidate_support = support_at(candidate, wide_probes);
                    if (!stable(candidate_support, candidate.y) &&
                        !stable(support_at(candidate, narrow_probes), candidate.y)) continue;
                    if (can_occupy(candidate, chunks)) { safe = candidate; break; }
                }
            }
            if (safe) {
                const float length = horizontal_distance(*safe, m_position);
                if (length > .001f) {
                    const auto corrected = glm::mix(m_position, *safe, std::min(1.f, dt * 3.2f / length));
                    if (has_ground_below(corrected, chunks) && can_occupy(corrected, chunks))
                        m_position = corrected;
                    support = support_at(m_position, wide_probes);
                    if (!stable(support, m_position.y)) {
                        narrow_support = support_at(m_position, narrow_probes);
                        if (stable(narrow_support, m_position.y)) {
                            width = narrow;
                            support = narrow_support;
                        }
                    }
                }
            }
        }
    }

    std::array<float, 2> height{};
    bool needs_pose = width < .99f;
    for (std::size_t i = 0; i < height.size(); ++i) {
        // При отсутствии опоры носок поднят, а не выдан за стоящую ногу.
        height[i] = support[i] ? *support[i] - m_position.y : .15f;
        needs_pose |= !support[i] || std::abs(height[i]) > .055f;
    }
    m_model.set_knight_stance(dt, height, width, needs_pose);
    m_model.set_yaw_degrees(glm::degrees(m_yaw));
    if (walking) {
        // Пустой щуп при переносе не означает ступень на +0,15 блока:
        // походка удерживает последнюю подтверждённую высоту.
        for (std::size_t i=0; i<height.size(); ++i)
            if (!support[i]) height[i] = std::numeric_limits<float>::quiet_NaN();
        m_model.advance_boss_stride(dt, m_position - previous_position, height);
    }
}

// Сбрасывает только текущую незавершённую попытку распознавания манёвра, не стирая долговременную память.
void Knight_Ai::reset_pattern_candidate() {
    m_candidate_pattern = Knight_Player_Pattern::None;
    m_candidate_duration = 0.0f;
    m_candidate_gap_time = 0.0f;
    m_candidate_angular_travel = 0.0f;
    m_candidate_distance_travel = 0.0f;
    m_candidate_direction = 0;
}

// Суммирует доказательства по всем стратегиям; используется для отладки/отображения степени обучения.
float Knight_Ai::get_pattern_evidence() const {
    float total = 0.0f;
    for (float value : m_pattern_evidence) total += value;
    return total;
}

// Выбирает наиболее подтверждённую стратегию и применяет пороги/гистерезис, чтобы босс не переучивался от одного движения.
void Knight_Ai::refresh_learned_pattern() {
    float total = 0.0f;
    float best_score = 0.0f;
    Knight_Player_Pattern best_pattern = Knight_Player_Pattern::None;

    for (std::size_t i = 1; i < PATTERN_COUNT; ++i) {
        const float score = m_pattern_evidence[i];
        total += score;
        if (score > best_score) {
            best_score = score;
            best_pattern = static_cast<Knight_Player_Pattern>(i);
        }
    }

    if (total <= 0.001f || best_pattern == Knight_Player_Pattern::None) {
        m_learned_pattern = Knight_Player_Pattern::None;
        m_learning_confidence = 0.0f;
        return;
    }

    const float best_confidence = best_score / total;
    constexpr float kLearnEvidence = 4.25f;  // минимум примерно 5 распознанных повторов
    constexpr float kLearnConfidence = 0.62f;

    if (m_learned_pattern == Knight_Player_Pattern::None) {
        if (best_score >= kLearnEvidence && best_confidence >= kLearnConfidence)
            m_learned_pattern = best_pattern;
    } else {
        const std::size_t current_index = static_cast<std::size_t>(m_learned_pattern);
        const float current_score = m_pattern_evidence[current_index];
        const float current_confidence = current_score / total;

        // Гистерезис: рыцарь не переучивается от одного нового манёвра.
        // Старую стратегию он забывает постепенно, а новую принимает только
        // когда та накопила достаточно независимых подтверждений.
        if (current_score < 2.2f || current_confidence < 0.40f) {
            m_learned_pattern = Knight_Player_Pattern::None;
        } else if (best_pattern != m_learned_pattern &&
                   best_score >= kLearnEvidence &&
                   best_confidence >= kLearnConfidence &&
                   best_score >= current_score * 1.35f) {
            m_learned_pattern = best_pattern;
        }
    }

    if (m_learned_pattern != Knight_Player_Pattern::None) {
        const std::size_t index = static_cast<std::size_t>(m_learned_pattern);
        m_learning_confidence = m_pattern_evidence[index] / total;
    } else {
        m_learning_confidence = best_confidence;
    }
}

// Добавляет одно завершённое наблюдение стратегии и при необходимости запоминает сторону флангового обхода.
void Knight_Ai::record_pattern_episode(Knight_Player_Pattern pattern, int direction) {
    if (pattern == Knight_Player_Pattern::None || pattern == Knight_Player_Pattern::Count)
        return;

    const std::size_t index = static_cast<std::size_t>(pattern);
    m_pattern_evidence[index] = std::min(16.0f, m_pattern_evidence[index] + 1.0f);

    refresh_learned_pattern();
    // Направление используется только для долгосрочного перехвата фланга.
    // Само наблюдение никак не меняет текущий поворот или текущую атаку.
    if (m_learned_pattern == pattern && direction != 0 &&
        (pattern == Knight_Player_Pattern::Rear_Flank ||
         pattern == Knight_Player_Pattern::Orbit_Left ||
         pattern == Knight_Player_Pattern::Orbit_Right)) {
        m_learned_flank_direction = direction;
    }
}

// Анализирует движение игрока во времени: фиксирует законченные манёвры, ослабляет старые доказательства и обновляет память.
void Knight_Ai::update_learning(const Knight_Player_View& player, float dt) {
    // Долгая память: полураспад около трёх минут. Один необычный манёвр
    // практически не меняет накопленную модель поведения.
    constexpr float kMemoryHalfLife = 180.0f;
    const float decay = std::exp(-0.69314718056f * dt / kMemoryHalfLife);
    for (float& evidence : m_pattern_evidence) evidence *= decay;

    m_episode_cooldown = std::max(0.0f, m_episode_cooldown - dt);
    m_player_hit_event_cooldown = std::max(0.0f, m_player_hit_event_cooldown - dt);
    m_jump_pattern_window = std::max(0.0f, m_jump_pattern_window - dt);
    if (m_jump_pattern_window <= 0.0f) m_jump_pattern_events = 0;

    // Прыжки распознаются по новым отрывам от земли, а не по числу кадров в воздухе.
    const bool airborne = player.velocity.y > 2.2f;
    if (player.alive && airborne && !m_previous_player_airborne && m_episode_cooldown <= 0.0f) {
        if (m_jump_pattern_window <= 0.0f) {
            m_jump_pattern_window = 18.0f;
            m_jump_pattern_events = 0;
        }
        ++m_jump_pattern_events;
        if (m_jump_pattern_events >= 3) {
            record_pattern_episode(Knight_Player_Pattern::Repeated_Jump);
            m_jump_pattern_events = 0;
            m_jump_pattern_window = 0.0f;
            m_episode_cooldown = 3.0f;
        }
    }
    m_previous_player_airborne = airborne;

    m_learning_timer += dt;
    if (m_learning_timer < 0.16f) {
        refresh_learned_pattern();
        return;
    }

    const float sample_dt = m_learning_timer;
    m_learning_timer = 0.0f;

    if (!player.alive) {
        reset_pattern_candidate();
        refresh_learned_pattern();
        return;
    }

    glm::vec3 relative = player.position - m_position;
    relative.y = 0.0f;
    const float distance = glm::length(relative);
    if (distance < 2.5f || distance > 40.0f) {
        reset_pattern_candidate();
        refresh_learned_pattern();
        return;
    }

    // Используем скорость самого игрока относительно радиуса босса. Так рыцарь,
    // который сам преследует игрока, не маскирует kiting/strafe своим движением.
    const glm::vec3 radial = relative / distance;
    const float player_radial_speed = player.velocity.x * radial.x + player.velocity.z * radial.z;
    const float signed_tangential_speed = radial.z * player.velocity.x - radial.x * player.velocity.z;
    const float tangential_speed = std::abs(signed_tangential_speed);
    const float angular_step = tangential_speed / std::max(distance, 0.1f) * sample_dt;

    if (m_episode_cooldown > 0.0f) {
        refresh_learned_pattern();
        return;
    }

    const bool orbiting = distance >= 3.0f && distance <= 17.0f &&
                          tangential_speed >= 1.30f && angular_step >= 0.015f;
    const bool kiting = distance >= 7.0f && player_radial_speed >= 1.65f;
    const bool rushing = distance >= 5.0f && player_radial_speed <= -1.85f;

    if (orbiting) {
        const int direction = signed_tangential_speed >= 0.0f ? 1 : -1;
        const Knight_Player_Pattern pattern = direction > 0
            ? Knight_Player_Pattern::Orbit_Right
            : Knight_Player_Pattern::Orbit_Left;

        if (m_candidate_pattern != pattern) {
            reset_pattern_candidate();
            m_candidate_pattern = pattern;
            m_candidate_direction = direction;
        }

        m_candidate_gap_time = 0.0f;
        m_candidate_duration += sample_dt;
        m_candidate_angular_travel += angular_step;
        m_candidate_distance_travel += tangential_speed * sample_dt;

        // Полуоборот за непрерывным движением означает именно попытку обойти
        // рыцаря за спину. Регистрируется один завершённый эпизод.
        if (m_candidate_angular_travel >= 1.75f && m_candidate_duration >= 1.0f) {
            record_pattern_episode(Knight_Player_Pattern::Rear_Flank, direction);
            reset_pattern_candidate();
            m_episode_cooldown = 3.5f;
        } else if (m_candidate_duration >= 2.8f && m_candidate_angular_travel >= 0.95f) {
            record_pattern_episode(pattern, direction);
            reset_pattern_candidate();
            m_episode_cooldown = 3.5f;
        }
    } else if (kiting || rushing) {
        const Knight_Player_Pattern pattern = kiting
            ? Knight_Player_Pattern::Kiting
            : Knight_Player_Pattern::Straight_Rush;

        if (m_candidate_pattern != pattern) {
            reset_pattern_candidate();
            m_candidate_pattern = pattern;
        }

        m_candidate_gap_time = 0.0f;
        m_candidate_duration += sample_dt;
        m_candidate_distance_travel += std::abs(player_radial_speed) * sample_dt;
        if (m_candidate_duration >= 1.0f && m_candidate_distance_travel >= 4.0f) {
            record_pattern_episode(pattern);
            reset_pattern_candidate();
            m_episode_cooldown = 3.5f;
        }
    } else {
        // Если орбитальный манёвр завершился/игрок сменил направление,
        // фиксируем его как самостоятельное наблюдение, если он был достаточно длинным.
        m_candidate_gap_time += sample_dt;
        if (m_candidate_gap_time <= 0.40f) {
            refresh_learned_pattern();
            return;
        }

        if ((m_candidate_pattern == Knight_Player_Pattern::Orbit_Left ||
             m_candidate_pattern == Knight_Player_Pattern::Orbit_Right) &&
            m_candidate_duration >= 1.0f && m_candidate_angular_travel >= 0.95f) {
            if (m_candidate_angular_travel >= 1.75f)
                record_pattern_episode(Knight_Player_Pattern::Rear_Flank, m_candidate_direction);
            else
                record_pattern_episode(m_candidate_pattern, m_candidate_direction);
            m_episode_cooldown = 3.5f;
        }
        reset_pattern_candidate();
    }

    refresh_learned_pattern();
}

// Регистрирует только фактическое попадание по боссу и классифицирует его как фланговую или ближнюю повторную тактику.
void Knight_Ai::observe_player_hit(const glm::vec3& attacker_position) {
    // Считаем только отдельные реальные попадания. Удар из задней полусферы
    // подтверждает фланговую тактику; фронтальный/боковой удар — повторный
    // ближний бой. Одиночный удар не меняет тактику босса.
    if (m_player_hit_event_cooldown > 0.0f || m_dying) return;

    glm::vec3 to_attacker = attacker_position - m_position;
    to_attacker.y = 0.0f;
    if (glm::dot(to_attacker, to_attacker) > 0.001f) {
        to_attacker = glm::normalize(to_attacker);
        const glm::vec3 forward = forward_from_yaw(m_yaw);
        const float facing_dot = glm::dot(forward, to_attacker);
        if (facing_dot < -0.20f) {
            const glm::vec3 right(forward.z, 0.0f, -forward.x);
            const int flank_direction = glm::dot(right, to_attacker) >= 0.0f ? 1 : -1;
            record_pattern_episode(Knight_Player_Pattern::Rear_Flank, flank_direction);
        } else {
            record_pattern_episode(Knight_Player_Pattern::Melee_Spam);
        }
    }
    m_player_hit_event_cooldown = 1.05f;
}

// Оценивает будущую позицию игрока по его скорости, ограничивая горизонт прогнозирования и длину упреждения.
glm::vec3 Knight_Ai::predict_player(const Knight_Player_View& player, float seconds) const {
    seconds = glm::clamp(seconds, 0.0f, 1.15f);
    glm::vec3 velocity = player.velocity;
    const float speed = glm::length(velocity);
    if (speed > 12.0f) velocity *= 12.0f / speed;
    glm::vec3 predicted = player.position + velocity * seconds;
    const glm::vec3 delta = predicted - player.position;
    const float distance = glm::length(delta);
    if (distance > 10.0f) predicted = player.position + delta * (10.0f / distance);
    predicted = m_arena.clamp(predicted, 0.75f);
    return predicted;
}

// Плавно поворачивает рыцаря к цели с угловой скоростью, растущей вместе с фазой босса.
void Knight_Ai::rotate_towards(const glm::vec3& target, float dt, float multiplier) {
    glm::vec3 direction = target - m_position;
    direction.y = 0.0f;
    if (glm::dot(direction, direction) < 0.0001f) return;
    const float desired = std::atan2(direction.x, direction.z);
    const float difference = angle_delta(m_yaw, desired);
    const float speed = (m_phase == 1 ? 4.2f : (m_phase == 2 ? 5.7f : 7.4f)) * multiplier;
    m_yaw = wrap_angle(m_yaw + glm::clamp(difference, -speed * dt, speed * dt));
    m_model.set_yaw_degrees(glm::degrees(m_yaw));
}

// Проверяет, попадает ли игрок в передний сектор рыцаря без повторного трассирования блоков.
bool Knight_Ai::facing_player_at(glm::vec3 target,glm::vec3 observer,float yaw) const {
    glm::vec3 d=target-observer;
    d.y = 0.0f;
    if (d.x==0.f && d.z==0.f) return true;
    d = glm::normalize(d);
    const float half_fov = (m_phase == 1 ? 75.0f : (m_phase == 2 ? 87.0f : 100.0f)) * kDegToRad;
    return glm::dot(forward_from_yaw(yaw),d)>=std::cos(half_fov);
}

bool Knight_Ai::facing_player(const Knight_Player_View& player) const {
    return facing_player_at(player.position,m_position,m_yaw);
}

// Безопасно переключает клип модели; при повторном запуске одноразовой атаки сбрасывает её через Idle.
void Knight_Ai::set_animation(const char* name, bool loop) {
    if (!m_model.is_loaded()) return;
    const std::string requested = name ? name : "Idle";
    if (!m_model.has_animation(requested)) {
        if (m_model.has_animation("Idle")) {
            if (m_current_animation != "Idle") {
                m_model.play_animation("Idle", true);
                m_current_animation = "Idle";
            }
        }
        return;
    }
    if (m_current_animation == requested) {
        if (loop) return;
        // Mob intentionally doesn't restart an already selected clip. Переключение
        // через Idle позволяет повторно запускать одинаковую атаку/Hit с нулевого кадра.
        if (requested != "Idle" && m_model.has_animation("Idle")) {
            m_model.play_animation("Idle", true);
            m_current_animation = "Idle";
        } else {
            return;
        }
    }
    m_model.play_animation(requested, loop);
    m_current_animation = requested;
}

// Переключает босса между тремя фазами по оставшемуся здоровью и ускоряет доступность следующего действия.
void Knight_Ai::update_phase() {
    const float ratio = get_health_percent();
    const int next_phase = ratio <= 0.34f ? 3 : (ratio <= 0.68f ? 2 : 1);
    if (next_phase == m_phase) return;
    m_phase = next_phase;
    select_phase_model();
    m_state_timer = 1.0f;
    m_attack_cooldown = std::min(m_attack_cooldown, Tick::cooldown_ticks(0.65));
    m_model.set_animation_speed(1.0f);
    m_feint_remaining = 0.0f;
    if (m_state != Knight_State::Dead) m_state = Knight_State::Recovery;
    set_animation("Attack_Slam", false);
}

// Фильтрует атаки по радиусу и фазе: мощные приёмы открываются только по мере потери здоровья.
// Bounded two-step search over authored moves, with learned outcomes and geometric priors.
Knight_Attack Knight_Ai::choose_attack(const Knight_Player_View& player) {
    if (m_attack_cooldown > 0 || !m_grounded || !m_observation_visible || !facing_player(player)) return Knight_Attack::None;
    const float distance = horizontal_distance(m_position, player.position);
    if(std::abs(player.position.y-m_position.y)>5.f) return Knight_Attack::None;
    std::array<Knight_Planning::Move,Knight_Planning::attacks> moves{};
    std::array<float,Knight_Planning::attacks> bias{};
    for (int i=1;i<static_cast<int>(Knight_Attack::Count);++i) {
        const auto attack=static_cast<Knight_Attack>(i);
        const auto info=attack_properties(attack);
        const int phase=i<=3?1:i<=5?2:3;
        const bool wide=i==3 || i==6 || i==7;
        const float damage=info.damage*(attack==Knight_Attack::Double_Swipe?2.f:1.f);
        const float cooldown=info.cooldown*(m_phase==1?1.f:m_phase==2?.82f:.68f);
        moves[i]={info.range,damage,info.windup,info.windup+info.active+std::max(info.recovery,cooldown),i==4?6.16f:i==5?12.f:0.f,phase,wide};
        bias[i]=m_tactics.preference(i);
        if ((m_learned_pattern==Knight_Player_Pattern::Kiting && (i==4 || i==5)) ||
            ((m_learned_pattern==Knight_Player_Pattern::Orbit_Left || m_learned_pattern==Knight_Player_Pattern::Orbit_Right || m_learned_pattern==Knight_Player_Pattern::Rear_Flank) && wide) ||
            (m_learned_pattern==Knight_Player_Pattern::Repeated_Jump && (i==3 || i==6)) ||
            ((m_learned_pattern==Knight_Player_Pattern::Melee_Spam || m_learned_pattern==Knight_Player_Pattern::Straight_Rush) && (wide || i==8))) bias[i]*=1.25f;
    }
    auto observation=m_observation;
    observation.distance=distance;
    const auto plan=m_planner.choose(moves,observation,m_phase,m_previous_completed,m_previous_connected,bias,m_attack_sequence);
    m_planned_followup=static_cast<Knight_Attack>(plan.next);
    return static_cast<Knight_Attack>(plan.first);
}

// Фиксирует выбранную атаку, заранее рассчитывает точку прицеливания и запускает фазу подготовки (windup).
void Knight_Ai::start_attack(Knight_Attack attack, const Knight_Player_View& player) {
    if (attack == Knight_Attack::None) return;
    const Attack_Properties info = attack_properties(attack);
    m_step_remaining = 0.f;
    m_step_approach_time = 0.f;
    m_current_attack = attack;
    m_attack_aim = predict_player(player, info.windup);
    m_state = Knight_State::Windup;
    m_state_timer = info.windup;
    m_hit_primary = m_hit_secondary = m_hit_tertiary = false;
    m_axe_hit_windows = 0;
    m_attack_connected = false;
    m_tactics.begin_windup();
    ++m_attack_sequence;
    m_attack_start = m_observation;
    m_attack_start.distance = horizontal_distance(m_position,player.position);
    m_attack_start.height = player.position.y-m_position.y;
    m_dealt = m_received = 0.f;
    m_feint_remaining = m_tactics.intentional_delay(m_attack_sequence);
    m_model.set_animation_speed(1.0f);
    set_animation(attack_animation(attack), false);
}

// Заканчиваем уже начатый подъём прежде, чем навигатор или щупы
// смогут предложить другой фланг. Проверка блоков остаётся на каждом тике.
bool Knight_Ai::continue_terrain_step(float dt, const Chunk_Manager& chunks) {
    if (m_step_remaining <= .001f || !m_grounded) {
        m_step_remaining = 0.f;
        return false;
    }
    const auto next = m_arena.clamp(m_position + m_step_direction *
        std::min(m_step_remaining, m_step_speed * dt), 1.5f);
    const float distance = horizontal_distance(next, m_position);
    if (distance <= .001f || !can_occupy(next, chunks) || !has_ground_below(next, chunks)) {
        m_step_remaining = 0.f;
        return false;
    }
    rotate_towards(m_position + m_step_direction, dt, .20f);
    m_position = next;
    m_step_remaining -= distance;
    // Когда над верхом блока уже центр стойки, можно менять маршрут.
    const auto center = m_position + glm::vec3(0.f, .11f, 0.f);
    if (Boss_Wave_Effect::ground_under(chunks, center, .18f))
        m_step_remaining = 0.f;
    return true;
}

// Делает один шаг к цели с проверкой коллизий, попыткой перешагнуть уступ и локальным обходом препятствия.
void Knight_Ai::move_towards(const glm::vec3& target, float speed, float dt, const Chunk_Manager& chunks) {
    if (continue_terrain_step(dt, chunks)) return;
    glm::vec3 delta = target - m_position;
    delta.y = 0.0f;
    const float distance = glm::length(delta);
    if (distance < 0.12f) return;
    glm::vec3 direction = delta / distance;
    const auto ledge_at = [&](glm::vec3 candidate) -> std::optional<float> {
        if (!m_grounded) return std::nullopt;
        const auto ledge = terrain_support(candidate, m_position.y + .06f, m_position.y + 1.f, chunks);
        if (!ledge) return std::nullopt;
        auto lifted = m_position;
        lifted.y = candidate.y = *ledge;
        if (!can_occupy(lifted, chunks) || !can_occupy(candidate, chunks)) return std::nullopt;
        return ledge;
    };
    const auto upcoming_step = [&](const glm::vec3& heading) {
        // Прежде чем широкая навигационная форма начнёт обходить один блок,
        // проверяем ближайшие несколько положений реальным объёмом Рыцаря.
        if (!m_grounded || m_ledge_return_guard > 0.f) return false;
        const float reach = std::min(distance, std::clamp(speed * .27f, 1.24f, 1.82f));
        constexpr int probes = 4;
        for (int i = 1; i <= probes; ++i) {
            const auto sample = m_arena.clamp(m_position + heading *
                (reach * float(i) / float(probes)), 1.5f);
            // На ровной земле проверяем только слой ступени, не
            // пересканируем семь блоков высоты корпуса на каждом щупе.
            if (terrain_support(sample, m_position.y + .06f, m_position.y + 1.f, chunks))
                return ledge_at(sample).has_value();
            if (!has_ground_below(sample, chunks)) return false;
        }
        return false;
    };
    if (m_step_approach_time > 0.f &&
        glm::dot(direction, m_step_approach_direction) > .15f &&
        upcoming_step(m_step_approach_direction)) {
        direction = m_step_approach_direction;
    } else if (upcoming_step(direction)) {
        m_step_approach_direction = direction;
        m_step_approach_time = .34f;
    } else {
        m_step_approach_time = 0.f;
        if (m_navigation_system) {
            const auto steering = m_navigation_agent.steer(*m_navigation_system, chunks, dt,
                m_position, target, BODY_HALF_X * 2.f, BODY_HEIGHT, Mob_Nav::Travel::Ground, 0);
            if (glm::length(steering.direction) >= .01f) direction = steering.direction;
        }
    }
    const auto try_step_up = [&](glm::vec3 candidate) {
        const auto ledge = ledge_at(candidate);
        if (!ledge) return false;
        auto approach = candidate - m_position;
        approach.y = 0.f;
        const float length = glm::length(approach);
        if (length < .001f) return false;
        approach /= length;
        if (m_ledge_return_guard > 0.f && glm::dot(approach, m_ledge_departure) < .30f &&
            std::abs(*ledge - m_ledge_departure_y) < .09f) return false;
        candidate.y = *ledge;
        m_position = candidate;
        m_velocity.y = 0.f;
        m_step_approach_time = 0.f;
        m_step_direction = approach;
        m_step_speed = std::clamp(speed, 3.0f, 8.0f);
        m_step_remaining = std::abs(approach.x) * BODY_HALF_X +
                          std::abs(approach.z) * BODY_HALF_Z + .12f;
        return true;
    };
    // Направление шага уже выбрано: доворачиваем корпус спокойно,
    // без боевой скорости поворота у самой ступени.
    rotate_towards(m_position + direction, dt, m_step_approach_time > 0.f ? .20f : 1.f);

    glm::vec3 step = direction * (speed * dt);
    if (distance < glm::length(step)) step = direction * distance;
    glm::vec3 candidate = m_arena.clamp(m_position + step, 1.5f);
    if (can_occupy(candidate, chunks)) {
        m_position = candidate;
        m_grounded = m_velocity.y == 0.f && has_ground_below(m_position, chunks);
        return;
    }

    // Шаг, подсказанный маршрутом, также требует места над старой
    // позицией и над уступом: под низкий потолок не проталкиваемся.
    if (try_step_up(candidate)) return;

    // Простое локальное обходное движение: пробуем оба фланга, выбираем свободный.
    const glm::vec3 left(-direction.z, 0.0f, direction.x);
    const glm::vec3 right(direction.z, 0.0f, -direction.x);
    const glm::vec3 candidates[2] = {
        m_arena.clamp(m_position + (direction * 0.35f + left * 0.94f) * (speed * dt), 1.5f),
        m_arena.clamp(m_position + (direction * 0.35f + right * 0.94f) * (speed * dt), 1.5f)
    };
    const bool left_ok = can_occupy(candidates[0], chunks);
    const bool right_ok = can_occupy(candidates[1], chunks);
    if (left_ok || right_ok) {
        if (left_ok && right_ok) {
            const float left_d = horizontal_distance(candidates[0], target);
            const float right_d = horizontal_distance(candidates[1], target);
            m_position = left_d <= right_d ? candidates[0] : candidates[1];
        } else {
            m_position = left_ok ? candidates[0] : candidates[1];
        }
        m_grounded = m_velocity.y == 0.f && has_ground_below(m_position, chunks);
    }
}

// Задаёт начальную скорость прыжка; флаг attack_landing превращает приземление в завершающий удар Leap Strike.
void Knight_Ai::begin_jump(const glm::vec3& target, int phase, bool attack_landing) {
    if (!m_grounded) return;
    glm::vec3 delta = target - m_position;
    delta.y = 0.0f;
    const float distance = glm::length(delta);
    if (distance < 1.5f) return;
    const glm::vec3 direction = delta / distance;
    const float speed = (phase == 1 ? 26.0f : (phase == 2 ? 31.0f : 36.0f)) * m_effects.speed_factor();
    const float launch_y=(phase==1?18.f:(phase==2?21.f:24.f))*m_effects.jump_factor();
    float travel_speed=distance*.95f;
    if (attack_landing) {
        // Боевой прыжок целится чуть перед противником. Иначе при большей
        // высоте третьей фазы Рыцарь перелетал стоящую цель, теряя её из виду.
        const float flight_time=std::max(.05f,2.f*launch_y/GRAVITY);
        travel_speed=std::max(.15f,distance-2.3f)/flight_time;
    }
    travel_speed=std::min(speed,travel_speed);
    m_jump_launch_velocity = {direction.x * travel_speed, launch_y, direction.z * travel_speed};
    m_jump_aim = target;
    m_jump_prepare = k_jump_prepare_seconds;
    m_jump_age = 0.f;
    m_velocity = glm::vec3(0.f);
    m_pending_leap_impact = attack_landing;
    m_state = Knight_State::Jumping;
    m_state_timer = 0.0f;
    m_model.set_knight_jump_pose(0.f, 0.f);
    set_animation("Jump", false);
}

// Симулирует прыжок по осям, обрабатывает столкновения и при боевом прыжке проверяет урон при приземлении.
void Knight_Ai::update_jump(float dt,const Chunk_Manager& chunks) {
    if (m_jump_prepare > 0.f && !m_grounded) {
        // Опора исчезла во время приседа: толкаться в воздухе нельзя.
        m_jump_prepare = 0.f;
        m_pending_leap_impact = false;
        m_state = Knight_State::Recovery;
        m_state_timer = .30f;
        set_animation("Idle", true);
        return;
    }
    if (m_jump_prepare > 0.f) {
        // До толчка обе стопы на опоре: корпус доворачивается к направлению
        // прыжка, но физическая позиция не двигается вместе с приседом.
        const glm::vec3 delta = m_jump_aim - m_position;
        const float heading = std::atan2(delta.x, delta.z);
        // Завершаем разворот за тик до толчка даже при большом угле,
        // чтобы на первом воздушном кадре не было рывка вбок.
        const float turn = std::clamp(dt / std::max(.001f, m_jump_prepare - .05f), 0.f, 1.f);
        m_yaw = wrap_angle(m_yaw + angle_delta(m_yaw, heading) * turn);
        m_jump_prepare = std::max(0.f, m_jump_prepare - dt);
        if (m_jump_prepare > .0001f) {
            const float u = 1.f - m_jump_prepare / k_jump_prepare_seconds;
            m_model.set_knight_jump_pose(std::min(u * 1.35f, 1.f), 0.f);
            return;
        }
        m_jump_prepare = 0.f;
        face_towards(m_position + glm::vec3(m_jump_launch_velocity.x, 0.f, m_jump_launch_velocity.z));
        m_velocity = m_jump_launch_velocity;
        m_grounded = false;
    }
    m_jump_age += dt;
    // Быстрый разгиб после толчка, потом небольшой подгиб ног в полёте.
    const float extension = 1.f - std::clamp(m_jump_age / .13f, 0.f, 1.f);
    const float tuck = std::clamp(m_jump_age / .24f, 0.f, 1.f);
    m_model.set_knight_jump_pose(.86f * extension * extension, tuck);
    glm::vec3 next = m_arena.clamp(m_position + glm::vec3(m_velocity.x * dt, 0.0f, m_velocity.z * dt), 1.5f);
    if (can_occupy(next, chunks)) m_position.x = next.x, m_position.z = next.z;
    else m_velocity.x *= -0.18f, m_velocity.z *= -0.18f;

    integrate_vertical(dt, chunks);
    if (m_grounded) {
        m_velocity = glm::vec3(0.0f);
        if (m_pending_leap_impact) {
            launch_ground_wave(chunks,Knight_Attack::Leap_Strike);
            m_pending_leap_impact = false;
            m_state = Knight_State::Recovery;
            m_state_timer = attack_properties(Knight_Attack::Leap_Strike).recovery;
            m_attack_cooldown = std::max(1u, Tick::cooldown_ticks(attack_properties(Knight_Attack::Leap_Strike).cooldown));
            m_current_attack = Knight_Attack::Leap_Strike;
        } else {
            m_state = Knight_State::Chase;
        }
        set_animation("Idle", true);
    }
}

// Общая для топота, волны и приземления привязка к реальному полу.
void Knight_Ai::launch_ground_wave(const Chunk_Manager& chunks,Knight_Attack attack) {
    const auto floor=Boss_Wave_Effect::ground_under(chunks,m_position+glm::vec3(0,.26f,0),.68f);
    if (!floor) return;
    const auto properties=attack_properties(attack);
    const glm::vec3 origin{m_position.x,*floor+.04f,m_position.z};
    const bool far=attack==Knight_Attack::Shockwave;
    const float range=attack==Knight_Attack::Leap_Strike?8.f:properties.range;
    m_ground_wave.start(origin,range,far?22.f:17.f,far?36u:24u,m_yaw,
                        static_cast<int>(std::lround(properties.damage)));
}

// Фаза предупреждения перед атакой: рыцарь доворачивается к прогнозируемой позиции и отменяет удар, если потерял цель.
void Knight_Ai::update_windup(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks) {
    if (!can_see_player(player, chunks)) {
        m_model.set_animation_speed(1.0f);
        m_feint_remaining = 0.0f;
        m_state = Knight_State::Recovery;
        m_state_timer = 0.45f;
        finish_tactical_attack();
        m_planned_followup=Knight_Attack::None;
        m_attack_cooldown = std::max(1u, Tick::cooldown_ticks(0.6f));
        set_animation("Idle", true);
        return;
    }
    const Attack_Properties info = attack_properties(m_current_attack);
    const float elapsed = info.windup - m_state_timer;
    // Observe a dodge only during a visible windup (not arbitrary movement).
    glm::vec3 radial = player.position - m_position;
    radial.y = 0.0f;
    if (glm::length(radial) > .001f) {
        radial = glm::normalize(radial);
        const float outward = glm::dot(player.velocity, radial);
        const float sideways = glm::dot(player.velocity, glm::vec3(-radial.z,0,radial.x));
        if (std::abs(sideways-m_attack_start.lateral)>1.5f || outward-m_attack_start.radial>1.5f)
            m_tactics.observe_dodge(elapsed, sideways, outward);
    }
    m_attack_aim = predict_player(player, m_state_timer);
    rotate_towards(m_attack_aim, dt, 1.25f);
    // Pause the actual skeletal clip mid-windup and resume it after a
    // learned delay. Visual tell stays visible; hit timing is delayed too.
    if (m_feint_remaining > 0.0f && elapsed >= info.windup * .55f) {
        m_model.set_animation_speed(0.0f);
        m_feint_remaining = std::max(0.0f, m_feint_remaining - dt);
        if (m_feint_remaining <= 0.0f) m_model.set_animation_speed(1.0f);
        return;
    }
    m_state_timer -= dt;
    if (m_state_timer > 0.0f) return;

    // Проверка сектора и препятствий выполняется вновь непосредственно перед атакой.
    if (!can_see_player(player, chunks)) {
        m_state = Knight_State::Recovery;
        m_state_timer = 0.4f;
        m_attack_cooldown=std::max(m_attack_cooldown,Tick::cooldown_ticks(.6f));
        return;
    }
    m_state = Knight_State::Attacking;
    m_state_timer = 0.0f;
    if (m_current_attack==Knight_Attack::Charge) {
        // С этой точки таран следует показанному направлению, даже если
        // игрок ушёл в сторону или спрятался за стену уже после замаха.
        face_towards(m_attack_aim);
        m_charge_direction=forward_from_yaw(m_yaw);
    }
    if (m_current_attack == Knight_Attack::Leap_Strike) {
        begin_jump(predict_player(player, 0.45f), m_phase, true);
        if(m_state!=Knight_State::Jumping) {m_state=Knight_State::Recovery;m_state_timer=info.recovery;m_attack_cooldown=Tick::cooldown_ticks(info.cooldown); }
    }
}

// Выполняет активную фазу выбранного приёма и вызывает проверку попадания в заданные моменты анимации.
void Knight_Ai::update_attack(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks, Knight_Tick_Result& result) {
    const Attack_Properties info = attack_properties(m_current_attack);
    m_state_timer += dt;
    const float t = m_state_timer;

    // Клип и движение продолжаются без цели. Урон разрешается только при
    // физическом контакте и подтверждённой видимости в этот момент.
    const auto* profile = axe_profile(m_current_attack);
    if (profile && player.alive) {
        m_axe_sample_until = std::lerp(profile->windows[0].begin, profile->windows[profile->count-1].end,
                                       std::clamp(t / info.active, 0.f, 1.f));
    }

    switch (m_current_attack) {
        case Knight_Attack::Swipe:
        case Knight_Attack::Double_Swipe:
        case Knight_Attack::Spin_Attack:
        case Knight_Attack::Rage_Strike:
            break; // Контакт проверяется после обновления мировой позы.
        case Knight_Attack::Ground_Slam:
            if (!m_hit_primary && t >= 0.24f) {
                launch_ground_wave(chunks,m_current_attack);
                m_hit_primary = true;
            }
            break;
        case Knight_Attack::Charge:
            update_charge(dt,player,chunks,result);
            if (m_state==Knight_State::Recovery) return;
            break;
        case Knight_Attack::Shockwave:
            if (!m_hit_primary && t >= 0.20f) {
                launch_ground_wave(chunks,m_current_attack);
                m_hit_primary = true;
            }
            break;
        case Knight_Attack::Leap_Strike:
            // Урон наносится только при приземлении в update_jump().
            break;
        default: break;
    }

    // По окончании активного окна удар больше не может попадать: переходим в восстановление
    // и назначаем cooldown с поправкой на текущую фазу босса.
    if (t >= info.active) {
        m_state = Knight_State::Recovery;
        m_state_timer = info.recovery;
        m_attack_cooldown = std::max(1u, Tick::cooldown_ticks(info.cooldown * (m_phase == 1 ? 1.0f : (m_phase == 2 ? 0.82f : 0.68f))));
    }
}

void Knight_Ai::update_charge(float dt, const Knight_Player_View& player,
                              const Chunk_Manager& chunks, Knight_Tick_Result& result) {
    constexpr float speed=22.f;
    const auto end_charge=[&] {
        const auto info=attack_properties(Knight_Attack::Charge);
        m_state=Knight_State::Recovery;
        m_state_timer=info.recovery;
        m_attack_cooldown=std::max(1u,Tick::cooldown_ticks(info.cooldown));
        m_grounded=has_ground_below(m_position,chunks);
    };
    // Дробим путь, чтобы не перескочить блок. Если стена внутри
    // подшага, проверяем контакт с игроком только на свободном отрезке.
    const int steps=std::clamp(static_cast<int>(std::ceil(speed*dt/.25f)),1,6);
    const float step_time=dt/static_cast<float>(steps);
    const float half=Config::player_width*.5f;
    const glm::vec3 previous_feet=m_previous_target_valid && glm::distance(m_previous_target_feet,player.position)<1.5f
        ? m_previous_target_feet : player.position;
    for (int step=0;step<steps;++step) {
        const glm::vec3 intended=m_position+m_charge_direction*(speed*step_time);
        const glm::vec3 next=m_arena.clamp(intended,1.5f);
        const bool blocked=!can_occupy(next,chunks,true);
        const bool boundary=glm::distance(intended,next)>.001f;
        float fraction=1.f;
        if (blocked || boundary) {
            // Бинарный поиск по отрезку даёт последнюю точку перед стеной
            // с точностью до нескольких тысячных блока.
            float low=0.f,high=1.f;
            for (int refine=0;refine<6;++refine) {
                const float mid=(low+high)*.5f;
                const auto probe=glm::mix(m_position,intended,mid);
                if (m_arena.contains(probe,1.5f)&&can_occupy(probe,chunks,true)) low=mid;
                else high=mid;
            }
            fraction=low;
        }
        const auto reachable=glm::mix(m_position,intended,fraction);
        const float travel_time=step_time*fraction;
        if (player.alive && travel_time>0.f) {
            const glm::vec3 feet=glm::mix(previous_feet,player.position,float(step)/float(steps));
            const glm::vec3 target_step=(player.position-previous_feet)*(fraction/float(steps));
            const oa::Translating_Box target{anim_vector(feet+glm::vec3(-half,0,-half)),
                anim_vector(feet+glm::vec3(half,player.body_height,half)),anim_vector(target_step)};
            const auto hit=Knight_Charge_Contact::sweep(anim_vector(m_position),anim_vector(reachable),travel_time,
                {-BODY_HALF_X,.05f,-BODY_HALF_Z},{BODY_HALF_X,BODY_HEIGHT-.05f,BODY_HALF_Z},target);
            if (!m_hit_primary && hit.status==oa::Sweep_Status::Hit) {
                const float at=std::clamp(static_cast<float>(hit.update_time)/travel_time,0.f,1.f);
                const glm::vec3 contact_position=glm::mix(m_position,reachable,at);
                Knight_Player_View target_at_contact=player;
                target_at_contact.position=feet+target_step*at;
                if (can_see_player_at(target_at_contact,chunks,contact_position,m_yaw)) {
                    m_position=glm::mix(m_position,reachable,std::max(0.f,at-.002f));
                    m_hit_primary=true;
                    m_attack_connected=true;
                    result.player_damage=static_cast<int>(std::lround(attack_properties(Knight_Attack::Charge).damage));
                    result.contact_source=m_position;
                    m_dealt+=static_cast<float>(result.player_damage);
                    end_charge();
                    return;
                }
            }
        }
        m_position=reachable;
        if (blocked || boundary) {
            end_charge();
            return;
        }
    }
    m_grounded=has_ground_below(m_position,chunks);
}

void Knight_Ai::resolve_axe_swing(float dt,float clip_begin,glm::vec3 old_position,
                                  const glm::vec3& previous_visual_position, float previous_yaw,
                                  const Knight_Player_View& player, const Chunk_Manager& chunks,
                                  Knight_Tick_Result& result) {
    using namespace Knight_Axe_Contact;
    const auto* profile = axe_profile(m_current_attack);
    if (!profile || !player.alive || m_model.get_current_animation() != attack_animation(m_current_attack) ||
        !(m_axe_sample_until > clip_begin) ||
        m_axe_hit_windows == (1u << profile->count)-1u) return;
    // Дальний игрок заведомо вне траектории текущей модели: не считаем FK.
    if (glm::distance(player.position, m_position) > 11.f) return;

    constexpr std::size_t grip = blade.size();
    std::array<glm::vec3, blade.size()+1> local{}, world{};
    for (std::size_t i=0; i<blade.size(); ++i) local[i]=game_vector(blade[i].local);
    local[grip]={0.f,0.f,0.f};
    Blade_Paths paths{};
    std::array<glm::vec3, sample_count> grip_path{};
    for (std::size_t i=0; i<sample_count; ++i) {
        const float alpha=float(i)/float(sample_count-1);
        const float time=std::lerp(clip_begin,m_axe_sample_until,alpha);
        const glm::vec3 pos=glm::mix(previous_visual_position,m_model.get_position(),alpha);
        const float yaw=previous_yaw+angle_delta(previous_yaw,m_yaw)*alpha;
        if (!m_model.sample_joint_points(m_axe_joint,time,pos,glm::degrees(yaw),local,world)) return;
        for (std::size_t j=0; j<blade.size(); ++j)
            paths[j][i]={i+1==sample_count?dt:dt*alpha,anim_vector(world[j])};
        grip_path[i]=world[grip];
    }

    // Не соединяем два положения игрока после телепорта: это создало бы ложный след.
    const glm::vec3 feet=m_previous_target_valid && glm::distance(m_previous_target_feet,player.position)<1.5f
        ? m_previous_target_feet : player.position;
    const float half=Config::player_width*.5f;
    const oa::Translating_Box target{anim_vector(feet+glm::vec3(-half,0.f,-half)),
        anim_vector(feet+glm::vec3(half,player.body_height,half)),anim_vector(player.position-feet)};
    auto clear_voxels=[&](glm::vec3 start, glm::vec3 end) {
        if (glm::any(glm::isnan(start)) || glm::any(glm::isnan(end)) ||
            glm::any(glm::isinf(start)) || glm::any(glm::isinf(end))) return false;
        const auto blocked=[&](int x,int y,int z) {
            const auto block=Environment_Damage::resident_block(chunks,x,y,z);
            return !block || get_block_props(*block).is_solid;
        };
        const glm::ivec3 end_cell=glm::ivec3(glm::floor(end));
        return !blocked(end_cell.x,end_cell.y,end_cell.z) &&
            Mob_Vision::clear({start.x,start.y,start.z},{end.x,end.y,end.z},blocked);
    };
    double first_contact_time=dt+1.0;
    std::optional<glm::vec3> contact_source;
    const unsigned contact=hits(*profile,clip_begin,m_axe_sample_until,dt,paths,m_model.get_scale(),target,
        m_axe_hit_windows,[&](const oa::Sweep_Contact& hit){
            const float fraction=std::clamp(static_cast<float>(hit.update_time)/dt,0.f,1.f);
            Knight_Player_View target_at_contact=player;
            target_at_contact.position=glm::mix(feet,player.position,fraction);
            const auto observer=glm::mix(old_position,m_position,fraction);
            const float yaw=previous_yaw+angle_delta(previous_yaw,m_yaw)*fraction;
            if (!can_see_player_at(target_at_contact,chunks,observer,yaw)) return false;
            const float index=fraction*float(sample_count-1);
            const auto segment=std::min(static_cast<std::size_t>(index),sample_count-2);
            const glm::vec3 handle=glm::mix(grip_path[segment],grip_path[segment+1],index-float(segment));
            // Полоса между рукоятью и точкой контакта не может проходить сквозь стену.
            // Дополнительно проверяем сторону игрока, чтобы не принять касание за стеной.
            const glm::vec3 point=game_vector(hit.point);
            const glm::vec3 body=glm::mix(feet,player.position,fraction)+glm::vec3(0,player.body_height*.5f,0);
            if (!clear_voxels(handle,point) || !clear_voxels(point,body)) return false;
            if (hit.update_time < first_contact_time) {
                first_contact_time=hit.update_time;
                contact_source=handle;
            }
            return true;
        });
    if (!contact) return;
    m_axe_hit_windows |= contact;
    const int damage=static_cast<int>(std::lround(attack_properties(m_current_attack).damage));
    // Контакт (включая блокирование щитом) и потеря HP — разные события.
    // Сюда попадает именно контакт: броню и защиту обрабатывает код игрока.
    result.player_damage=std::max(result.player_damage,damage);
    result.contact_source=contact_source;
    m_attack_connected=true;
    m_dealt+=static_cast<float>(damage);
}

void Knight_Ai::resolve_ground_wave(float dt,glm::vec3 old_position,float previous_yaw,
                                    const Knight_Player_View& player,const Chunk_Manager& chunks,
                                    Knight_Tick_Result& result) {
    if (!m_ground_wave.active()) return;
    const auto target_from=m_previous_target_valid?m_previous_target_feet:player.position;
    if (const int damage=m_ground_wave.update(dt,&chunks,target_from,player.position,player.body_height,
            player.alive,[&](float fraction,glm::vec3 target_feet) {
                // Волна видна вокруг, но вне обзора Рыцаря не наносит урон
                // и не расходует единственное касание этого фронта.
                Knight_Player_View target_at_contact=player;
                target_at_contact.position=target_feet;
                const auto observer=glm::mix(old_position,m_position,fraction);
                const float yaw=previous_yaw+angle_delta(previous_yaw,m_yaw)*fraction;
                return can_see_player_at(target_at_contact,chunks,observer,yaw);
            });damage>0) {
        m_attack_connected=true;
        m_dealt+=static_cast<float>(damage);
        result.player_damage=damage;
        result.contact_source=m_ground_wave.origin();
    }
}

void Knight_Ai::finish_tactical_attack() {
    if (m_current_attack == Knight_Attack::None) return;
    const int id=static_cast<int>(m_current_attack);
    m_tactics.complete_attack(id,m_attack_connected);
    m_planner.record(id,m_attack_start,m_dealt,m_received,m_observation_visible,m_observation,m_previous_completed,m_previous_connected);
    m_previous_completed=id;
    m_previous_connected=m_attack_connected;
    m_current_attack=Knight_Attack::None;
}

// Даёт атаке закончиться и затем возвращает босса к преследованию либо к точке призыва.
void Knight_Ai::update_recovery(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks) {
    m_state_timer -= dt;
    if (m_state_timer > 0.0f) return;
    finish_tactical_attack();
    m_model.set_animation_speed(1.0f);
    m_current_attack = Knight_Attack::None;
    if (can_see_player(player, chunks)) m_state = Knight_State::Chase;
    else {m_state = Knight_State::Returning;m_planned_followup=Knight_Attack::None;}
    set_animation("Idle", true);
}

// Выбирает цель движения с упреждением, применяет выученный фланговый перехват и решает, нужен ли прыжок.
void Knight_Ai::update_movement(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks) {
    const float distance = horizontal_distance(m_position, player.position);
    const float speed = (m_phase == 1 ? 5.2f : (m_phase == 2 ? 7.8f : 10.6f)) * m_effects.speed_factor();
    glm::vec3 target = predict_player(player, 0.36f);

    // Если игрок уже доказал, что систематически обходит рыцаря с одной стороны,
    // рыцарь не дёргается за ним в реальном времени: он выбирает точку перехвата
    // впереди привычной дуги движения. Смещение существует только при выученном
    // паттерне и ограничено, поэтому не мешает обычному преследованию.
    if ((m_learned_pattern == Knight_Player_Pattern::Rear_Flank ||
         m_learned_pattern == Knight_Player_Pattern::Orbit_Left ||
         m_learned_pattern == Knight_Player_Pattern::Orbit_Right) &&
        distance > 4.5f && distance < 18.0f) {
        glm::vec3 radial = target - m_position;
        radial.y = 0.0f;
        const float radial_length = glm::length(radial);
        if (radial_length > 0.001f) {
            radial /= radial_length;
            const int direction = m_learned_flank_direction == 0 ? 1 : m_learned_flank_direction;
            const glm::vec3 tangent(-radial.z * static_cast<float>(direction), 0.0f,
                                    radial.x * static_cast<float>(direction));
            const float lead = 1.5f + 2.0f * m_learning_confidence;
            target += tangent * lead;
        }
    }

    const float target_rise = player.position.y - m_position.y;
    const bool approach_step = (target_rise > .55f && target_rise <= 1.08f) || m_step_approach_time > 0.f;

    // If the player is too close for a readable sword swing, create space
    // instead of repeatedly attempting impossible hits. move_towards uses
    // occupancy + A* / local sidestep and never pushes through walls.
    if (distance < 2.15f && m_grounded && !approach_step) {
        glm::vec3 away = m_position - player.position;
        away.y = 0.0f;
        const float len = glm::length(away);
        away = len > 0.01f ? away / len : -forward_from_yaw(m_yaw);
        const glm::vec3 retreat = m_position + away * 2.8f;
        move_towards(retreat, speed * 1.38f, dt, chunks);
        set_animation("Walk", true);
        return;
    }
    // The projected second move informs spacing during cooldown. Replan before
    // committing to it; never execute a queued attack after target movement.
    float desired_range=2.50f;
    if(m_attack_cooldown>0 && m_planned_followup!=Knight_Attack::None) {
        const auto move=attack_properties(m_planned_followup);
        if(m_planned_followup!=Knight_Attack::Charge && m_planned_followup!=Knight_Attack::Leap_Strike)
            desired_range=std::clamp(move.range*.84f,2.40f,8.f);
    }
    if (distance > desired_range || (approach_step && distance > .12f)) {
        move_towards(target, speed, dt, chunks);
        if (m_grounded && horizontal_distance(m_position, target) > 1.0f) set_animation("Walk", true);
    } else {
        rotate_towards(target, dt);
        set_animation("Idle", true);
    }
}

// Главная машина состояний: обнаружение, преследование, подготовка/удар, восстановление и возвращение домой.
void Knight_Ai::update_ai(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks, Knight_Tick_Result& result) {
    const float distance = glm::distance(m_position + glm::vec3(0, 1.5f, 0), player.position);
    const float detect_range = Effect_Perception::range(m_phase == 1 ? 48.f : (m_phase == 2 ? 56.f : 64.f),player.visibility_factor);
    const bool in_awareness = player.alive && distance <= detect_range && has_line_of_sight_at(player,chunks,m_position);
    const bool visible = in_awareness && facing_player(player);
    if (visible) m_visible_armor=player.armor;
    else m_visible_armor.reset();

    if (visible) {
        m_has_target = true;
        m_lost_target_timer = 0.0f;
        m_last_seen_position = player.position;
    } else if (in_awareness) {
        // Периферийное обнаружение: рыцарь замечает движение вне фронтального
        // сектора и поворачивается к игроку. Can_See_Player всё равно остаётся
        // обязательным условием для начала атаки и каждого попадания.
        m_has_target = true;
        m_lost_target_timer = 0.0f;
        m_last_seen_position = player.position;
    } else if (m_has_target) {
        m_lost_target_timer += dt;
        if (m_lost_target_timer > 5.0f) {
            m_has_target = false;
            m_planned_followup=Knight_Attack::None;
            m_previous_completed=0;
            m_previous_connected=false;
            if (m_state != Knight_State::Jumping && m_state != Knight_State::Recovery && m_state != Knight_State::Windup && m_state != Knight_State::Attacking) m_state = Knight_State::Returning;
        }
    }

    m_observation_visible = in_awareness;
    if (in_awareness) {
        glm::vec3 radial=player.position-m_position; radial.y=0.f;
        const float r=glm::length(radial);
        radial=r>.001f?radial/r:forward_from_yaw(m_yaw);
        const float vr=glm::dot(player.velocity,radial);
        const float vt=glm::dot(player.velocity,glm::vec3(-radial.z,0,radial.x));
        m_observation={r,player.position.y-m_position.y,vr,vt,player.velocity.y,Knight_Planning::classify(vr,vt,player.velocity.y)};
    }
    // Hidden targets cannot contribute movement observations.
    Knight_Player_View observed=player;
    if (!in_awareness) { observed.alive=false; observed.velocity=glm::vec3(0.f); reset_pattern_candidate(); }
    update_learning(observed, dt);

    if (m_state == Knight_State::Chase || m_state == Knight_State::Returning) {
        if (continue_terrain_step(dt, chunks)) {
            set_animation("Walk", true);
            return;
        }
    } else if (m_state != Knight_State::Dormant) m_step_remaining = 0.f;

    if (!m_has_target && m_state != Knight_State::Returning && m_state != Knight_State::Jumping && m_state != Knight_State::Recovery && m_state != Knight_State::Windup && m_state != Knight_State::Attacking) {
        m_state = Knight_State::Dormant;
        set_animation("Idle", true);
        return;
    }

    // Игрок виден в прямой видимости, но вышел из фронтального сектора: рыцарь
    // поворачивается к нему (и учится контратаковать фланговые обходы), но не атакует.
    if (in_awareness && !visible && m_state != Knight_State::Windup && m_state != Knight_State::Attacking &&
        m_state != Knight_State::Jumping && m_state != Knight_State::Recovery) {
        const glm::vec3 predicted = predict_player(player, 0.25f);
        rotate_towards(predicted, dt, 1.5f);
        m_state = Knight_State::Chase;
        set_animation("Idle", true);
        return;
    }

    // Состояния не исполняются параллельно: каждый тик делегируется ровно одному обработчику.
    // Вложенные обработчики могут сменить m_state, и следующий тик продолжит уже новую фазу.
    switch (m_state) {
        case Knight_State::Dormant:
            if (visible) m_state = Knight_State::Chase;
            break;
        case Knight_State::Chase: {
            if (!visible) {
                if (m_lost_target_timer < 2.0f) {
                    rotate_towards(m_last_seen_position, dt);
                    move_towards(m_last_seen_position, 3.0f, dt, chunks);
                } else {
                    m_state = Knight_State::Returning;
                }
                break;
            }
            // Небольшой перепад вблизи сначала проходим пешком.
            // Прыжок остаётся боевым приёмом, а не способом начать погоню.
            const float rise = player.position.y - m_position.y;
            const float horizontal = horizontal_distance(m_position, player.position);
            const bool near_step = m_step_approach_time > 0.f || (rise > .55f && rise <= 1.08f && horizontal < 5.f);
            if (!near_step && m_grounded && m_attack_cooldown==0 && horizontal>=2.15f && facing_player(player)) {
                const Knight_Attack attack=choose_attack(player);
                if(attack!=Knight_Attack::None) {start_attack(attack,player);break;}
            }
            update_movement(dt, player, chunks);
            break;
        }
        case Knight_State::Windup:
            update_windup(dt, player, chunks);
            break;
        case Knight_State::Attacking:
            update_attack(dt, player, chunks, result);
            break;
        case Knight_State::Jumping:
            update_jump(dt,chunks);
            break;
        case Knight_State::Recovery:
            update_recovery(dt, player, chunks);
            break;
        case Knight_State::Returning: {
            const glm::vec3 home = m_arena.center;
            if (horizontal_distance(m_position, home) > 3.0f) {
                move_towards(home, 4.0f, dt, chunks);
                set_animation("Walk", true);
            } else {
                m_state = Knight_State::Dormant;
                m_has_target = false;
                set_animation("Idle", true);
            }
            if (visible) m_state = Knight_State::Chase;
            break;
        }
        case Knight_State::Dead:
            break;
    }
}

// Один шаг симуляции босса: ограничивает dt, обновляет эффекты/фазы/ИИ, гравитацию и скелетную анимацию.
Knight_Tick_Result Knight_Ai::update(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks, Mob_Nav::System* navigation) {
    m_navigation_system = navigation;
    Knight_Tick_Result result;
    dt = glm::clamp(dt, 0.0f, 0.05f);
    if (dt <= 0.0f) return result;
    m_clock += dt;
    const int regeneration = m_effects.update(dt);
    if (!m_dying&&regeneration > 0) m_health = std::min(MAX_HEALTH, m_health + static_cast<float>(regeneration));
    if(const int poison=m_effects.take_poison_ticks();!m_dying&&poison>0&&m_health>1.f)m_health=std::max(1.f,m_health-float(poison));
    if (m_attack_cooldown > 0) --m_attack_cooldown;
    m_tactics.decay(dt);
    m_model_decay_timer += dt;
    if (m_model_decay_timer >= 1.f) {
        m_planner.decay(std::exp(-.69314718f*m_model_decay_timer/90.f));
        m_model_decay_timer=0.f;
    }
    m_hurt_timer = std::max(0.0f, m_hurt_timer - dt);
    m_model.set_hurt_flash(m_hurt_timer / kHurtSeconds);

    if (m_dying) {
        m_death_sequence.advance(dt,m_model,chunks,m_position,
                                 m_phase_visual_fit[phase_model_index()].origin_y,m_phase);
        return result;
    }

    const glm::vec3 old_position=m_position;
    const bool had_support = m_grounded;
    m_ledge_return_guard = std::max(0.f, m_ledge_return_guard - dt);
    m_step_approach_time = std::max(0.f, m_step_approach_time - dt);
    update_phase();
    const glm::vec3 previous_visual_position=m_model.get_position();
    const float previous_yaw=m_yaw;
    const float clip_begin=m_model.animation_time();
    m_axe_sample_until=-1.f;
    // Блок мог исчезнуть, пока босс стоял, замахивался или восстанавливался.
    if (m_grounded && !has_ground_below(m_position, chunks)) m_grounded = false;
    update_ai(dt, player, chunks, result);

    // В прыжке вертикаль уже посчитана. Во всех остальных состояниях
    // отсутствие опоры ведёт к падению, даже если XZ не меняется.
    if (m_state != Knight_State::Jumping && !m_grounded) {
        auto departure = m_position - old_position;
        departure.y = 0.f;
        const float distance = glm::length(departure);
        if (had_support && distance > .035f) {
            // На грани спуска не вскакиваем обратно из-за одного
            // противоположного вектора от маршрута на соседнем тике.
            m_ledge_departure = departure / distance;
            m_ledge_departure_y = old_position.y;
            m_ledge_return_guard = .43f;
        }
        integrate_vertical(dt, chunks);
    }
    m_position = m_arena.clamp(m_position, BODY_HALF_X+.1f);
    update_foot_support(dt, old_position, chunks);
    sync_visual_position();
    m_model.set_yaw_degrees(glm::degrees(m_yaw));
    step_cloth(dt,horizontal_distance(old_position,m_position)/std::max(dt,.001f));
    if (m_axe_sample_until >= 0.f) {
        // Обе системы используют одно время клипа. Проверяем последний кусок и
        // в кадре перехода к Recovery; в самом Recovery удара больше нет.
        resolve_axe_swing(dt,clip_begin,old_position,previous_visual_position,previous_yaw,player,chunks,result);
        m_model.seek_animation(m_axe_sample_until);
    } else if (const auto* profile=axe_profile(m_current_attack);
               profile && (m_state==Knight_State::Windup || m_state==Knight_State::Attacking) &&
               m_model.get_current_animation()==attack_animation(m_current_attack)) {
        const float windup=attack_properties(m_current_attack).windup;
        const float fraction=m_state==Knight_State::Attacking?1.f:std::clamp(1.f-m_state_timer/windup,0.f,1.f);
        m_model.seek_animation(profile->windows[0].begin*fraction);
    } else m_model.update(dt);
    update_gaze(dt,player,chunks);
    resolve_ground_wave(dt,old_position,previous_yaw,player,chunks,result);
    m_previous_target_feet=player.position;
    m_previous_target_valid=player.alive;
    return result;
}

// Применяет полученный урон, прерывает текущий приём, включает реакцию Hit и при нуле HP убивает босса.
bool Knight_Ai::take_damage(float amount, const glm::vec3& attacker_position, Death_Admission admission) {
    if (m_dying || amount <= 0.0f) return false;
    amount*=m_effects.damage_factor();
    const float next_health = std::max(0.0f, m_health - amount);
    if (next_health <= 0.f) {
        if (!admission()) return false;
        // No fallible tactical/animation preparation between admission and death.
        return kill();
    }
    m_health = next_health;
    m_ground_wave.cancel();
    m_hurt_timer = kHurtSeconds;
    if (!m_has_target) {
        m_has_target = true;
        m_last_seen_position = attacker_position;
    }
    if (m_current_attack != Knight_Attack::None) {
        m_received += amount;
        m_observation_visible=false; // damage events do not carry a fresh vision sample
        finish_tactical_attack();
    }
    m_planned_followup=Knight_Attack::None;
    m_pending_leap_impact=false;
    m_velocity.x=m_velocity.z=0.f;
    m_model.set_animation_speed(1.0f);
    m_feint_remaining = 0.0f;
    m_state = Knight_State::Recovery;
    m_state_timer = 0.28f;
    m_attack_cooldown = std::max(m_attack_cooldown, Tick::cooldown_ticks(0.25));
    if (m_model.has_animation("Hit")) set_animation("Hit", false);
    update_phase();
    return false;
}

// Переводит босса в необратимое состояние смерти и запускает финальную анимацию.
bool Knight_Ai::kill() {
    if (m_dying) return false;
    m_dying = true;
    m_model.disable_boss_motion();
    m_health = 0.0f;
    m_death_sequence.start(m_velocity.y);
    m_state = Knight_State::Dead;
    m_visible_armor.reset();
    reset_gaze();
    m_ground_wave.cancel();
    m_model.set_animation_speed(1.0f);
    for (std::size_t i=0;i<m_cloth_joints.size();++i)
        m_model.set_pose_offset(i,m_cloth_joints[i],glm::quat(1,0,0,0));
    try { set_animation("Death_Kneel",false); } catch (...) { /* смерть уже зафиксирована */ }
    return true;
}

// Выдаёт мировой AABB тела рыцаря, используемый системой попаданий игрока.
void Knight_Ai::compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const {
    out_min = m_position + glm::vec3(-BODY_HALF_X, 0.05f, -BODY_HALF_Z);
    out_max = m_position + glm::vec3(BODY_HALF_X, BODY_HEIGHT, BODY_HALF_Z);
}

// Передаёт отрисовку текущей позы модели в общий Mob renderer.
void Knight_Ai::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient) const {
    if (!m_dying || m_death_sequence.body_visible()) m_model.render(shader,view,projection,ambient);
    if (m_dying) m_death_sequence.render(shader,view,projection,ambient);
    else m_ground_wave.render(shader,view,projection);
}

Boss_State_Save::Knight_Record Knight_Ai::persistent_state() const {
    Boss_State_Save::Knight_Record r;
    r.name=m_name;r.position=m_position;r.health=m_health;r.yaw=m_yaw;
    r.phase=m_phase;r.state=static_cast<int>(m_state);
    r.attack=static_cast<int>(m_current_attack);r.state_timer=m_state_timer;
    r.attack_cooldown=m_attack_cooldown;r.jump_cooldown=0.f; // Старое поле формата сохранений.
    r.pattern=static_cast<int>(m_learned_pattern);r.confidence=m_learning_confidence;
    r.feint=m_feint_remaining;r.followup=static_cast<int>(m_planned_followup);
    r.evidence=m_pattern_evidence;r.effects=m_effects.serialize();
    r.sealed_challenge=m_sealed_challenge;return r;
}

bool Knight_Ai::restore_state(const Boss_State_Save::Knight_Record& r) {
    if(!Boss_State_Save::valid(r))return false;
    m_position=r.position;m_health=r.health;
    m_yaw=r.yaw;m_model.set_yaw_degrees(glm::degrees(m_yaw));m_phase=r.phase;select_phase_model();
    m_state=static_cast<Knight_State>(r.state);
    m_current_attack=static_cast<Knight_Attack>(r.attack);
    m_state_timer=r.state_timer;m_attack_cooldown=r.attack_cooldown;
    m_learned_pattern=static_cast<Knight_Player_Pattern>(r.pattern);
    m_learning_confidence=r.confidence;m_pattern_evidence=r.evidence;
    m_feint_remaining=r.feint;m_planned_followup=static_cast<Knight_Attack>(r.followup);
    m_ground_wave.cancel();
    reset_gaze();
    // Запросы пути и мгновенные хитбоксы не сериализуются: начинают с безопасного состояния.
    m_navigation_agent.reset();m_has_target=false;m_hit_primary=m_hit_secondary=m_hit_tertiary=false;
    m_previous_target_valid=false;
    m_axe_hit_windows=0;
    const bool ground_attack=m_current_attack==Knight_Attack::Ground_Slam ||
        m_current_attack==Knight_Attack::Shockwave || m_current_attack==Knight_Attack::Leap_Strike;
    if (m_state == Knight_State::Jumping ||
        ((axe_profile(m_current_attack) || m_current_attack==Knight_Attack::Charge || ground_attack) &&
         (m_state==Knight_State::Windup || m_state==Knight_State::Attacking))) {
        // Сохранение не содержит траектории контакта. Не запускаем повторно
        // взмах или ударную волну, которая могла уже задеть игрока.
        m_current_attack=Knight_Attack::None;
        m_state=Knight_State::Recovery;
        m_state_timer=.30f;
    }
    if(!r.effects.empty()&&!m_effects.deserialize(r.effects))return false;
    m_sealed_challenge=r.sealed_challenge;
    return true;
}
