//
// Mob — экземпляр моба в мире: transform + текущее состояние анимации.
// Сама геометрия/текстуры/скелет живут в Mob_Model и переиспользуются
// между всеми Mob одного типа (модель грузится с диска один раз,
// см. Mob::load — кэш по пути к файлу).
//
// Пример использования:
//
//   Mob zombie;
//   zombie.load("assets/mobs/zombie.glb");
//   zombie.set_position({10.0f, 65.0f, 10.0f});
//   zombie.play_animation("Walk");
//   ...
//   // каждый кадр:
//   zombie.update(delta_time);
//   zombie.render(mob_shader, view, projection);
//
#ifndef OPTICRAFT_MOB_H
#define OPTICRAFT_MOB_H

namespace Beacon_Arrow {struct Body;}

#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <span>
#include <vector>
#include "mobs/Mob_Model.h"
#include "mobs/Skeleton_Wake.h"
#include "mobs/Mob_Hit_Zone.h"
#include "mobs/Mob_Equipment.h"
#include "mobs/navigation/Navigation_System.h"
#include <functional>
#include "rendering/Shader.h"

enum class Boss_Motion_Profile { None, Knight, Moon, Sun };
class Boss_Motion_State;
namespace oa { struct Pose; }
class Mob {
public:
    // Render-thread scoped interception: all boss subparts and ordinary mobs
    // reuse their existing animation/visibility traversal without issuing GL draws.
    using EntitySink=std::function<void(OptiCraft::Vulkan::EntityDraw&&)>;
    class ScopedEntitySink {
    public:
        explicit ScopedEntitySink(const EntitySink& sink);
        // Suspend an outer Vulkan capture while preparing an explicit GL pose.
        ScopedEntitySink();
        ~ScopedEntitySink();
        ScopedEntitySink(const ScopedEntitySink&)=delete;
        ScopedEntitySink& operator=(const ScopedEntitySink&)=delete;
    private: const EntitySink* previous_=nullptr;
    };
    // The model cache retains GL assets until graphics shutdown. A frame
    // contains copied pose/armor values, never a Mob instance.
    struct GL_Armor_Box { glm::vec3 center{}, size{}; Block_Types type=Block_Types::Air; int8_t joint=-1; uint8_t shape=0; uint32_t leather_color=0; };
    struct GL_Draw {
        std::shared_ptr<const Mob_Model> model;
        glm::mat4 transform{1.f};
        std::vector<glm::mat4> bones;
        bool has_skin=false;
        float hurt_flash=0.f;
        int world_light=-1; // packed sky/block from the owner; -1 for previews
        std::string hidden_material;
        std::array<GL_Armor_Box,12> armor{};
        Entity_Visual_Motion motion;
        std::shared_ptr<const OptiCraft::Vulkan::EntityAnimationSample> animation,previous_animation;
        bool interpolate_skeleton=false;
    };
    using GL_Entity_Sink=std::function<void(GL_Draw&&)>;
    class Scoped_GL_Entity_Sink {
    public:
        explicit Scoped_GL_Entity_Sink(const GL_Entity_Sink& sink);
        ~Scoped_GL_Entity_Sink();
        Scoped_GL_Entity_Sink(const Scoped_GL_Entity_Sink&)=delete;
        Scoped_GL_Entity_Sink& operator=(const Scoped_GL_Entity_Sink&)=delete;
    private: const GL_Entity_Sink* previous_=nullptr;
    };
    static void render_gl_draw(const GL_Draw& draw, const Shader& shader,
        const glm::mat4& view,const glm::mat4& projection,float ambient,
        const glm::mat4* transform_override = nullptr,float alpha=1.f,
        const glm::vec3& viewer=glm::vec3(0),const glm::vec4& held=glm::vec4(0));
    // Applies only to a renderer-owned copy of the immutable Vulkan draw.
    static void interpolate_vulkan_draw(OptiCraft::Vulkan::EntityDraw& draw,float alpha);
    // Submit the captured armor using the already interpolated body transform.
    static void emit_vulkan_armor(const OptiCraft::Vulkan::EntityDraw& body,const EntitySink& sink);
    Mob() = default;
    // Shared transient ID for simulation-owned interactions and presentation.
    // Looking up an existing hook must not allocate an ID for unrelated mobs.
    [[nodiscard]] uint64_t interaction_id()const noexcept{return m_visual_identity.get();}
    [[nodiscard]] uint64_t assigned_interaction_id()const noexcept{return m_visual_identity.assigned();}


