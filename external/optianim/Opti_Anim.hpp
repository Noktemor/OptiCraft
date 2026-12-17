// Opti_Anim.hpp — автономный модуль скелетной и процедурной анимации для боссов OptiCraft.
// C++20, без внешних зависимостей (своя математика, свой разбор GLB/JSON).
//
// Состав:
//   1. Математика (Vec3, Quat, Mat4, Transform)
//   2. Модель: скелет, меши, материалы, клипы; загрузка .glb
//   3. Bone_Mask, Animator: слои, плавные переходы (blend), маски по костям
//   4. IK: 1 кость (наведение + растяжение), 2 кости (аналитика), N костей (CCD)
//   5. Locomotion: процедурные ноги, шаги по блокам разной высоты, независимые конечности
//   6. Character: варианты модели + всё вместе, выдаёт матрицы скиннинга
//
// Система координат: правая, Y вверх, «вперёд» у моделей = +Z (плащ рыцаря на -Z).
// Матрицы хранятся по столбцам (как в OpenGL/glTF): m[col*4 + row].
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace oa {

// =====================================================================================
// 1. Математика
// =====================================================================================
constexpr float k_pi = 3.14159265358979323846f;
constexpr float k_deg2_rad = k_pi / 180.0f;
constexpr float k_rad2_deg = 180.0f / k_pi;

struct Vec2 {
    float x = 0, y = 0;
};

struct Vec3 {
    float x = 0, y = 0, z = 0;
    constexpr Vec3() = default;
    constexpr Vec3(float m_x, float m_y, float m_z) : x(m_x), y(m_y), z(m_z) {}
    constexpr Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator-() const { return {-x, -y, -z}; }
    constexpr Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(Vec3 o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(Vec3 o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
};
constexpr Vec3 operator*(float s, Vec3 v) { return v * s; }

inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length_sq(Vec3 a) { return dot(a, a); }
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline float distance(Vec3 a, Vec3 b) { return length(a - b); }
inline Vec3 normalize(Vec3 a, Vec3 fallback = {0, 1, 0}) {
    float l = length(a);
    return l > 1e-8f ? a / l : fallback;
}
inline Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float saturate(float v) { return clampf(v, 0.0f, 1.0f); }
inline float smoothstep01(float t) { t = saturate(t); return t * t * (3.0f - 2.0f * t); }

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
    constexpr Quat() = default;
    constexpr Quat(float m_x, float m_y, float m_z, float m_w) : x(m_x), y(m_y), z(m_z), w(m_w) {}

    // (a * b): сначала применяется b, потом a (как в glTF/GLM).
    Quat operator*(const Quat& o) const {
        return {w * o.x + x * o.w + y * o.z - z * o.y, w * o.y - x * o.z + y * o.w + z * o.x,
                w * o.z + x * o.y - y * o.x + z * o.w, w * o.w - x * o.x - y * o.y - z * o.z};
    }
    Quat conjugate() const { return {-x, -y, -z, w}; }
    Quat normalized() const {
        float l = std::sqrt(x * x + y * y + z * z + w * w);
        return l > 1e-12f ? Quat{x / l, y / l, z / l, w / l} : Quat{};
    }
    Vec3 rotate(Vec3 v) const {
        Vec3 q{x, y, z};
        Vec3 t = cross(q, v) * 2.0f;
        return v + t * w + cross(q, t);
    }
    static Quat from_axis_angle(Vec3 axis, float rad) {
        axis = normalize(axis, {0, 1, 0});
        float s = std::sin(rad * 0.5f);
        return {axis.x * s, axis.y * s, axis.z * s, std::cos(rad * 0.5f)};
    }
    static Quat from_yaw(float rad) { return from_axis_angle({0, 1, 0}, rad); }
    // Минимальный поворот, переводящий направление a в направление b.
    static Quat from_to(Vec3 a, Vec3 b) {
        a = normalize(a, {0, 0, 1});
        b = normalize(b, {0, 0, 1});
        float d = dot(a, b);
        if (d > 0.999999f) return {};
        if (d < -0.999999f) {
            Vec3 ax = cross({1, 0, 0}, a);
            if (length_sq(ax) < 1e-6f) ax = cross({0, 1, 0}, a);
            return from_axis_angle(ax, k_pi);
        }
        Vec3 c = cross(a, b);
        return Quat{c.x, c.y, c.z, 1.0f + d}.normalized();
    }
};
inline float dot(const Quat& a, const Quat& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
Quat slerp(Quat a, Quat b, float t);   // кратчайший путь
Quat nlerp(Quat a, Quat b, float t);   // дешёвая версия

struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    static Mat4 identity() { return {}; }
    float& at(int row, int col) { return m[col * 4 + row]; }
    float at(int row, int col) const { return m[col * 4 + row]; }
    Mat4 operator*(const Mat4& o) const;
    Vec3 transform_point(Vec3 p) const;
    Vec3 transform_dir(Vec3 d) const;
    Vec3 translation() const { return {m[12], m[13], m[14]}; }
    void set_translation(Vec3 t) { m[12] = t.x; m[13] = t.y; m[14] = t.z; }
    Quat rotation() const;        // поворот без учёта масштаба
    Mat4 affine_inverse() const;   // обратная к аффинной матрице
    static Mat4 from_trs(Vec3 t, Quat r, Vec3 s);
};

struct Transform {
    Vec3 t{0, 0, 0};
    Quat r{};
    Vec3 s{1, 1, 1};
    Mat4 to_mat4() const { return Mat4::from_trs(t, r, s); }
};
Transform blend(const Transform& a, const Transform& b, float w);

// Углы Эйлера в порядке R = Rx(a)·Ry(b)·Rz(c), градусы. X — внешняя ось (сгиб, диапазон ±180),
// Y — средняя (скручивание вдоль кости, держите в пределах ±90), Z — последняя (отведение).
Vec3 to_euler_xyz_deg(const Quat& q);
Quat from_euler_xyz_deg(Vec3 deg);

// =====================================================================================
// 2. Модель: скелет, меши, клипы
// =====================================================================================
struct Bone {
    std::string name;
    int parent = -1;
    Transform bind;     // локальная bind-поза
    Mat4 bind_world;     // bind-поза в пространстве модели
};

struct Skeleton {
    std::vector<Bone> bones;
    std::vector<std::vector<int>> children;
    std::vector<int> order;   // индексы костей: родители раньше детей
    std::unordered_map<std::string, int> by_name;

    int find(std::string_view name) const;          // -1 если нет
    int size() const { return (int)bones.size(); }
    bool is_descendant(int bone, int ancestor) const;  // bone внутри поддерева ancestor (включая сам ancestor)
    void rebuild();                                  // пересчитать children/order/by_name/bind_world
};

enum Component : uint8_t { k_translation = 1, k_rotation = 2, k_scale = 4 };

struct Channel {
    int bone = -1;
    Component path = k_rotation;
    enum Interp : uint8_t { Linear, Step, Cubic } interp = Linear;
    std::vector<float> times;
    std::vector<float> values;   // 3 (T,S) или 4 (R) на ключ; для Cubic втрое больше (in-tangent, value, out-tangent)
};

struct Clip {
    std::string name;
    float duration = 0;
    std::vector<Channel> channels;
};

// Локальная поза всех костей.
struct Pose {
    std::vector<Transform> local;
    void reset_to(const Skeleton& sk);
};

struct Vertex {
    Vec3 pos;
    Vec3 normal;
    Vec2 uv;
    uint16_t joints[4] = {0, 0, 0, 0};
    float weights[4] = {1, 0, 0, 0};
};

struct Material {
    std::string name;
    float base_color[4] = {1, 1, 1, 1};
    int image = -1;            // индекс в Model::images, -1 = нет текстуры
    bool nearest = false;      // фильтр NEAREST (пиксельные текстуры)
    bool has_emissive = false;
    Vec3 emissive;
    float metallic = 0, roughness = 1;
};

struct Primitive {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    int material = -1;
    bool has_normals = false;
};

struct Image {
    std::string mime;
    std::vector<uint8_t> bytes;   // сырой PNG/JPEG из GLB; декодируйте своим загрузчиком текстур
};

struct Model {
    std::string name;
    bool skinned = false;
    Skeleton skeleton;
    std::vector<Mat4> inverse_bind;   // по индексу joint (как JOINTS_0)
    std::vector<Primitive> primitives;
    std::vector<Material> materials;
    std::vector<Image> images;
    std::vector<Clip> clips;
    std::vector<std::string> warnings;

    int find_clip(std::string_view name) const;
};

// Загрузка .glb (glTF 2.0 binary). Для статичных пропов (щит, клинок, рука) skinned=false,
// позиции уже в пространстве сцены.
bool load_glb(const std::string& path, Model& out, std::string* error = nullptr);
bool load_glb_from_memory(const uint8_t* data, size_t size, Model& out, std::string* error = nullptr);

// =====================================================================================
// 3. Маски по костям и аниматор
// =====================================================================================
struct Bone_Mask {
    std::vector<float> w;   // вес на кость, 0..1

    static Bone_Mask all(const Skeleton& sk, float v = 1.0f);
    static Bone_Mask none(const Skeleton& sk) { return all(sk, 0.0f); }
    // Выставить вес кости и всех её потомков.
    Bone_Mask& set_subtree(const Skeleton& sk, std::string_view bone, float v);
    // Выставить вес одной кости.
    Bone_Mask& set_bone(const Skeleton& sk, std::string_view bone, float v);
    // Маска только для поддерева (остальное 0).
    static Bone_Mask subtree(const Skeleton& sk, std::string_view bone, float v = 1.0f);
    // Всё, кроме поддерева.
    static Bone_Mask except_subtree(const Skeleton& sk, std::string_view bone);
    float operator[](int i) const { return i < (int)w.size() ? w[i] : 0.0f; }
};

enum class Layer_Mode { Override, Additive };

struct Play_Params {
    float speed = 1.0f;
    bool loop = true;
    float fade = 0.2f;        // секунд на кроссфейд с предыдущим состоянием слоя
    float start_time = 0.0f;   // секунды от начала клипа
    bool restart = false;     // перезапустить, даже если клип уже играет
    int next_clip = -1;        // после окончания не-зацикленного клипа плавно перейти сюда (-1 = держать последний кадр)
    float next_fade = 0.2f;
};

// События относятся только к анимации; игровые решения принимает вызывающий код.
struct Clip_Marker { float time=0; std::string label; };
struct Animation_Event {
    int layer=-1, clip=-1;
    uint64_t playback=0;    // Новый номер при смене клипа или явном перезапуске.
    float clip_time=0, update_offset=0;
    std::string label;
};

struct Clip_Window { float begin=0, end=0; std::string label; };
struct Animation_Window_Span {
    int layer=-1, clip=-1;
    uint64_t playback=0, revision=0;
    int64_t iteration=0;
    std::size_t window=0;
    float clip_begin=0,clip_end=0;      // Часть окна, пройденная за текущее обновление.
    float update_begin=0,update_end=0; // Время в секундах от начала текущего обновления.
    std::string label;
};

class Animator {
public:
    void init(const Skeleton* skeleton, const std::vector<Clip>* clips);
    // Сырая выборка клипа в позу (без слоёв и условий); touched — биты Component по костям.
    void sample_clip(const Clip& c, float t, Pose& pose, std::vector<uint8_t>& touched) const;

    // Слой 0 — базовый. Остальные накладываются сверху по маске.
    int add_layer(std::string name, Bone_Mask mask, Layer_Mode mode = Layer_Mode::Override, float weight = 1.0f);
    int layer_count() const { return (int)m_layers.size(); }
    int find_layer(std::string_view name) const;

    void play(int layer, int clip, const Play_Params& p = {});
    void play(int layer, std::string_view clip_name, const Play_Params& p = {});
    void stop(int layer, float fade = 0.2f);                       // плавно убрать слой
    void set_layer_weight(int layer, float weight, float fade_time = 0.0f);
    void set_layer_mask(int layer, Bone_Mask mask);
    void set_speed(int layer, float speed);

    // Перекрыть компоненты кости после всех слоёв (например, переключатели выражений лица).
    void set_override(int bone, uint8_t components, const Transform& value, float weight = 1.0f);
    void clear_override(int bone);

    // Заменяет набор меток целиком; пустой набор отключает события клипа.
    bool set_clip_markers(std::string_view clip, std::vector<Clip_Marker> markers);
    const std::vector<Animation_Event>& events() const { return m_events; }
    bool event_budget_exceeded() const { return m_event_overflow; }
    static constexpr std::size_t max_events_per_update=128;
    // Окна независимы от меток. Возвращает все непустые пересечения
    // открытых окон с пройденным вперёд участком клипа.
    bool set_clip_windows(std::string_view clip, std::vector<Clip_Window> windows);
    const std::vector<Animation_Window_Span>& window_spans() const { return m_window_spans; }
    bool window_budget_exceeded() const { return m_window_overflow; }
    static constexpr std::size_t max_window_spans_per_update=128;

    void update(float dt);
    const Pose& pose() const { return m_pose; }

    // Состояние слоя.
    uint64_t current_playback(int layer) const;  // Ноль, если у слоя нет текущего входящего клипа.
    int current_clip(int layer) const;           // клип, к которому идёт слой (-1 нет)
    float clip_time(int layer) const;
    float normalized_time(int layer) const;      // 0..1 (для зацикленных — внутри цикла)
    bool finished(int layer) const;             // не-зацикленный клип дошёл до конца
    float layer_weight(int layer) const;

private:
    void advance_layers(float dt);
    void sort_frame_events();
    void blend_layers();
    void apply_bone_overrides();

    struct State {
        int clip = -1;
        float time = 0, speed = 1;
        bool loop = true;
        float weight = 0, target = 1, rate = 1e9f;
        int next_clip = -1;
        float next_fade = 0.2f;
        bool done = false;
        bool marker_start_pending = true;
        uint64_t playback = 0;
        int64_t iteration = 0;
    };
    struct Layer {
        std::string name;
        Bone_Mask mask;
        Layer_Mode mode = Layer_Mode::Override;
        float weight = 1, weight_target = 1, weight_rate = 1e9f;
        std::vector<State> states;
    };
    struct Override {
        uint8_t comps = 0;
        Transform value;
        float weight = 0;
    };
    struct Eval {   // результат выборки слоя
        Pose pose;
        std::vector<uint8_t> touched;   // биты Component по костям
    };

    void collect_markers(int layer, State& state, float duration, float raw_end);
    void collect_windows(int layer, const State& state, float duration, float raw_end, float dt);
    void eval_layer(const Layer& layer_value, Eval& out, std::vector<float>& cov, float& layer_coverage) const;

    const Skeleton* m_sk = nullptr;
    const std::vector<Clip>* m_clips = nullptr;
    std::vector<Layer> m_layers;
    std::vector<Override> m_overrides;
    std::vector<std::vector<Clip_Marker>> m_marker_tracks;
    std::vector<Animation_Event> m_events;
    bool m_event_overflow = false;
    uint64_t m_playback_serial = 0;
    struct Window_Track { std::vector<Clip_Window> windows; uint64_t revision=0; };
    std::vector<Window_Track> m_window_tracks;
    std::vector<Animation_Window_Span> m_window_spans;
    uint64_t m_window_revision=0;
    bool m_window_overflow=false;
    Pose m_pose;
};

// =====================================================================================
// 4a. Ограничения суставов — движение описывается условиями, а не формулами
// =====================================================================================
// Всё считается относительно bind-позы кости в пространстве родителя (т.е. «относительно тела»).
// Оси кости: X — сгиб вперёд/назад, Y — вдоль кости (скручивание), Z — отведение в сторону.
// Лимит действует на всё: клипы, IK, процедурные движения.
enum class Joint_Constraint { Euler_XYZ, Hinge, Swing_Twist };

struct Bone_Limits {
    bool enabled = false;
    // Новый режим: ось в локальной bind-системе, без углов Эйлера.
    Joint_Constraint constraint = Joint_Constraint::Euler_XYZ;
    Vec3 joint_axis{1, 0, 0};
    float twist_min_deg = -180, twist_max_deg = 180, swing_max_deg = 180;
    Vec3 min_deg{-180, -180, -180};     // допустимые углы по осям X/Y/Z, градусы
    Vec3 max_deg{180, 180, 180};
    float cone_deg = 180.0f;            // суммарный угол отклонения от bind-ориентации, по любой оси
    Vec3 min_offset{-1e9f, -1e9f, -1e9f};   // допустимое смещение кости от bind-положения (локально, в родителе)
    Vec3 max_offset{1e9f, 1e9f, 1e9f};
    bool lock_scale = false;           // сохранять длину и масштаб сегмента из bind-позы
    float max_speed_deg = 0.0f;          // предельная угловая скорость, град/с (0 = без ограничения)

    // Шарнир вокруг оси X (колено, локоть): остальные оси почти зафиксированы.
    static Bone_Limits hinge(float min_x, float max_x, float slack_deg = 2.0f) {
        Bone_Limits l;
        l.enabled = true;
        l.min_deg = {min_x, -slack_deg, -slack_deg};
        l.max_deg = {max_x, slack_deg, slack_deg};
        return l;
    }
    static Bone_Limits anatomical_hinge(Vec3 axis, float min_angle, float max_angle) {
        Bone_Limits l; l.enabled = true; l.constraint = Joint_Constraint::Hinge;
        l.joint_axis = normalize(axis, {1,0,0}); l.twist_min_deg = min_angle;
        l.twist_max_deg = max_angle; l.swing_max_deg = 0; return l;
    }
    static Bone_Limits swing_twist(Vec3 axis, float min_twist, float max_twist, float max_swing) {
        Bone_Limits l = anatomical_hinge(axis, min_twist, max_twist);
        l.constraint = Joint_Constraint::Swing_Twist; l.swing_max_deg = max_swing; return l;
    }
    static Bone_Limits ball(Vec3 min_d, Vec3 max_d, float cone = 180.0f) {
        Bone_Limits l;
        l.enabled = true;
        l.min_deg = min_d;
        l.max_deg = max_d;
        l.cone_deg = cone;
        return l;
    }
};

// Приводит локальный трансформ кости к допустимому. Возвращает true, если что-то пришлось поправить.
bool clamp_bone_limits(const Bone_Limits& lim, const Transform& bind, Transform& local);

// =====================================================================================
// 4. IK
// =====================================================================================
struct IK_Chain {
    std::string name;
    std::vector<int> bones;     // от корня к кончику; для ноги из одной кости — одна кость
    Vec3 effector;              // точка «подошвы/кисти» в пространстве последней кости
    Vec3 pole{0, 0, 1};         // куда гнуть сустав (направление в пространстве модели), для 2 костей
    Vec3 effector_axis{0, -1, 0};   // в какую сторону от кости лежит «кончик» (для авто-оценки effector)
    bool is_leg = false;         // цепочку ведёт Locomotion, а не set_ik
    float stretch_min = 1.0f;    // допустимое растяжение вдоль кости (только цепочки из 1 кости)
    float stretch_max = 1.0f;
    int ccd_iterations = 12;     // для цепочек из 3+ костей
    float reach = 0;            // длина цепочки в bind-позе (вычисляется при сборке)
    Vec3 bind_effector_model;     // положение effector в bind-позе, пространство модели
    Vec3 root_bind_model;         // положение первой кости в bind-позе
    float foot_height = 0;       // высота effector над «полом» модели в bind-позе

    // Рабочие значения (меняются через Character::ik(...)).
    Vec3 target_world;
    float weight = 0;
    float weight_target = 0;
    float weight_rate = 1e9f;
    // Дополнительная ориентация кисти или стопы; в Character задаётся в мировых координатах.
    bool orientation_enabled = false;
    Quat target_rotation_world;
};

// Решатель. world — матрицы костей в пространстве модели (будут обновлены).
// weight 0..1 смешивает исходные повороты со считанными. Возвращает достигнутую точку effector (модель).
// limits (по индексу кости, может быть nullptr): каждый шаг решателя приводится к пределам суставов.
Vec3 solve_ik(const Skeleton& sk, Pose& pose, std::vector<Mat4>& world, const IK_Chain& chain, Vec3 target_model,
             float weight, const std::vector<Bone_Limits>* limits = nullptr, const Quat* target_rotation_model = nullptr);
void compute_world(const Skeleton& sk, const Pose& pose, std::vector<Mat4>& world);
void update_world_from(const Skeleton& sk, const Pose& pose, std::vector<Mat4>& world, int bone);

// =====================================================================================
// 5. Земля и процедурная локомоция
// =====================================================================================
struct Ground_Sample {
    bool hit = false;
    float y = 0;
    Vec3 normal{0, 1, 0};
};

// Запрос высоты поверхности. Реализуйте поверх вашего воксельного мира:
// верхняя твёрдая поверхность в столбце (x, z) в диапазоне [y_ref - max_down, y_ref + max_up].
class I_Ground {
public:
    virtual ~I_Ground() = default;
    virtual Ground_Sample sample(float x, float z, float y_ref, float max_up, float max_down) const = 0;
};

class Flat_Ground : public I_Ground {
public:
    explicit Flat_Ground(float y = 0) : m_y(y) {}
    Ground_Sample sample(float, float, float, float, float) const override { return {true, m_y, {0, 1, 0}}; }
private:
    float m_y;
};

class Function_Ground : public I_Ground {
public:
    using Fn = std::function<Ground_Sample(float x, float z, float y_ref, float max_up, float max_down)>;
    explicit Function_Ground(Fn fn) : m_fn(std::move(fn)) {}
    Ground_Sample sample(float x, float z, float y_ref, float max_up, float max_down) const override {
        return m_fn(x, z, y_ref, max_up, max_down);
    }
private:
    Fn m_fn;
};

enum class Gait_Mode {
    Alternating,   // ноги разных групп не шагают одновременно (двуногие, четвероногие)
    Independent    // каждая нога шагает, когда ей нужно (ограничено только max_swinging)
};

struct Leg_Params {
    // Условия шага (никаких заранее заданных траекторий):
    float step_height = 0.2f;       // насколько выше препятствия впереди поднимать стопу
    float trigger_dist = 0.2f;      // на каком отдалении от «домашней» точки нужно шагать (при движении)
    float settle_dist = 0.04f;      // то же, когда стоим на месте
    float foot_speed = 2.5f;        // скорость стопы в полёте, ед/с (минимум)
    float foot_speed_mul = 2.5f;     // и не меньше, чем во столько раз быстрее скорости тела — иначе не догонит
    float lift_speed = 5.0f;        // макс. скорость подъёма/опускания стопы, ед/с
    float look_ahead = 0.7f;        // на какую длину вперёд по пути смотреть, выбирая высоту
    float land_dist = 0.08f;        // ближе к цели — стопа уже опускается на поверхность
    float overshoot = 0.8f;        // насколько вперёд от дома ставить ногу, в долях trigger_dist
    float speed_jitter = 0.0f;      // 0..1: случайный разброс скорости стопы между шагами (асинхронность)
    float max_swing_time = 1.5f;     // предохранитель: шаг не длится дольше
    int group = 0;                 // группа для Gait_Mode::Alternating
};

// Опциональный постпроцесс процедурной походки. Не перемещает физический root.
struct Anatomy_Params {
    bool enabled = false;
    float support_shift = 0.45f;   // доля переноса корпуса к опоре
    float max_shift = 0.12f;       // доля средней длины ноги
    float shift_frequency = 3.0f;  // Гц, критически затухающее движение
    float max_shift_speed = 0.9f;  // средних длин ноги в секунду
    float counter_yaw_deg = 8.0f;   // поворот грудной клетки в противофазе шагу
    float arm_swing_deg = 12.0f;     // противофаза рук и ног, если рука не занята IK
    float max_angular_speed_deg = 0; // 0: отключено; иначе итоговая поза, включая IK
};

struct Anatomy_State {
    Vec3 support_center_world;     // среднее положение фактических целевых опор
    Vec3 body_shift_model;
    Vec3 shift_velocity_model;
    float stride = 0;
    int support_count = 0;
};

// Процедурная походка для полного рига. Углы от исходной позы, вперёд по +Z.
enum class Foot_Phase { Flat, Heel_Contact, Toe_Off, Swing, Unsupported };
struct Gait_Params {
    bool enabled = false;
    bool grounded = true;        // Физика передаёт признак опоры; в воздухе ноги ведут только клипы.
    float crouch_scale = .35f;     // Относительно Locomotion_Params::crouch.
    int refinement_passes = 4;    // Число уточнений суставов: 0 отключает, верхний предел — 4.
    float heel_deg = 12, toe_deg = 18;
    float heel_time = 0.14f;       // Секунды на опускание носка после постановки пятки.
    float toe_start = 0.55f;      // При какой доле порога шага начинает подниматься пятка.
    float max_slope_deg = 35;
    float turn_step_deg = 22;      // Переставить стопу вместо скручивания ноги на месте.
    float stride_speed_gain = 0.18f; // Время в секундах: добавка к порогу шага пропорциональна скорости.
    float max_stride_scale = 1.45f;
};
struct Foot_Contact {
    Foot_Phase phase = Foot_Phase::Unsupported;
    bool valid = false;          // Опора найдена, но это не гарантирует, что IK дошёл до цели.
    Vec3 target_world, actual_world, pivot_world, actual_pivot_world;
    Quat target_rotation_world, actual_rotation_world;
    float pitch_deg = 0, position_error = 0, pivot_error = 0;
};

// Массы относительные либо в кг, если весь профиль в кг; смещения локальны для костей.
struct Segment_Mass { int bone = -1; float mass = 0; Vec3 center_local; };
struct Balance_Params {
    bool enabled = false;
    float gain = .25f;          // Смещение к планируемой области опоры.
    float max_shift = .12f;      // Доля средней длины полностью вытянутой ноги.
    float max_speed = .7f;       // Длин ноги в секунду.
    float frequency = 4.f;      // Частота критически затухающей пружины, Гц.
    float prediction_time = .08f; // Прогноз движения корня, с.
    float gravity = 9.81f;     // Единиц мира/с²; значение задаёт игровая физика.
    float max_sole_lift = .15f;  // Предел подъёма края подошвы относительно длины ноги.
    float contact_tolerance = .035f; // Допуск проверки фактического контакта относительно длины ноги.
};
struct Balance_State {
    bool valid = false, has_support = false, stable = false;
    float total_mass = 0, margin = 0, planned_margin = 0;
    Vec3 center_of_mass_world, velocity_world, capture_point_world;
    Vec3 correction_model, correction_velocity_model;
    std::vector<Vec3> planned_hull, actual_hull; // Горизонтальная проекция, y = 0.
    std::vector<float> support_weights; // Оценка доли нагрузки, а не измеренные силы.
};

// Компенсирующий шаг при внешнем горизонтальном толчке.
// На входе только сигнал для анимации (единиц мира/с), не игровой импульс.
enum class Recovery_Phase { Idle, Seeking, Stepping, Landed, No_Foothold, Interrupted };
struct Recovery_Params {
    bool enabled = false;
    float cue_half_life = .40f;          // Секунды.
    float search_time = .32f;            // Сколько секунд ждать свободную ногу и подходящую опору.
    float max_cue_speed = 3.f;            // Длин ноги в секунду.
    float min_outside = .03f;            // Порог выхода за опору как доля длины ноги.
    float min_progress = .035f;          // Минимальный выигрыш по запасу устойчивости как доля длины ноги.
    float max_crouch = .13f;             // Опускание таза в долях длины ноги освобождает место для шага.
    float touchdown_speed = 1.35f;      // Множитель обычной скорости переноса ноги.
};
struct Recovery_State {
    Recovery_Phase phase = Recovery_Phase::Idle;
    int leg = -1;
    Vec3 capture_world, landing_world;
    float before_margin = 0, landing_margin = 0; // Запас устойчивости прогноза в горизонтальных единицах мира.
};

struct Locomotion_Params {
    Gait_Mode mode = Gait_Mode::Alternating;
    int max_swinging = 0;            // 0 = автоматически: половина ног, минимум 1
    float weight = 1.0f;            // 0 = ноги из клипов, 1 = полностью процедурные
    bool adjust_body = true;         // двигать тело вверх/вниз под ноги
    float body_max_speed = 1.5f;      // тело двигается к нужной высоте не быстрее, ед/с
    float crouch = 0.15f;         // при движении тело опускается на эту долю длины ноги (колени сгибаются, шаг становится длиннее)
    bool tilt = true;               // наклон тела по плоскости опор
    float max_tilt_deg = 10.0f;
    float tilt_weight = 0.6f;
    float tilt_max_speed_deg = 60.0f;  // наклон меняется не быстрее, град/с
    float ground_max_up = 0.8f;       // в долях длины ноги
    float ground_max_down = 0.8f;
    float clearance = 0.02f;        // минимальный зазор стопы над поверхностью в полёте
    bool absorb_root_step = true;     // гасить вертикальный скачок корня плавным движением тела
    float root_step_threshold = 0.08f; // скачок корня за один update, начиная с которого он гасится
};

class Character;

class Locomotion {
public:
    struct Leg {
        std::string name;
        int chain = -1;        // индекс в Character::chains_
        Leg_Params params;
        // Состояние
        Vec3 planted;          // мировая точка опоры (effector)
        Vec3 swing_from, swing_to;
        Vec3 pos;                // текущая точка стопы в полёте
        float swing_dist0 = 1;    // горизонтальная дистанция шага в момент старта (для прогресса)
        float swing_time = 0;
        float speed_mul = 1;
        bool swinging = false;
        bool initialized = false;
        Vec3 home_model;        // bind-положение effector в модели (x, y, z)
        Vec3 hip_model;         // bind-положение первой кости
        float len_min = 0, len_max = 0;
        int steps_done = 0;
        Vec3 current;          // текущая целевая точка effector (мир)
        bool articulated_foot = false;
        Vec3 heel_local, toe_local; // Фактические концы подошвы в системе последней кости.
        Vec3 sole_side_local; // Вектор половины ширины, вычисленный по геометрии.
        float sole_bind_height = 0; // Нижний край меша относительно начала координат модели.
        Quat sole_bind, planted_flat, swing_from_flat, swing_to_flat;
        float stance_time = 0, planted_yaw = 0, swing_to_yaw = 0, swing_from_pitch = 0;
        Foot_Contact contact;
    };

    Locomotion_Params params;
    Anatomy_Params anatomy;
    Gait_Params gait;
    Balance_Params balance;
    Recovery_Params recovery;
    const Recovery_State& recovery_state() const { return m_recovery_state; }
    // Вызывать при толчке после изменения положения в игровой физике.
    // Не передавать постоянную скорость корня: походка измеряет её сама.
    bool request_recovery(Vec3 horizontal_velocity_cue);
    const Balance_State& balance_state() const { return m_balance_state; }
    const Anatomy_State& anatomy_state() const { return m_anatomy_state; }
    bool enabled = true;

    int leg_count() const { return (int)m_legs.size(); }
    Leg& leg(int i) { return m_legs[i]; }
    const Leg& leg(int i) const { return m_legs[i]; }
    int find_leg(std::string_view name) const;
    float body_offset() const { return m_body_height_offset; }
    float swing_progress(int leg) const;   // 0..1 для ноги в полёте
    float speed() const { return m_root_speed; }
    void reset() { for (auto& l : m_legs) l.initialized = false; m_body_height_offset = 0; m_have_previous_position = false; m_body_tilt = {}; m_anatomy_state = {}; m_balance_state = {}; m_have_balance_history = false; clear_recovery(); }
    uint32_t seed = 12345;
    Vec3 velocity() const { return m_root_velocity; }

private:
    friend class Character;
    void update(Character& c, float dt);
    float sole_height(const Character& character, const Leg& leg, bool use_balance) const;
    void fit_body_to_ground(Character& character, const Mat4& model_to_world, Vec3 root_position,
                            bool moving, bool use_gait, bool use_balance, float dt);
    void update_support_shift(Character& character, const I_Ground& ground, const Mat4& world_to_model, float dt);
    void apply_gait_counter_rotation(Character& character);
    void update_foot_goal(const Character& character, Leg& leg, Ground_Sample ground_sample,
                          Vec3 home_world, float step_trigger, bool moving,
                          Vec3 move_direction, bool use_balance);
    void refine_sole_contact(Character& character, const Leg& leg, const IK_Chain& chain,
                             const Mat4& world_to_model, Vec3 target, Quat model_rotation,
                             float pitch, Vec3 pivot);
    float rnd();

    std::vector<Leg> m_legs;
    int m_body_bone = -1;
    float m_body_height_offset = 0;
    Quat m_body_tilt;
    Vec3 m_previous_root_position;
    bool m_have_previous_position = false;
    bool m_gait_was_enabled = false;
    bool m_balance_was_enabled = false;
    bool m_was_active = false;
    Vec3 m_root_velocity;
    float m_root_speed = 0;
    Anatomy_State m_anatomy_state;
    Balance_State m_balance_state;
    bool m_have_balance_history = false;
    Vec3 m_previous_center_of_mass;
    Recovery_State m_recovery_state;
    Vec3 m_recovery_cue;
    float m_recovery_wait = 0, m_recovery_crouch = 0, m_recovery_crouch_target = 0;
    bool m_recovery_was_outside = false;
    void clear_recovery();
    void finish_balance(Character& c, float dt);
};

// =====================================================================================
// 6. Описание рига и Character
// =====================================================================================
struct Rig_Profile {
    struct Limb {
        std::string name;        // «Left_Leg»
        std::string root;        // первая кость цепочки
        std::string tip;         // последняя кость (может совпадать с root)
        Vec3 pole;
        Vec3 axis{0, -1, 0};     // направление кончика в пространстве кости (для авто-effector)
        float stretch_min = 1.0f; // растяжение (только для цепочек из одной кости)
        float stretch_max = 1.0f;
        int group = 0;
    };
    std::string body_bone;        // кость, за которую двигаем тело (родитель бёдер); пусто = определить сам
    std::vector<Limb> legs;
    std::vector<Limb> arms;
    std::vector<std::pair<std::string, Bone_Limits>> limits;   // условия по умолчанию (колено/локоть — шарниры и т.д.)

    // Находит Left/Right_Leg, Left/Right_Arm (+ Forearm) по именам костей.
    static Rig_Profile auto_detect(const Skeleton& sk);
};

// Независимое блуждание кости: выбирает цель ВНУТРИ допустимого диапазона и идёт к ней с ограниченной скоростью,
// на месте ждёт случайное время и выбирает новую. Формул движения нет — только диапазон, скорость и паузы.
// Каждая кость блуждает сама по себе, поэтому конечности двигаются асинхронно.
struct Wander_Driver {
    std::string bone;
    Vec3 min_deg{-10, 0, 0};      // диапазон добавки к текущей позе (углы Эйлера XYZ), градусы
    Vec3 max_deg{10, 0, 0};
    float max_speed_deg = 25.0f;   // град/с
    float hold_min = 0.3f;        // пауза в цели, сек
    float hold_max = 1.5f;
    float weight = 1.0f;
    uint32_t seed = 1;
    // служебное
    int bone_index = -1;
    float weight_target = 1.0f, weight_rate = 1e9f;
    Vec3 cur, goal;
    float hold = 0;
    bool init = false;
};

// Ограниченный поиск позы связывает корпус, активные руки и опорные стопы.
struct Full_Body_Params {
    bool enabled = false;
    int passes = 1;                     // От 1 до 3 проходов: до 14, 26 или 38 проб соответственно.
    float max_pelvis_shift = .20f;         // Доля средней длины полностью вытянутой ноги.
    float max_assist_speed = .85f;         // Скорость помощи таза в длинах ноги в секунду, в координатах модели.
    float max_torso_angle_deg = 16.f;
    float max_torso_speed_deg = 90.f;
    float max_stance_drift = .018f;        // Допуск для каждой ноги относительно исходной позы до помощи корпуса.
    bool smooth_release = true;        // Плавное затухание поправки после удаления цели руки.
    float release_half_life = .055f;    // Секунды; действует обычный предел скорости помощи.
    bool protect_landing_pivot = true;
    float max_pivot_regression = .0025f; // Допустимая добавка к ошибке опорного края в долях длины ноги.
    float max_hand_regression = .025f;    // Допуск для каждой руки относительно её длины, если задач две.
};
struct Full_Body_State {
    bool applied = false;
    bool releasing = false;           // Затухание поправки, а не активный расчёт цели руки.
    int active_hands = 0, supports = 0, trials = 0;
    int support_corners = 0, swinging_feet = 0; // Только подтверждённые активные края подошвы.
    float hand_error_before = 0, hand_error_after = 0; // Взвешенная среднеквадратичная ошибка позиции в единицах мира.
    float max_pivot_regression = 0; // Допустимый прирост ошибки опорного края относительно обычной позы этого кадра.
    float max_stance_drift = 0;                       // Смещение любого угла подошвы в единицах мира.
    Vec3 pelvis_assist_model, torso_assist_deg;
};

// Ограниченные моментом приводы плеча и локтя, не модель мышц или сухожилий.
struct Actuator_Params {
    bool enabled = false;
    bool limit_ik = false;                 // Использовать позу IK как цель привода, а не назначать её напрямую.
    float frequency = 4.f;                 // Частота слежения за целью, Гц.
    float damping = 1.f;                    // Отношение к критическому затуханию.
    float gravity = 9.81f;                  // Единиц модели/с².
    float gravity_compensation = .80f;      // Доля компенсации гравитации до ограничения момента.
    float shoulder_torque = 85.f;            // Относительная масса × единицы модели²/с².
    float elbow_torque = 40.f;
    float max_speed_deg = 520.f;
    bool fatigue_enabled = false;
    float fatigue_rate = .40f;             // Скорость накопления усталости при полной нагрузке, с⁻¹.
    float recovery_rate = .65f;            // Скорость восстановления в покое, с⁻¹.
    float max_fatigue_loss = .50f;          // Максимальная потеря момента относительно отдохнувшего привода.
};
// Множители для отдельного плеча или локтя; единица сохраняет общую настройку.
struct Arm_Joint_Profile {
    float strength = 1.f;            // Доступный момент отдохнувшего привода, множитель от 0 до 4.
    float fatigue_rate_scale = 1.f;    // [0,4]
    float recovery_rate_scale = 1.f;   // [0,4]
};
struct Actuator_State {
    int bone = -1;
    bool driving = false, reserved_by_ik = false, saturated = false;
    bool follows_ik = false;
    float load = 0, inertia = 0, gravity_torque = 0, used_torque = 0, error_deg = 0;
    float fatigue = 0, available_torque = 0, fresh_torque = 0;
};

struct Secondary_Bone_Params {
    bool enabled=true;
    Vec3 axis{0,-1,0};       // Направление свисающей детали в локальной системе кости.
    float frequency=2.5f;    // Частота возврата с критическим затуханием, Гц.
    float max_angle_deg=20.f;
    float max_speed_deg=140.f;
    float drag=.11f;         // Угол на единицу относительной скорости движения.
    float inertia=.014f;      // Угол на единицу ускорения точки крепления.
    float turn_lag=.055f;      // Секунды запаздывания относительно поворота родителя.
};
struct Secondary_Motion_Params {
    bool enabled=false;
    Vec3 wind_world;
    bool protect_body=false;  // Проверяются только явно добавленные пары.
    bool protect_fabric=false;
};
struct Secondary_Bone_State {
    int bone=-1;
    Vec3 offset_deg;          // Дополнительный ограниченный поворот в системе родительской кости.
};

class Character {
public:
    Character() = default;
    Character(const Character&) = delete;            // аниматор хранит указатели на скелет/клипы внутри себя
    Character& operator=(const Character&) = delete;

    // Первый добавленный вариант — основной: его скелет и клипы считаются каноническими.
    // Остальные должны иметь те же имена костей (порядок joint может отличаться).
    bool add_variant(const std::string& name, const std::string& glb_path, std::string* error = nullptr);
    bool add_variant(const std::string& name, Model&& model, std::string* error = nullptr);

    int variant_count() const { return (int)m_variants.size(); }
    int find_variant(std::string_view name) const;
    void set_variant(int i);
    int variant() const { return m_variant; }
    const std::string& variant_name(int i) const { return m_variants[i].name; }
    const Model& variant_model(int i) const { return m_variants[i].model; }

    // Собрать риг (IK-цепочки, ноги, руки). Вызывать после первого add_variant.
    // Без аргумента используется Rig_Profile::auto_detect.
    bool build_rig(const Rig_Profile& profile, std::string* error = nullptr);
    bool build_rig(std::string* error = nullptr);

    // --- подсистемы ---
    const Skeleton& skeleton() const { return m_skeleton; }
    const std::vector<Clip>& clips() const { return m_clips; }
    int find_clip(std::string_view name) const;
    const std::vector<Segment_Mass>& segment_masses() const { return m_masses; }
    bool set_segment_mass(std::string_view bone, float mass, Vec3 center_local);
    float total_mass() const;
    Vec3 center_of_mass_world() const;
    Animator& animator() { return m_animator; }
    Locomotion& locomotion() { return m_locomotion; }
    Secondary_Motion_Params& secondary_motion() { return m_secondary; }
    bool set_secondary_bone_profile(std::string_view bone, Secondary_Bone_Params profile);
    // Локальная точка ткани против капсулы тела; радиус в единицах модели.
    bool add_secondary_body_contact(std::string_view cloth, Vec3 point, std::string_view body,
                                 Vec3 capsule_a, Vec3 capsule_b, float radius);
    // Концы капсулы могут двигаться независимо, например локоть и запястье.
    bool add_secondary_limb_contact(std::string_view cloth, Vec3 point,
                                 std::string_view joint_a, Vec3 offset_a,
                                 std::string_view joint_b, Vec3 offset_b, float radius);
    // Точка и капсула должны принадлежать относительно подвижным веткам ткани.
    bool add_secondary_fabric_contact(std::string_view cloth, Vec3 point,
                                   std::string_view edge_a, Vec3 a,
                                   std::string_view edge_b, Vec3 b, float thickness);
    void clear_secondary_body_contacts();
    void clear_secondary_fabric_contacts();
    float secondary_contact_motion_fraction() const { return m_secondary_contact_fraction; }
    float secondary_body_motion_fraction() const { return secondary_contact_motion_fraction(); }
    const std::vector<Secondary_Bone_State>& secondary_bone_states() const { return m_secondary_states; }
    Actuator_Params& arm_actuators() { return m_actuators; }
    void reset_arm_fatigue();
    bool set_arm_joint_profile(std::string_view bone, Arm_Joint_Profile profile);
    bool get_arm_joint_profile(std::string_view bone, Arm_Joint_Profile& profile) const;
    const std::vector<Actuator_State>& arm_actuator_states() const { return m_actuator_states; }
    Full_Body_Params& full_body_ik() { return m_full_body; }
    const Full_Body_State& full_body_state() const { return m_full_body_state; }
    void set_ground(const I_Ground* g) { m_ground = g; }

    // Положение персонажа в мире: позиция (ступни/низ модели) и поворот вокруг Y.
    void set_root(Vec3 position, float yaw_rad);
    void teleport(Vec3 position, float yaw_rad);   // без вывода скорости/смены опорных точек
    Mat4 root_matrix() const;
    Vec3 root_position() const { return m_root_position; }
    float root_yaw() const { return m_root_yaw; }

    // IK произвольных цепочек (руки и т.п.). weight плавно меняется за blend_time секунд.
    int find_chain(std::string_view name) const;
    void set_ik(std::string_view chain, Vec3 target_world, float weight, float blend_time = 0.15f);
    void clear_ik(std::string_view chain, float blend_time = 0.15f);
    // Требуется полная цепочка и активная цель позиции; ноги ведёт походка.
    bool set_ik_orientation(std::string_view chain, Quat rotation_world);
    void clear_ik_orientation(std::string_view chain);
    const IK_Chain& chain(int i) const { return m_chains[i]; }
    IK_Chain& chain(int i) { return m_chains[i]; }   // можно подправить stretch/pole/effector
    int chain_count() const { return (int)m_chains.size(); }

    // Независимое блуждание костей в допустимых диапазонах.
    int add_wander(const Wander_Driver& d);   // индекс драйвера, -1 если кость не найдена
    Wander_Driver& wander(int i) { return m_wanders[i]; }
    void set_wander_weight(int i, float w, float fade_time = 0.2f);
    void clear_wanders() { m_wanders.clear(); }

    // Ограничения суставов.
    Bone_Limits& limits(std::string_view bone);                       // создаёт запись, если её не было (кость должна существовать)
    bool has_limits(std::string_view bone) const;
    void set_limits(std::string_view bone, const Bone_Limits& l);
    // Текстовые правила, например:  Left_Shin  x 0 150  y -3 3  z -3 3  speed 400   (см. README)
    bool load_limits(std::string_view text, std::string* error = nullptr);
    bool load_limits_file(const std::string& path, std::string* error = nullptr);
    const std::vector<Bone_Limits>& all_limits() const { return m_limits; }

    void update(float dt);

    // --- результат ---
    const std::vector<Mat4>& skin_matrices() const { return m_skin_matrices; }       // для текущего варианта, по joint
    const std::vector<Mat4>& bone_world() const { return m_model_matrices; }         // пространство модели, по кости
    Mat4 bone_world_matrix(std::string_view bone) const;                    // мир (с учётом root_matrix)
    const Pose& pose() const { return m_final_pose; }
    std::vector<Vec3> skin_positions(int primitive) const;                 // CPU-скиннинг в пространстве модели
    const std::vector<std::string>& warnings() const { return m_warnings; }

private:
    friend class Locomotion;
    struct Variant {
        std::string name;
        Model model;
        std::vector<int> joint_to_bone;   // joint -> каноническая кость
    };

    void estimate_effector(IK_Chain& ch, std::string* warn) const;
    void finish_chain(IK_Chain& ch);
    void apply_body_offset(float dy, const Quat& tilt, Vec3 horizontal = {});
    void enforce_limits(Pose& pose, float dt, bool speed_limit);
    void enforce_final_speed(float dt);
    void prepare_base_pose(float dt);
    void apply_bone_wander(float dt);
    void solve_hand_targets();
    void apply_powered_hand_targets(float dt);
    void measure_foot_contacts();
    void build_skin_matrices();
    struct Full_Body_Foot {
        const IK_Chain* chain;
        Mat4 baseline;
        const Locomotion::Leg* leg;
        std::array<Vec3,4> corners;
        std::array<Vec3,4> normal{};
        unsigned confirmed=0;
        bool has_pivot_goal=false;
        Vec3 pivot_local, pivot_goal, correction;
        float pivot_error=0, pivot_tolerance=0;
    };
    std::vector<Full_Body_Foot> collect_full_body_support(const Mat4& model_to_world,
        const Mat4& world_to_model, float& reach, float& baseline_pivot_cost);
    void stabilize_full_body_foot(const Full_Body_Foot& foot);
    bool check_full_body_support(const Full_Body_Foot& foot, float& worst_drift,
                                 float& pivot_cost, float& worst_regression) const;
    void solve_full_body(float dt);
    void build_actuators();
    void build_secondary_motion();
    void step_secondary_motion(float dt);
    struct Secondary_Contact_Plan;
    bool add_secondary_contact(int sample,Vec3 point,int end_a,Vec3 a,int end_b,Vec3 b,float radius,bool fabric);
    void rebuild_secondary_contacts();
    void limit_secondary_contacts(Secondary_Contact_Plan& plan,bool advance);
    void drive_arms(float dt, bool powered_ik_pass = false);
    void sync_actuators();
    void report_actuator_capacity(std::size_t i);

    Skeleton m_skeleton;
    std::vector<Clip> m_clips;
    std::vector<Variant> m_variants;
    int m_variant = 0;

    Animator m_animator;
    Locomotion m_locomotion;
    std::vector<IK_Chain> m_chains;
    std::vector<Wander_Driver> m_wanders;
    std::vector<Bone_Limits> m_limits;
    std::vector<Segment_Mass> m_masses;
    void build_mass_profile();
    struct Arm_Drive {
        int bone=-1,chain=-1;
        bool elbow=false, initialized=false;
        Quat rotation;
        Vec3 velocity;
        Quat target;
        bool integrate=false;
        float fatigue=0;
        Arm_Joint_Profile profile;
    };
    struct Secondary_Drive {
        int bone=-1;
        Secondary_Bone_Params profile;
        bool initialized=false;
        Vec3 anchor,anchor_velocity,offset,velocity;
        Quat parent;
    };
    struct Secondary_Contact_Pair {
        int cloth, end_a, end_b;
        Vec3 point, a, b;
        float radius;
        bool fabric;
        float min_distance_sq=0;
        Vec3 world_a, world_b;
    };
    std::vector<Secondary_Contact_Pair> m_secondary_pairs;
    struct Protected_Secondary { std::size_t drive; Quat authored, candidate; };
    struct Secondary_Contact_Plan {
        std::vector<std::size_t> pairs;
        std::vector<Protected_Secondary> drives;
        std::vector<int> fk_order;
    };
    std::array<Secondary_Contact_Plan,4> m_secondary_plans;
    float m_secondary_contact_fraction=1.f;
    Secondary_Motion_Params m_secondary;
    std::vector<Secondary_Drive> m_secondary_drives;
    std::vector<Secondary_Bone_State> m_secondary_states;
    Actuator_Params m_actuators;
    std::vector<Arm_Drive> m_drives;
    std::vector<Actuator_State> m_actuator_states;
    Pose m_prev_pose;
    Pose m_prev_final;
    Full_Body_Params m_full_body;
    Full_Body_State m_full_body_state;
    Vec3 m_previous_pelvis_assist, m_previous_torso_assist;
    Pose m_full_body_base_pose, m_full_body_best_pose; // Буферы поз переиспользуются между пробами решателя.
    bool m_have_prev_final = false;
    bool m_have_prev_pose = false;
    const I_Ground* m_ground = nullptr;

    Vec3 m_root_position;
    float m_root_yaw = 0;
    bool m_teleported = true;

    Pose m_final_pose;
    std::vector<Mat4> m_model_matrices;
    std::vector<Mat4> m_skin_matrices;
    std::vector<std::string> m_warnings;
};

}   // namespace oa