    // Загружает (или берёт из общего кэша, если уже загружалась) модель
    // из .glb по пути. Возвращает false, если файл не найден/битый.
    bool load(const std::string& glb_path);
    bool load(const std::string& glb_path, const std::string& scene_name);
    // Compatible, already loaded costumes keep the exact pose, equipment and frame identity.
    std::shared_ptr<Mob_Model> model_asset() const { return m_model; }
    void use_model_asset(const std::shared_ptr<Mob_Model>& skin) noexcept { if(skin)m_model=skin; }
    int bone_index(const char* name) const;
    // Separate from generic additive motion slots. Only the canonical archer's legs change.
    bool set_spider_riding_pose(bool mounted) noexcept;
    bool set_bird_riding_pose(bool mounted) noexcept;
    bool set_boat_riding_pose(bool mounted,bool skeleton) noexcept;
    bool set_cart_quadruped_pose(bool mounted) noexcept;
    bool cart_quadruped_pose()const noexcept{return m_cart_quadruped_pose;}
    void set_pose_offset(size_t slot,int bone,const glm::quat& rotation) noexcept;
    void enable_boss_motion(Boss_Motion_Profile profile);
    bool set_skeleton_rest(Skeleton_Wake::Rest pose);
    void set_skeleton_rise(float progress,const std::array<float,2>& ground,const std::array<float,3>& pickup);
    void clear_skeleton_pose() noexcept;
    bool has_skeleton_override() const noexcept { return m_skeleton_rest!=Skeleton_Wake::Rest::None; }
    void disable_boss_motion() noexcept;
    void set_knight_jump_pose(float compression, float tuck) noexcept;
    std::array<glm::vec3, 2> knight_foot_probes(float width, bool walking = false) const;
    void set_knight_stance(float delta_time, std::array<float, 2> ground, float width, bool active, bool airborne = false);
    void advance_boss_stride(float delta_time, glm::vec3 displacement, std::array<float, 2> ground);

    // Двигает время текущего анимационного клипа. Ничего не делает, если
    // анимация не задана (play_animation ещё не вызывался) или модель без скелета.
    void update(float delta_time);

    // Переключает проигрываемый клип по имени (= имя Action'а в Blender).
    // loop=false — для одноразовых анимаций (Attack, Death): по достижении
    // конца клип останавливается на последнем кадре, см. is_animation_finished().
    // Повторный вызов с уже проигрываемым именем — no-op (не сбрасывает время).
    void play_animation(const std::string& name, bool loop = true);
    // Temporarily hold an existing authored pose (e.g. knight's feint)
    // without changing the attack's hit windows or restarting its clip.
    void set_animation_speed(float value) { m_animation_speed = std::max(0.0f,value); }
    float animation_time() const { return m_animation_time; }
    void seek_animation(float time);
    // Мировые трансформации нескольких суставов из одной оценки скелета.
    bool sample_joint_transforms(std::span<const int> joints,float time,glm::vec3 visual_position,
                                 float yaw_degrees,std::span<glm::mat4> world_frames,
                                 std::optional<float> roll_degrees=std::nullopt) const;
    // Читает точки из той же позы и того же масштаба, которые использует рендер.
    bool sample_joint_points(int bone, float time, glm::vec3 visual_position, float yaw_degrees,
                             std::span<const glm::vec3> local_points, std::span<glm::vec3> world_points,
                             std::optional<float> roll_degrees = std::nullopt) const;
    const std::string& get_current_animation() const { return m_current_animation; }
    bool is_animation_finished() const;
    // Есть ли в загруженной модели клип с таким именем — проверять перед
    // play_animation(), чтобы не звать её вхолостую на моделях без анимаций
    // (play_animation в этом случае каждый раз пишет в лог warning).
    bool has_animation(const std::string& name) const { return m_model && m_model->has_animation(name); }

    void render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient_intensity) const;
    void render_at(const Shader& shader,const glm::mat4& view,const glm::mat4& projection,float ambient,
                   const glm::mat4& world,const std::string& clip,float time) const;

    void set_position(const glm::vec3& position) { m_position = position; }
    const glm::vec3& get_position() const { return m_position; }
    void set_yaw_degrees(float yaw) { m_yaw_degrees = yaw; }
    float get_yaw_degrees() const { return m_yaw_degrees; }
    float get_scale() const { return m_scale; }
    void set_scale(float scale) { m_scale = scale; }
    // Крен вокруг локальной оси Z (падение на бок при смерти) вокруг точки на высоте
    // roll_pivot_y над ногами — чтобы упавший моб лежал на земле, а не проваливался в неё.
    void set_roll_degrees(float roll) { m_roll_degrees = roll; }
    float roll_degrees() const { return m_roll_degrees; }
    void set_pitch_degrees(float pitch) { m_pitch_degrees = pitch; }
    void set_roll_pivot_height(float pivot_y) { m_roll_pivot_y = pivot_y; }
    // Красная вспышка при уроне: 0 = обычный цвет, 1 = максимально красный.
    void set_hurt_flash(float amount) { m_hurt_flash = amount; }

    bool is_loaded() const { return m_model && m_model->is_loaded(); }
    bool has_skeleton() const { return m_model && !m_model->get_bones().empty(); }

    // Movement capability is separate from animation and species AI.
    enum class Movement_Mode : uint8_t { Ground, Flying, Swimming };
    Movement_Mode movement_mode() const { return m_movement_mode; }
    void set_movement_mode(Movement_Mode mode) { m_movement_mode = mode; }
    // Collides callback checks the full body at a candidate feet-position.
    // Call from species AI; no gravity in Flying mode.
    void move_flying(float dt, const glm::vec3& desired_velocity,
                     const std::function<bool(const glm::vec3&)>& collides);
    // Uses the same async A* as ground creatures, but all three axes are navigable.
    void navigate_flying(float dt, const glm::vec3& target, float speed, float width, float height,
                         Mob_Nav::Agent& agent, Mob_Nav::System& nav, const Chunk_Manager& chunks);

    void set_anthropomorphic(bool enabled) { m_anthropomorphic = enabled; }
    bool can_equip() const { return m_anthropomorphic; }
    bool equip(Mob_Equipment_Slot slot, const Item_Stack& item) {
        if (!m_anthropomorphic) return false;
        m_equipment.set(slot, item);
        return true;
    }
    void restore_equipment(Mob_Equipment&& loaded) noexcept {
        if(m_anthropomorphic)m_equipment=std::move(loaded);
    }
    bool equip_armor_from(Item_Stack& source) {return m_anthropomorphic&&m_equipment.equip_armor_from(source);}
    bool upgrade_armor_from(Item_Stack& source,bool release_natural=false){return m_anthropomorphic&&m_equipment.upgrade_armor_from(source,release_natural);}
    bool equip_weapon_from(Item_Stack& source,bool release_natural=false){return m_anthropomorphic&&m_equipment.equip_weapon_from(source,release_natural);}
    const Mob_Equipment* equipment() const { return m_anthropomorphic ? &m_equipment : nullptr; }
    bool absorb_sun_pulse() {return m_anthropomorphic&&m_equipment.absorb_sun_pulse();}

    // Габариты модели в её локальных координатах (до поворота по yaw, до масштаба), посчитанные
    // по РЕАЛЬНОЙ геометрии со скиннингом в bind-позе — ровно то, что рисует шейдер. Возвращает
    // false, если модель не загружена или геометрия пустая. Нужно для хитбоксов: размеры из
    // Config (pig_width/pig_height) описывают коллизию, а не то, во что игрок целится глазами.
    bool get_local_bounds(glm::vec3& out_min, glm::vec3& out_max) const;
    std::shared_ptr<const Beacon_Arrow::Body> capture_beacon_body(float remaining) const;

    // Detailed attack raycast. Separate from fixed gameplay/physics collision box.
    // Returns the closest animated limb/head/torso volume (+0.10 block tolerance).
    Mob_Hit_Result raycast_body_part(const glm::vec3& origin, const glm::vec3& direction,
                                     float max_distance) const;

    // Чистит статический кэш моделей (см. Mob::load) — ОБЯЗАТЕЛЬНО вызвать
    // ДО разрушения GL-контекста при завершении игры (Game::shutdown(),
    // перед m_window_ptr.reset()). Кэш — static-переменная внутри load(),
    // у неё static storage duration: без явной очистки она живёт до конца
    // процесса и держит свои shared_ptr<Mob_Model> дольше, чем сами Mob —
    // очистка одних только Mob (например Mobs_Update::m_pigs) НЕ освобождает
    // модель, пока жив кэш. Столкнулись с этим на практике: без вызова
    // деструктор Mob_Model отрабатывал в exit-хендлерах ПОСЛЕ
    // glfwTerminate() и падал на glDeleteVertexArrays с мёртвым контекстом.
    static void clear_model_cache();
    static void release_gl_armor();

    // Скрыть кости, в имени которых есть token (без учёта регистра), вместе со всеми их потомками.
    // Скрытая кость схлопывается в точку сустава, поэтому её геометрия не рисуется. Нужно для
    // вида от первого лица: голова модели игрока не должна загораживать камеру. Пустая строка — выключить.
    void set_hidden_bones_matching(const std::string& token) { m_hidden_bone_token = token; }
    // Hide one named material on this instance only (the shared GLB remains intact).
    void set_hidden_material_matching(const std::string& token) { m_hidden_material_token = token; }
    void clear_hidden_material() noexcept { m_hidden_material_token.clear(); }

private:
    Entity_Visual_Id m_visual_identity;
    std::string m_hidden_bone_token;
    std::string m_hidden_material_token;
    std::shared_ptr<Mob_Model> m_model;
    struct Pose_Offset { int bone=-1; glm::quat rotation{1.f,0.f,0.f,0.f}; };
    std::array<Pose_Offset,5> m_pose_offsets{};
    bool m_cart_quadruped_pose=false;
    std::array<int,4> m_cart_leg_joints{-1,-1,-1,-1};
    bool m_boat_riding_pose=false,m_boat_skeleton=false;
    std::array<int,5> m_boat_riding_joints{-1,-1,-1,-1,-1};
    bool m_bird_riding_pose=false;
    std::array<int,2> m_bird_riding_joints{-1,-1};
    bool m_spider_riding_pose=false;
    std::array<int,4> m_spider_riding_joints{-1,-1,-1,-1};
    size_t m_pose_offset_count=0;

    glm::vec3 m_position{0.0f};
    float m_yaw_degrees = 0.0f;
    float m_scale = 1.0f;
    float m_roll_degrees = 0.0f;
    float m_pitch_degrees = 0.0f;
    float m_roll_pivot_y = 0.3f;
    float m_hurt_flash = 0.0f;
    Movement_Mode m_movement_mode = Movement_Mode::Ground;
    glm::vec3 m_flight_velocity{0.0f};
    bool m_anthropomorphic = false;
    Mob_Equipment m_equipment;

    std::shared_ptr<Boss_Motion_State> m_boss_motion;
    Skeleton_Wake::Rest m_skeleton_rest=Skeleton_Wake::Rest::None;
    std::shared_ptr<oa::Pose> m_skeleton_pose;
    glm::vec3 m_skeleton_lo{},m_skeleton_hi{};
    void sample_boss_motion(const Animation_Clip& clip, float time, oa::Pose& pose) const;
    void render_pose(const Shader&,const glm::mat4&,const glm::mat4&,float,
                     const glm::mat4* world,const Animation_Clip* clip,float time) const;

    std::string m_current_animation;
    float m_animation_time = 0.0f;
    float m_animation_speed = 1.0f;
    bool m_loop = true;

    // Считает итоговые skin-матрицы (по одной на кость, в порядке m_model->get_bones())
    // для текущего m_current_animation/m_animation_time — готовые к заливке
    // в uniform mat4 bones[] шейдера.
    void compute_bone_matrices(std::vector<glm::mat4>& out_skin_matrices, const Animation_Clip* clip, float time,
        OptiCraft::Vulkan::EntityAnimationSample* capture=nullptr) const;
    void compute_bone_matrices(std::vector<glm::mat4>& out_skin_matrices,
        OptiCraft::Vulkan::EntityAnimationSample* capture=nullptr) const;
    glm::mat4 make_model_matrix(glm::vec3 position, float yaw_degrees,
                                 std::optional<float> roll_degrees = std::nullopt) const;
    std::array<GL_Armor_Box,12> capture_armor() const;
};

#endif //OPTICRAFT_MOB_H
