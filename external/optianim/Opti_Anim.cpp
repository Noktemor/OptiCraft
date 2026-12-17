// Opti_Anim.cpp — реализация модуля анимаций. См. Opti_Anim.hpp.
#include "Opti_Anim.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>

namespace oa {

// =====================================================================================
// 1. Математика
// =====================================================================================
Quat slerp(Quat a, Quat b, float t) {
    float d = dot(a, b);
    if (d < 0.0f) {
        b = {-b.x, -b.y, -b.z, -b.w};
        d = -d;
    }
    if (d > 0.9995f) return nlerp(a, b, t);
    float th = std::acos(clampf(d, -1.0f, 1.0f));
    float s = std::sin(th);
    float wa = std::sin((1.0f - t) * th) / s;
    float wb = std::sin(t * th) / s;
    return Quat{a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb}.normalized();
}

Quat nlerp(Quat a, Quat b, float t) {
    if (dot(a, b) < 0.0f) b = {-b.x, -b.y, -b.z, -b.w};
    return Quat{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t}
        .normalized();
}

Mat4 Mat4::operator*(const Mat4& o) const {
    Mat4 r;
    for (int c = 0; c < 4; ++c)
        for (int rr = 0; rr < 4; ++rr) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += m[k * 4 + rr] * o.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}

Vec3 Mat4::transform_point(Vec3 p) const {
    return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
            m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]};
}

Vec3 Mat4::transform_dir(Vec3 d) const {
    return {m[0] * d.x + m[4] * d.y + m[8] * d.z, m[1] * d.x + m[5] * d.y + m[9] * d.z,
            m[2] * d.x + m[6] * d.y + m[10] * d.z};
}

Quat Mat4::rotation() const {
    Vec3 c0{m[0], m[1], m[2]}, c1{m[4], m[5], m[6]}, c2{m[8], m[9], m[10]};
    c0 = normalize(c0, {1, 0, 0});
    c1 = normalize(c1, {0, 1, 0});
    c2 = normalize(c2, {0, 0, 1});
    // r[row][col]
    float r00 = c0.x, r10 = c0.y, r20 = c0.z;
    float r01 = c1.x, r11 = c1.y, r21 = c1.z;
    float r02 = c2.x, r12 = c2.y, r22 = c2.z;
    float tr = r00 + r11 + r22;
    Quat q;
    if (tr > 0) {
        float s = std::sqrt(tr + 1.0f) * 2.0f;
        q = {(r21 - r12) / s, (r02 - r20) / s, (r10 - r01) / s, 0.25f * s};
    } else if (r00 > r11 && r00 > r22) {
        float s = std::sqrt(1.0f + r00 - r11 - r22) * 2.0f;
        q = {0.25f * s, (r01 + r10) / s, (r02 + r20) / s, (r21 - r12) / s};
    } else if (r11 > r22) {
        float s = std::sqrt(1.0f + r11 - r00 - r22) * 2.0f;
        q = {(r01 + r10) / s, 0.25f * s, (r12 + r21) / s, (r02 - r20) / s};
    } else {
        float s = std::sqrt(1.0f + r22 - r00 - r11) * 2.0f;
        q = {(r02 + r20) / s, (r12 + r21) / s, 0.25f * s, (r10 - r01) / s};
    }
    return q.normalized();
}

Mat4 Mat4::affine_inverse() const {
    float a = m[0], b = m[4], c = m[8];
    float d = m[1], e = m[5], f = m[9];
    float g = m[2], h = m[6], i = m[10];
    float value_a = e * i - f * h, value_b = -(d * i - f * g), value_c = d * h - e * g;
    float det = a * value_a + b * value_b + c * value_c;
    float id = std::fabs(det) > 1e-20f ? 1.0f / det : 0.0f;
    Mat4 r;
    r.m[0] = value_a * id;
    r.m[1] = value_b * id;
    r.m[2] = value_c * id;
    r.m[4] = -(b * i - c * h) * id;
    r.m[5] = (a * i - c * g) * id;
    r.m[6] = -(a * h - b * g) * id;
    r.m[8] = (b * f - c * e) * id;
    r.m[9] = -(a * f - c * d) * id;
    r.m[10] = (a * e - b * d) * id;
    Vec3 t{m[12], m[13], m[14]};
    r.m[12] = -(r.m[0] * t.x + r.m[4] * t.y + r.m[8] * t.z);
    r.m[13] = -(r.m[1] * t.x + r.m[5] * t.y + r.m[9] * t.z);
    r.m[14] = -(r.m[2] * t.x + r.m[6] * t.y + r.m[10] * t.z);
    return r;
}

Mat4 Mat4::from_trs(Vec3 t, Quat q, Vec3 s) {
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    Mat4 r;
    r.m[0] = (1 - 2 * (yy + zz)) * s.x;
    r.m[1] = (2 * (xy + wz)) * s.x;
    r.m[2] = (2 * (xz - wy)) * s.x;
    r.m[4] = (2 * (xy - wz)) * s.y;
    r.m[5] = (1 - 2 * (xx + zz)) * s.y;
    r.m[6] = (2 * (yz + wx)) * s.y;
    r.m[8] = (2 * (xz + wy)) * s.z;
    r.m[9] = (2 * (yz - wx)) * s.z;
    r.m[10] = (1 - 2 * (xx + yy)) * s.z;
    r.m[12] = t.x;
    r.m[13] = t.y;
    r.m[14] = t.z;
    return r;
}

Transform blend(const Transform& a, const Transform& b, float w) {
    return {lerp(a.t, b.t, w), slerp(a.r, b.r, w), lerp(a.s, b.s, w)};
}

Vec3 to_euler_xyz_deg(const Quat& q0) {
    Quat q = q0.normalized();
    float r02 = 2 * (q.x * q.z + q.w * q.y), r12 = 2 * (q.y * q.z - q.w * q.x), r22 = 1 - 2 * (q.x * q.x + q.y * q.y);
    float r01 = 2 * (q.x * q.y - q.w * q.z), r00 = 1 - 2 * (q.y * q.y + q.z * q.z);
    float a, b = std::asin(clampf(r02, -1.0f, 1.0f)), c;
    if (std::fabs(r02) > 0.99999f) {   // «шарнирный замок»: Y = ±90°, отдаём всё в X
        a = std::atan2(2 * (q.x * q.y + q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z));
        c = 0;
    } else {
        a = std::atan2(-r12, r22);
        c = std::atan2(-r01, r00);
    }
    return {a * k_rad2_deg, b * k_rad2_deg, c * k_rad2_deg};
}

Quat from_euler_xyz_deg(Vec3 d) {
    return (Quat::from_axis_angle({1, 0, 0}, d.x * k_deg2_rad) * Quat::from_axis_angle({0, 1, 0}, d.y * k_deg2_rad) *
            Quat::from_axis_angle({0, 0, 1}, d.z * k_deg2_rad))
        .normalized();
}

bool clamp_bone_limits(const Bone_Limits& layer_value, const Transform& bind, Transform& local) {
    if (!layer_value.enabled) return false;
    bool changed = false;
    Quat delta = (bind.r.conjugate() * local.r).normalized();
    Quat d2 = delta;
    if (layer_value.constraint != Joint_Constraint::Euler_XYZ) {
        // q = swing * twist. Проекция векторной части на ось даёт twist.
        Vec3 axis = normalize(layer_value.joint_axis, {1,0,0});
        float proj = dot(Vec3{delta.x, delta.y, delta.z}, axis);
        Quat twist = Quat{axis.x*proj, axis.y*proj, axis.z*proj, delta.w}.normalized();
        Quat swing = (delta * twist.conjugate()).normalized();
        float angle = 2.0f * std::atan2(dot(Vec3{twist.x,twist.y,twist.z},axis), twist.w) * k_rad2_deg;
        angle = std::remainder(angle, 360.0f);
        float bounded = clampf(angle, layer_value.twist_min_deg, layer_value.twist_max_deg);
        float swing_angle = 2.0f * std::atan2(length(Vec3{swing.x,swing.y,swing.z}), std::fabs(swing.w)) * k_rad2_deg;
        float max_swing = layer_value.constraint == Joint_Constraint::Hinge ? 0.0f : clampf(layer_value.swing_max_deg, 0, 180);
        if (swing_angle > max_swing && swing_angle > 1e-6f) swing = slerp(Quat{}, swing, max_swing / swing_angle);
        d2 = (swing * Quat::from_axis_angle(axis, bounded*k_deg2_rad)).normalized();
        changed = length(Vec3{(delta*d2.conjugate()).x,(delta*d2.conjugate()).y,(delta*d2.conjugate()).z}) > 1e-6f;
    } else {
    Vec3 e = to_euler_xyz_deg(delta);
    Vec3 e2{clampf(e.x, layer_value.min_deg.x, layer_value.max_deg.x), clampf(e.y, layer_value.min_deg.y, layer_value.max_deg.y), clampf(e.z, layer_value.min_deg.z, layer_value.max_deg.z)};
    if (std::fabs(e2.x - e.x) > 1e-3f || std::fabs(e2.y - e.y) > 1e-3f || std::fabs(e2.z - e.z) > 1e-3f) {
        d2 = from_euler_xyz_deg(e2);
        changed = true;
    }
    }
    if (layer_value.cone_deg < 179.9f) {
        float ang = 2.0f * std::acos(std::min(1.0f, std::fabs(d2.w))) * k_rad2_deg;
        if (ang > layer_value.cone_deg + 1e-3f) {
            d2 = slerp(Quat{}, d2, layer_value.cone_deg / ang);
            changed = true;
        }
    }
    if (changed) local.r = (bind.r * d2).normalized();
    Vec3 o = local.t - bind.t;
    Vec3 o2{clampf(o.x, layer_value.min_offset.x, layer_value.max_offset.x), clampf(o.y, layer_value.min_offset.y, layer_value.max_offset.y),
            clampf(o.z, layer_value.min_offset.z, layer_value.max_offset.z)};
    if (std::fabs(o2.x - o.x) > 1e-6f || std::fabs(o2.y - o.y) > 1e-6f || std::fabs(o2.z - o.z) > 1e-6f) {
        local.t = bind.t + o2;
        changed = true;
    }
    if (layer_value.lock_scale && length_sq(local.s-bind.s)>1e-12f) {
        local.s=bind.s; changed=true;
    }
    return changed;
}

// =====================================================================================
// Скелет, поза
// =====================================================================================
int Skeleton::find(std::string_view name) const {
    auto it = by_name.find(std::string(name));
    return it == by_name.end() ? -1 : it->second;
}

bool Skeleton::is_descendant(int bone, int ancestor) const {
    for (int b = bone; b >= 0; b = bones[b].parent)
        if (b == ancestor) return true;
    return false;
}

void Skeleton::rebuild() {
    int n = (int)bones.size();
    children.assign(n, {});
    by_name.clear();
    std::vector<int> roots;
    for (int i = 0; i < n; ++i) {
        by_name[bones[i].name] = i;
        if (bones[i].parent >= 0) children[bones[i].parent].push_back(i);
        else roots.push_back(i);
    }
    order.clear();
    order.reserve(n);
    for (size_t k = 0; k < roots.size(); ++k) order.push_back(roots[k]);
    for (size_t k = 0; k < order.size(); ++k)
        for (int c : children[order[k]]) order.push_back(c);
    for (int b : order) {
        Mat4 local = bones[b].bind.to_mat4();
        bones[b].bind_world = bones[b].parent >= 0 ? bones[bones[b].parent].bind_world * local : local;
    }
}

void Pose::reset_to(const Skeleton& sk) {
    local.resize(sk.bones.size());
    for (size_t i = 0; i < sk.bones.size(); ++i) local[i] = sk.bones[i].bind;
}

int Model::find_clip(std::string_view n) const {
    for (size_t i = 0; i < clips.size(); ++i)
        if (clips[i].name == n) return (int)i;
    return -1;
}

// =====================================================================================
// Мини-JSON
// =====================================================================================
namespace {

struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    double num = 0;
    bool b = false;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    const Json* get(std::string_view key) const {
        if (type != Obj) return nullptr;
        for (auto& kv : obj)
            if (kv.first == key) return &kv.second;
        return nullptr;
    }
    bool has(std::string_view key) const { return get(key) != nullptr; }
    double number(std::string_view key, double def = 0) const {
        const Json* j = get(key);
        return j && j->type == Num ? j->num : def;
    }
    int integer(std::string_view key, int def = -1) const {
        const Json* j = get(key);
        return j && j->type == Num ? (int)j->num : def;
    }
    std::string string(std::string_view key, const std::string& def = {}) const {
        const Json* j = get(key);
        return j && j->type == Str ? j->str : def;
    }
    const std::vector<Json>& array(std::string_view key) const {
        static const std::vector<Json> empty;
        const Json* j = get(key);
        return j && j->type == Arr ? j->arr : empty;
    }
};

struct Json_Parser {
    const char* p;
    const char* end;
    std::string err;

    void ws() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    }
    bool fail(const char* m) {
        if (err.empty()) err = m;
        return false;
    }
    static void put_utf8(std::string& s, unsigned cp) {
        if (cp < 0x80) s += (char)cp;
        else if (cp < 0x800) {
            s += (char)(0xC0 | (cp >> 6));
            s += (char)(0x80 | (cp & 0x3F));
        } else {
            s += (char)(0xE0 | (cp >> 12));
            s += (char)(0x80 | ((cp >> 6) & 0x3F));
            s += (char)(0x80 | (cp & 0x3F));
        }
    }
    bool parse_string(std::string& out) {
        if (p >= end || *p != '"') return fail("json: ожидалась строка");
        ++p;
        while (p < end && *p != '"') {
            if (*p == '\\') {
                ++p;
                if (p >= end) return fail("json: обрыв строки");
                switch (*p) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'u': {
                        if (end - p < 5) return fail("json: плохой \\u");
                        unsigned cp = (unsigned)std::strtoul(std::string(p + 1, p + 5).c_str(), nullptr, 16);
                        put_utf8(out, cp);
                        p += 4;
                        break;
                    }
                    default: out += *p; break;
                }
                ++p;
            } else out += *p++;
        }
        if (p >= end) return fail("json: строка не закрыта");
        ++p;
        return true;
    }
    bool parse(Json& j) {
        ws();
        if (p >= end) return fail("json: неожиданный конец");
        char c = *p;
        if (c == '{') {
            ++p;
            j.type = Json::Obj;
            ws();
            if (p < end && *p == '}') { ++p; return true; }
            while (true) {
                ws();
                std::string key;
                if (!parse_string(key)) return false;
                ws();
                if (p >= end || *p != ':') return fail("json: ожидалось ':'");
                ++p;
                Json v;
                if (!parse(v)) return false;
                j.obj.emplace_back(std::move(key), std::move(v));
                ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == '}') { ++p; return true; }
                return fail("json: ожидалось ',' или '}'");
            }
        }
        if (c == '[') {
            ++p;
            j.type = Json::Arr;
            ws();
            if (p < end && *p == ']') { ++p; return true; }
            while (true) {
                Json v;
                if (!parse(v)) return false;
                j.arr.push_back(std::move(v));
                ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == ']') { ++p; return true; }
                return fail("json: ожидалось ',' или ']'");
            }
        }
        if (c == '"') {
            j.type = Json::Str;
            return parse_string(j.str);
        }
        if (end - p >= 4 && !std::strncmp(p, "true", 4)) { p += 4; j.type = Json::Bool; j.b = true; return true; }
        if (end - p >= 5 && !std::strncmp(p, "false", 5)) { p += 5; j.type = Json::Bool; j.b = false; return true; }
        if (end - p >= 4 && !std::strncmp(p, "null", 4)) { p += 4; j.type = Json::Null; return true; }
        char* e = nullptr;
        double v = std::strtod(p, &e);
        if (e == p) return fail("json: неизвестный токен");
        p = e;
        j.type = Json::Num;
        j.num = v;
        return true;
    }
};

// =====================================================================================
// Разбор данных glTF
// =====================================================================================
struct Gltf {
    Json root;
    const uint8_t* bin = nullptr;
    size_t bin_size = 0;
};

int comp_count(const std::string& t) {
    if (t == "SCALAR") return 1;
    if (t == "VEC2") return 2;
    if (t == "VEC3") return 3;
    if (t == "VEC4") return 4;
    if (t == "MAT2") return 4;
    if (t == "MAT3") return 9;
    if (t == "MAT4") return 16;
    return 0;
}

int comp_size(int ct) {
    switch (ct) {
        case 5120: case 5121: return 1;
        case 5122: case 5123: return 2;
        case 5125: case 5126: return 4;
    }
    return 0;
}

float read_comp(const uint8_t* p, int ct, bool normalized) {
    switch (ct) {
        case 5120: { int8_t v; std::memcpy(&v, p, 1); return normalized ? std::max(v / 127.0f, -1.0f) : (float)v; }
        case 5121: { uint8_t v = *p; return normalized ? v / 255.0f : (float)v; }
        case 5122: { int16_t v; std::memcpy(&v, p, 2); return normalized ? std::max(v / 32767.0f, -1.0f) : (float)v; }
        case 5123: { uint16_t v; std::memcpy(&v, p, 2); return normalized ? v / 65535.0f : (float)v; }
        case 5125: { uint32_t v; std::memcpy(&v, p, 4); return (float)v; }
        case 5126: { float v; std::memcpy(&v, p, 4); return v; }
    }
    return 0;
}

// Читает аксессор в float. force_normalized — для WEIGHTS/UV, когда формат целочисленный.
bool read_accessor(const Gltf& g, int idx, std::vector<float>& out, int& comps, bool force_normalized, std::string& err) {
    const auto& accs = g.root.array("accessors");
    if (idx < 0 || idx >= (int)accs.size()) { err = "gltf: плохой индекс accessor"; return false; }
    const Json& a = accs[idx];
    int count = a.integer("count", 0);
    int ct = a.integer("componentType", 0);
    comps = comp_count(a.string("type"));
    int cs = comp_size(ct);
    if (!comps || !cs) { err = "gltf: неизвестный тип accessor"; return false; }
    bool normalized = force_normalized || (a.has("normalized") && a.get("normalized")->b);
    out.assign((size_t)count * comps, 0.0f);
    if (!a.has("bufferView")) return true;   // нули (sparse не поддерживается)
    const auto& views = g.root.array("bufferViews");
    int bvi = a.integer("bufferView");
    if (bvi < 0 || bvi >= (int)views.size()) { err = "gltf: плохой bufferView"; return false; }
    const Json& bv = views[bvi];
    size_t off = (size_t)bv.number("byteOffset", 0) + (size_t)a.number("byteOffset", 0);
    size_t stride = (size_t)bv.number("byteStride", 0);
    if (!stride) stride = (size_t)cs * comps;
    if (off + (count ? (size_t)(count - 1) * stride + (size_t)cs * comps : 0) > g.bin_size) {
        err = "gltf: accessor выходит за границы буфера";
        return false;
    }
    for (int i = 0; i < count; ++i)
        for (int c = 0; c < comps; ++c) out[(size_t)i * comps + c] = read_comp(g.bin + off + i * stride + (size_t)c * cs, ct, normalized);
    return true;
}

Transform node_transform(const Json& n) {
    Transform t;
    if (const Json* m = n.get("matrix"); m && m->arr.size() == 16) {
        Mat4 mm;
        for (int i = 0; i < 16; ++i) mm.m[i] = (float)m->arr[i].num;
        t.t = mm.translation();
        t.s = {length({mm.m[0], mm.m[1], mm.m[2]}), length({mm.m[4], mm.m[5], mm.m[6]}), length({mm.m[8], mm.m[9], mm.m[10]})};
        t.r = mm.rotation();
        return t;
    }
    if (const Json* v = n.get("translation"); v && v->arr.size() == 3)
        t.t = {(float)v->arr[0].num, (float)v->arr[1].num, (float)v->arr[2].num};
    if (const Json* v = n.get("rotation"); v && v->arr.size() == 4)
        t.r = Quat{(float)v->arr[0].num, (float)v->arr[1].num, (float)v->arr[2].num, (float)v->arr[3].num}.normalized();
    if (const Json* v = n.get("scale"); v && v->arr.size() == 3)
        t.s = {(float)v->arr[0].num, (float)v->arr[1].num, (float)v->arr[2].num};
    return t;
}

}   // namespace

bool load_glb(const std::string& path, Model& out, std::string* error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        if (error) *error = "не удалось открыть файл: " + path;
        return false;
    }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    bool ok = load_glb_from_memory(data.data(), data.size(), out, error);
    if (ok) {
        size_t s = path.find_last_of("/\\");
        std::string stem = path.substr(s == std::string::npos ? 0 : s + 1);
        if (size_t d = stem.rfind('.'); d != std::string::npos) stem.resize(d);
        out.name = stem;
    }
    return ok;
}

bool load_glb_from_memory(const uint8_t* data, size_t size, Model& out, std::string* error) {
    std::string err;
    auto fail = [&](const std::string& m) {
        if (error) *error = m;
        return false;
    };
    out = Model{};
    if (size < 20 || std::memcmp(data, "glTF", 4) != 0) return fail("это не GLB (нет сигнатуры glTF)");
    uint32_t version, total;
    std::memcpy(&version, data + 4, 4);
    std::memcpy(&total, data + 8, 4);
    if (version != 2) return fail("поддерживается только glTF 2.0");
    if (total > size) total = (uint32_t)size;

    Gltf g;
    const uint8_t* json_ptr = nullptr;
    size_t json_len = 0;
    size_t pos = 12;
    while (pos + 8 <= total) {
        uint32_t len, type;
        std::memcpy(&len, data + pos, 4);
        std::memcpy(&type, data + pos + 4, 4);
        pos += 8;
        if (pos + len > total) return fail("GLB: чанк выходит за границы файла");
        if (type == 0x4E4F534A) { json_ptr = data + pos; json_len = len; }
        else if (type == 0x004E4942 && !g.bin) { g.bin = data + pos; g.bin_size = len; }
        pos += (len + 3u) & ~3u;
    }
    if (!json_ptr) return fail("GLB: нет JSON-чанка");
    Json_Parser jp{(const char*)json_ptr, (const char*)json_ptr + json_len, {}};
    if (!jp.parse(g.root)) return fail(jp.err);

    const auto& nodes_j = g.root.array("nodes");
    int n_nodes = (int)nodes_j.size();
    std::vector<int> node_parent(n_nodes, -1);
    for (int i = 0; i < n_nodes; ++i)
        for (const Json& c : nodes_j[i].array("children"))
            if ((int)c.num >= 0 && (int)c.num < n_nodes) node_parent[(int)c.num] = i;
    std::vector<Transform> node_local(n_nodes);
    for (int i = 0; i < n_nodes; ++i) node_local[i] = node_transform(nodes_j[i]);
    std::vector<Mat4> node_world(n_nodes);
    std::vector<char> done(n_nodes, 0);
    std::function<const Mat4&(int)> world_of = [&](int i) -> const Mat4& {
        if (!done[i]) {
            Mat4 l = node_local[i].to_mat4();
            node_world[i] = node_parent[i] >= 0 ? world_of(node_parent[i]) * l : l;
            done[i] = 1;
        }
        return node_world[i];
    };
    for (int i = 0; i < n_nodes; ++i) world_of(i);

    // --- материалы ---
    const auto& textures_j = g.root.array("textures");
    const auto& samplers_j = g.root.array("samplers");
    for (const Json& m : g.root.array("materials")) {
        Material mat;
        mat.name = m.string("name");
        if (const Json* pbr = m.get("pbrMetallicRoughness")) {
            if (const Json* bc = pbr->get("baseColorFactor"); bc && bc->arr.size() == 4)
                for (int i = 0; i < 4; ++i) mat.base_color[i] = (float)bc->arr[i].num;
            mat.metallic = (float)pbr->number("metallicFactor", 1.0);
            mat.roughness = (float)pbr->number("roughnessFactor", 1.0);
            if (const Json* bt = pbr->get("baseColorTexture")) {
                int ti = bt->integer("index");
                if (ti >= 0 && ti < (int)textures_j.size()) {
                    mat.image = textures_j[ti].integer("source");
                    int si = textures_j[ti].integer("sampler");
                    if (si >= 0 && si < (int)samplers_j.size()) mat.nearest = samplers_j[si].integer("magFilter") == 9728;
                }
            }
        }
        if (const Json* ef = m.get("emissiveFactor"); ef && ef->arr.size() == 3) {
            mat.emissive = {(float)ef->arr[0].num, (float)ef->arr[1].num, (float)ef->arr[2].num};
            mat.has_emissive = length_sq(mat.emissive) > 0;
        }
        out.materials.push_back(std::move(mat));
    }

    // --- изображения ---
    const auto& views_j = g.root.array("bufferViews");
    for (const Json& im : g.root.array("images")) {
        Image img;
        img.mime = im.string("mimeType");
        int bv = im.integer("bufferView");
        if (bv >= 0 && bv < (int)views_j.size()) {
            size_t off = (size_t)views_j[bv].number("byteOffset", 0), len = (size_t)views_j[bv].number("byteLength", 0);
            if (off + len <= g.bin_size) img.bytes.assign(g.bin + off, g.bin + off + len);
        } else out.warnings.push_back("изображение по uri не поддерживается (только встроенные в GLB)");
        out.images.push_back(std::move(img));
    }

    // --- скин и скелет ---
    const auto& skins_j = g.root.array("skins");
    int skin_idx = -1;
    for (int i = 0; i < n_nodes && skin_idx < 0; ++i)
        if (nodes_j[i].has("mesh") && nodes_j[i].has("skin")) skin_idx = nodes_j[i].integer("skin");
    std::vector<int> node_to_joint(n_nodes, -1);
    if (skin_idx >= 0 && skin_idx < (int)skins_j.size()) {
        out.skinned = true;
        const Json& sk = skins_j[skin_idx];
        const auto& joints = sk.array("joints");
        for (size_t j = 0; j < joints.size(); ++j) node_to_joint[(int)joints[j].num] = (int)j;
        out.skeleton.bones.resize(joints.size());
        for (size_t j = 0; j < joints.size(); ++j) {
            int node = (int)joints[j].num;
            Bone& b = out.skeleton.bones[j];
            b.name = nodes_j[node].string("name", "joint_" + std::to_string(j));
            b.bind = node_local[node];
            int p = node_parent[node];
            while (p >= 0 && node_to_joint[p] < 0) p = node_parent[p];
            b.parent = p >= 0 ? node_to_joint[p] : -1;
            if (b.parent < 0 && node_parent[node] >= 0) {
                // над корнем скелета есть не-joint узлы: сворачиваем их в bind корня
                Mat4 anc = world_of(node_parent[node]);
                Mat4 full = anc * node_local[node].to_mat4();
                b.bind.t = full.translation();
                b.bind.r = full.rotation();
            }
        }
        out.skeleton.rebuild();
        std::vector<float> ibm;
        int comps = 0;
        out.inverse_bind.resize(joints.size());
        if (sk.has("inverseBindMatrices") && read_accessor(g, sk.integer("inverseBindMatrices"), ibm, comps, false, err) &&
            ibm.size() >= joints.size() * 16) {
            for (size_t j = 0; j < joints.size(); ++j) std::memcpy(out.inverse_bind[j].m, &ibm[j * 16], 64);
        } else {
            for (size_t j = 0; j < joints.size(); ++j) out.inverse_bind[j] = out.skeleton.bones[j].bind_world.affine_inverse();
            out.warnings.push_back("inverseBindMatrices нет — посчитаны из bind-позы");
        }
    }

    // --- меши ---
    const auto& meshes_j = g.root.array("meshes");
    for (int ni = 0; ni < n_nodes; ++ni) {
        const Json& n = nodes_j[ni];
        int mi = n.integer("mesh");
        if (mi < 0 || mi >= (int)meshes_j.size()) continue;
        bool node_skinned = n.has("skin");
        if (out.skinned && !node_skinned) {
            out.warnings.push_back("статичный меш внутри скинованной модели пропущен: " + n.string("name"));
            continue;
        }
        const Mat4& value_w = node_world[ni];
        Mat4 normal_m = value_w;   // для равномерного масштаба хватает
        for (const Json& pj : meshes_j[mi].array("primitives")) {
            if (pj.integer("mode", 4) != 4) { out.warnings.push_back("не-треугольный примитив пропущен"); continue; }
            const Json* attrs = pj.get("attributes");
            if (!attrs || !attrs->has("POSITION")) continue;
            Primitive prim;
            prim.material = pj.integer("material", -1);
            std::vector<float> pos, nor, uv, jnt, wgt;
            int c = 0;
            if (!read_accessor(g, attrs->integer("POSITION"), pos, c, false, err)) return fail(err);
            size_t nv = pos.size() / 3;
            if (attrs->has("NORMAL") && read_accessor(g, attrs->integer("NORMAL"), nor, c, false, err)) prim.has_normals = true;
            if (attrs->has("TEXCOORD_0")) read_accessor(g, attrs->integer("TEXCOORD_0"), uv, c, true, err);
            bool has_skin = node_skinned && attrs->has("JOINTS_0") && attrs->has("WEIGHTS_0");
            if (has_skin) {
                read_accessor(g, attrs->integer("JOINTS_0"), jnt, c, false, err);
                read_accessor(g, attrs->integer("WEIGHTS_0"), wgt, c, true, err);
            }
            prim.vertices.resize(nv);
            for (size_t i = 0; i < nv; ++i) {
                Vertex& v = prim.vertices[i];
                v.pos = {pos[i * 3], pos[i * 3 + 1], pos[i * 3 + 2]};
                if (prim.has_normals) v.normal = {nor[i * 3], nor[i * 3 + 1], nor[i * 3 + 2]};
                if (uv.size() >= (i + 1) * 2) v.uv = {uv[i * 2], uv[i * 2 + 1]};
                if (!out.skinned) {
                    v.pos = value_w.transform_point(v.pos);
                    if (prim.has_normals) v.normal = normalize(normal_m.transform_dir(v.normal));
                } else if (has_skin && jnt.size() >= (i + 1) * 4 && wgt.size() >= (i + 1) * 4) {
                    float sum = wgt[i * 4] + wgt[i * 4 + 1] + wgt[i * 4 + 2] + wgt[i * 4 + 3];
                    for (int k = 0; k < 4; ++k) {
                        v.joints[k] = (uint16_t)jnt[i * 4 + k];
                        v.weights[k] = sum > 1e-6f ? wgt[i * 4 + k] / sum : (k == 0 ? 1.0f : 0.0f);
                    }
                }
            }
            if (pj.has("indices")) {
                std::vector<float> idx;
                if (!read_accessor(g, pj.integer("indices"), idx, c, false, err)) return fail(err);
                prim.indices.resize(idx.size());
                for (size_t i = 0; i < idx.size(); ++i) prim.indices[i] = (uint32_t)idx[i];
            } else {
                prim.indices.resize(nv);
                for (size_t i = 0; i < nv; ++i) prim.indices[i] = (uint32_t)i;
            }
            if (!prim.has_normals) {   // сглаженные нормали на случай отсутствия (пропсы)
                for (auto& v : prim.vertices) v.normal = {};
                for (size_t i = 0; i + 2 < prim.indices.size(); i += 3) {
                    Vertex &a = prim.vertices[prim.indices[i]], &b = prim.vertices[prim.indices[i + 1]],
                           &d = prim.vertices[prim.indices[i + 2]];
                    Vec3 fn = cross(b.pos - a.pos, d.pos - a.pos);
                    a.normal += fn; b.normal += fn; d.normal += fn;
                }
                for (auto& v : prim.vertices) v.normal = normalize(v.normal);
            }
            out.primitives.push_back(std::move(prim));
        }
    }

    // --- клипы ---
    if (out.skinned) {
        for (const Json& aj : g.root.array("animations")) {
            Clip clip;
            clip.name = aj.string("name", "clip" + std::to_string(out.clips.size()));
            const auto& samplers = aj.array("samplers");
            for (const Json& cj : aj.array("channels")) {
                const Json* tgt = cj.get("target");
                if (!tgt) continue;
                int node = tgt->integer("node");
                int joint = node >= 0 && node < n_nodes ? node_to_joint[node] : -1;
                std::string path_s = tgt->string("path");
                int si = cj.integer("sampler");
                if (joint < 0 || si < 0 || si >= (int)samplers.size()) {
                    out.warnings.push_back("канал клипа '" + clip.name + "' пропущен (узел не joint или path=" + path_s + ")");
                    continue;
                }
                Channel ch;
                ch.bone = joint;
                if (path_s == "translation") ch.path = k_translation;
                else if (path_s == "rotation") ch.path = k_rotation;
                else if (path_s == "scale") ch.path = k_scale;
                else { out.warnings.push_back("канал '" + path_s + "' не поддерживается"); continue; }
                const Json& s = samplers[si];
                std::string in = s.string("interpolation", "LINEAR");
                ch.interp = in == "STEP" ? Channel::Step : (in == "CUBICSPLINE" ? Channel::Cubic : Channel::Linear);
                int comps = 0;
                if (!read_accessor(g, s.integer("input"), ch.times, comps, false, err)) return fail(err);
                if (!read_accessor(g, s.integer("output"), ch.values, comps, ch.path == k_rotation, err)) return fail(err);
                if (ch.times.empty()) continue;
                for (float t : ch.times) clip.duration = std::max(clip.duration, t);
                clip.channels.push_back(std::move(ch));
            }
            out.clips.push_back(std::move(clip));
        }
    }
    return true;
}

// =====================================================================================
// 3. Bone_Mask и Animator
// =====================================================================================
Bone_Mask Bone_Mask::all(const Skeleton& sk, float v) {
    Bone_Mask m;
    m.w.assign(sk.bones.size(), v);
    return m;
}

Bone_Mask& Bone_Mask::set_bone(const Skeleton& sk, std::string_view bone, float v) {
    int b = sk.find(bone);
    if (b >= 0) {
        if (w.size() < sk.bones.size()) w.resize(sk.bones.size(), 0.0f);
        w[b] = v;
    }
    return *this;
}

Bone_Mask& Bone_Mask::set_subtree(const Skeleton& sk, std::string_view bone, float v) {
    int root = sk.find(bone);
    if (root < 0) return *this;
    if (w.size() < sk.bones.size()) w.resize(sk.bones.size(), 0.0f);
    for (int i = 0; i < sk.size(); ++i)
        if (sk.is_descendant(i, root)) w[i] = v;
    return *this;
}

Bone_Mask Bone_Mask::subtree(const Skeleton& sk, std::string_view bone, float v) {
    return none(sk).set_subtree(sk, bone, v);
}

Bone_Mask Bone_Mask::except_subtree(const Skeleton& sk, std::string_view bone) {
    return all(sk, 1.0f).set_subtree(sk, bone, 0.0f);
}

void Animator::init(const Skeleton* skeleton, const std::vector<Clip>* clips) {
    m_sk = skeleton;
    m_clips = clips;
    m_layers.clear();
    m_marker_tracks.assign(m_clips?m_clips->size():0,{});
    m_events.clear();
    m_event_overflow=false;
    m_window_tracks.assign(m_clips?m_clips->size():0,{});
    m_window_spans.clear();
    m_window_overflow=false;
    m_overrides.assign(m_sk->bones.size(), {});
    m_pose.reset_to(*m_sk);
}

int Animator::add_layer(std::string name, Bone_Mask mask, Layer_Mode mode, float weight) {
    Layer layer_value;
    layer_value.name = std::move(name);
    layer_value.mask = std::move(mask);
    if (layer_value.mask.w.size() < m_sk->bones.size()) layer_value.mask.w.resize(m_sk->bones.size(), 0.0f);
    layer_value.mode = mode;
    layer_value.weight = layer_value.weight_target = weight;
    m_layers.push_back(std::move(layer_value));
    return (int)m_layers.size() - 1;
}

int Animator::find_layer(std::string_view name) const {
    for (size_t i = 0; i < m_layers.size(); ++i)
        if (m_layers[i].name == name) return (int)i;
    return -1;
}

void Animator::play(int layer, std::string_view clip_name, const Play_Params& p) {
    for (size_t i = 0; i < m_clips->size(); ++i)
        if ((*m_clips)[i].name == clip_name) {
            play(layer, (int)i, p);
            return;
        }
}

void Animator::play(int layer, int clip, const Play_Params& p) {
    if (layer < 0 || layer >= (int)m_layers.size() || clip < 0 || clip >= (int)m_clips->size()) return;
    Layer& layer_value = m_layers[layer];
    // Тот же клип уже целевой: только обновить параметры.
    if (!layer_value.states.empty()) {
        State& cur = layer_value.states.back();
        if (cur.clip == clip && cur.target >= 1.0f && !p.restart && !cur.done) {
            cur.speed = p.speed;
            cur.loop = p.loop;
            cur.next_clip = p.next_clip;
            cur.next_fade = p.next_fade;
            return;
        }
    }
    State s;
    s.clip = clip;
    s.playback=++m_playback_serial;
    s.time = p.start_time;
    s.speed = p.speed;
    s.loop = p.loop;
    s.next_clip = p.next_clip;
    s.next_fade = p.next_fade;
    bool instant = p.fade <= 0.0f || (layer_value.states.empty() && layer == 0);
    if (instant) {
        layer_value.states.clear();
        s.weight = 1;
        s.target = 1;
    } else {
        for (auto& o : layer_value.states) {
            o.target = 0;
            o.rate = 1.0f / p.fade;
        }
        s.weight = 0;
        s.target = 1;
        s.rate = 1.0f / p.fade;
    }
    layer_value.states.push_back(s);
}

void Animator::stop(int layer, float fade) {
    if (layer < 0 || layer >= (int)m_layers.size()) return;
    Layer& layer_value = m_layers[layer];
    if (fade <= 0.0f) { layer_value.states.clear(); return; }
    for (auto& s : layer_value.states) {
        s.target = 0;
        s.rate = 1.0f / fade;
    }
}

void Animator::set_layer_weight(int layer, float weight, float fade_time) {
    if (layer < 0 || layer >= (int)m_layers.size()) return;
    Layer& layer_value = m_layers[layer];
    layer_value.weight_target = saturate(weight);
    layer_value.weight_rate = fade_time > 0.0f ? std::fabs(layer_value.weight_target - layer_value.weight) / fade_time : 1e9f;
}

void Animator::set_layer_mask(int layer, Bone_Mask mask) {
    if (layer < 0 || layer >= (int)m_layers.size()) return;
    mask.w.resize(m_sk->bones.size(), 0.0f);
    m_layers[layer].mask = std::move(mask);
}

void Animator::set_speed(int layer, float speed) {
    if (layer < 0 || layer >= (int)m_layers.size()) return;
    for (auto& s : m_layers[layer].states) s.speed = speed;
}

void Animator::set_override(int bone, uint8_t components, const Transform& value, float weight) {
    if (bone < 0 || bone >= (int)m_overrides.size()) return;
    m_overrides[bone] = {components, value, saturate(weight)};
}

void Animator::clear_override(int bone) {
    if (bone >= 0 && bone < (int)m_overrides.size()) m_overrides[bone] = {};
}

uint64_t Animator::current_playback(int layer) const {
    if(layer<0 || layer>=int(m_layers.size()))return 0;
    const auto& l=m_layers[layer];
    return !l.states.empty()&&l.states.back().target>0.f?l.states.back().playback:0;
}

int Animator::current_clip(int layer) const {
    if (layer < 0 || layer >= (int)m_layers.size() || m_layers[layer].states.empty()) return -1;
    return m_layers[layer].states.back().clip;
}

float Animator::clip_time(int layer) const {
    if (layer < 0 || layer >= (int)m_layers.size() || m_layers[layer].states.empty()) return 0;
    return m_layers[layer].states.back().time;
}

float Animator::normalized_time(int layer) const {
    if (layer < 0 || layer >= (int)m_layers.size() || m_layers[layer].states.empty()) return 0;
    const State& s = m_layers[layer].states.back();
    float d = (*m_clips)[s.clip].duration;
    return d > 0 ? saturate(s.time / d) : 0.0f;
}

bool Animator::finished(int layer) const {
    if (layer < 0 || layer >= (int)m_layers.size() || m_layers[layer].states.empty()) return false;
    return m_layers[layer].states.back().done;
}

float Animator::layer_weight(int layer) const {
    return layer >= 0 && layer < (int)m_layers.size() ? m_layers[layer].weight : 0.0f;
}

// ---- выборка клипа ----
void Animator::sample_clip(const Clip& c, float t, Pose& pose, std::vector<uint8_t>& touched) const {
    for (const Channel& ch : c.channels) {
        if (ch.bone < 0 || ch.bone >= (int)pose.local.size() || ch.times.empty()) continue;
        int comps = ch.path == k_rotation ? 4 : 3;
        size_t n = ch.times.size();
        size_t i0 = 0, i1 = 0;
        float f = 0;
        if (t <= ch.times.front()) { i0 = i1 = 0; }
        else if (t >= ch.times.back()) { i0 = i1 = n - 1; }
        else {
            size_t hi = (size_t)(std::upper_bound(ch.times.begin(), ch.times.end(), t) - ch.times.begin());
            i0 = hi - 1;
            i1 = hi;
            float span = ch.times[i1] - ch.times[i0];
            f = span > 1e-8f ? (t - ch.times[i0]) / span : 0.0f;
        }
        float v[4] = {0, 0, 0, 1};
        if (ch.interp == Channel::Cubic) {
            // значения: [in, value, out] на ключ
            auto val = [&](size_t k, int part, int j) { return ch.values[(k * 3 + part) * comps + j]; };
            float dt = ch.times[i1] - ch.times[i0];
            float t2 = f * f, t3 = t2 * f;
            for (int j = 0; j < comps; ++j) {
                if (i0 == i1) { v[j] = val(i0, 1, j); continue; }
                v[j] = (2 * t3 - 3 * t2 + 1) * val(i0, 1, j) + (t3 - 2 * t2 + f) * dt * val(i0, 2, j) +
                       (-2 * t3 + 3 * t2) * val(i1, 1, j) + (t3 - t2) * dt * val(i1, 0, j);
            }
        } else {
            size_t a = i0, b = ch.interp == Channel::Step ? i0 : i1;
            for (int j = 0; j < comps; ++j) v[j] = ch.values[a * comps + j];
            if (b != a) {
                if (ch.path == k_rotation) {
                    Quat qa{ch.values[a * 4], ch.values[a * 4 + 1], ch.values[a * 4 + 2], ch.values[a * 4 + 3]};
                    Quat qb{ch.values[b * 4], ch.values[b * 4 + 1], ch.values[b * 4 + 2], ch.values[b * 4 + 3]};
                    Quat q = slerp(qa, qb, f);
                    v[0] = q.x; v[1] = q.y; v[2] = q.z; v[3] = q.w;
                } else {
                    for (int j = 0; j < comps; ++j) v[j] = lerp(ch.values[a * comps + j], ch.values[b * comps + j], f);
                }
            }
        }
        Transform& value_t = pose.local[ch.bone];
        if (ch.path == k_translation) value_t.t = {v[0], v[1], v[2]};
        else if (ch.path == k_scale) value_t.s = {v[0], v[1], v[2]};
        else value_t.r = Quat{v[0], v[1], v[2], v[3]}.normalized();
        touched[ch.bone] |= ch.path;
    }
}

// ---- выборка слоя: смешивает состояния слоя по компонентам, учитывая, какие кости клип вообще анимирует ----
void Animator::eval_layer(const Layer& layer_value, Eval& out, std::vector<float>& cov, float& layer_coverage) const {
    int n = (int)m_sk->bones.size();
    float value_w = 0;
    for (const auto& s : layer_value.states) value_w += std::max(0.0f, s.weight);
    layer_coverage = std::min(1.0f, value_w);
    out.pose.reset_to(*m_sk);
    out.touched.assign(n, 0);
    cov.assign((size_t)n * 3, 0.0f);
    if (value_w <= 1e-6f) { layer_coverage = 0; return; }

    std::vector<float> acc((size_t)n * 3, 0.0f);   // накопленный вес по (кость, компонента)
    Pose tmp;
    std::vector<uint8_t> tmp_touched;
    for (const auto& s : layer_value.states) {
        if (s.weight <= 1e-6f) continue;
        tmp.reset_to(*m_sk);
        tmp_touched.assign(n, 0);
        sample_clip((*m_clips)[s.clip], s.time, tmp, tmp_touched);
        for (int b = 0; b < n; ++b) {
            for (int c = 0; c < 3; ++c) {
                uint8_t bit = (uint8_t)(1u << c);
                if (!(tmp_touched[b] & bit)) continue;
                float& a = acc[(size_t)b * 3 + c];
                float k = a <= 0.0f ? 1.0f : s.weight / (a + s.weight);
                Transform& o = out.pose.local[b];
                const Transform& t = tmp.local[b];
                if (bit == k_translation) o.t = lerp(o.t, t.t, k);
                else if (bit == k_rotation) o.r = slerp(o.r, t.r, k);
                else o.s = lerp(o.s, t.s, k);
                a += s.weight;
                out.touched[b] |= bit;
            }
        }
    }
    for (size_t i = 0; i < acc.size(); ++i) cov[i] = saturate(acc[i] / value_w);
}

bool Animator::set_clip_markers(std::string_view clip,std::vector<Clip_Marker> markers){
    if(!m_clips||markers.size()>max_events_per_update)return false;
    for(std::size_t i=0;i<m_clips->size();++i){
        const auto& c=(*m_clips)[i];
        if(c.name!=clip)continue;
        if(!markers.empty()&&(!std::isfinite(c.duration)||c.duration<=0.f))return false;
        for(const auto& m:markers)
            if(!std::isfinite(m.time)||m.time<0.f||m.time>c.duration||m.label.empty()||m.label.size()>128)return false;
        std::stable_sort(markers.begin(),markers.end(),[](const auto& a,const auto& b){return a.time<b.time;});
        for(std::size_t a=0;a<markers.size();++a)
            for(std::size_t b=a+1;b<markers.size()&&markers[b].time==markers[a].time;++b)
                if(markers[a].label==markers[b].label)return false;
        m_marker_tracks[i]=std::move(markers);
        return true;
    }
    return false;
}

void Animator::collect_markers(int layer,State& s,float duration,float raw_end){
    const bool pending=s.marker_start_pending;
    s.marker_start_pending=false;
    if(m_marker_tracks.empty() || m_marker_tracks[s.clip].empty() || s.target<=0 ||
       !(s.speed>0) || !std::isfinite(s.speed) || !(duration>0) ||
       !std::isfinite(raw_end)||!std::isfinite(s.time)||raw_end<=s.time ||
       s.time<0.f||s.time>duration||(!s.loop&&s.done))return;
    const auto& track=m_marker_tracks[s.clip];
    std::size_t emitted=0;
    auto submit=[&](const Clip_Marker& m,double when){
        if(emitted==max_events_per_update){m_event_overflow=true;return false;}
        ++emitted;
        const float offset=float((when-s.time)/s.speed);
        Animation_Event ev{layer,s.clip,s.playback,m.time,offset,m.label};
        if(m_events.size()<max_events_per_update)m_events.push_back(std::move(ev));
        else{
            m_event_overflow=true;
            auto late=std::max_element(m_events.begin(),m_events.end(),[](const auto& a,const auto& b){return a.update_offset<b.update_offset;});
            if(offset<late->update_offset)*late=std::move(ev);
            else return false;
        }
        return true;
    };
    // Часы событий совпадают с часами позы, включая округление времени до float.
    // В пределах цикла пересечения считаются на интервале (старое время, новое время].
    // Нулевая метка срабатывает при первом движении вперёд; нулевая после повтора
    // относится уже к новому циклу, даже если совпала со временем конца предыдущего.
    const double end=s.loop?raw_end:std::min(raw_end,duration);
    double start=0;
    do{
        for(const auto& m:track){
            const double when=start+m.time;
            if(when>end)break;
            if(when<s.time || (when==s.time&&!(pending&&s.time==0.f&&m.time==0.f)))continue;
            if(!submit(m,when))return;
        }
        start+=duration;
    }while(s.loop&&start<=end);
}

namespace {
int64_t saturating_iteration(double n){
    constexpr auto lo=std::numeric_limits<int64_t>::min();
    constexpr auto hi=std::numeric_limits<int64_t>::max();
    return n<=double(lo)?lo:n>=double(hi)?hi:int64_t(n);
}
}

bool Animator::set_clip_windows(std::string_view clip,std::vector<Clip_Window> windows){
    if(!m_clips||windows.size()>max_window_spans_per_update)return false;
    for(std::size_t i=0;i<m_clips->size();++i){
        const auto& c=(*m_clips)[i];
        if(c.name!=clip)continue;
        if(!windows.empty()&&(!std::isfinite(c.duration)||c.duration<=0.f))return false;
        for(const auto& w:windows)
            if(!std::isfinite(w.begin)||!std::isfinite(w.end)||w.begin<0.f||w.end<=w.begin||
               w.end>c.duration||w.label.empty()||w.label.size()>128)return false;
        std::stable_sort(windows.begin(),windows.end(),[](const auto& a,const auto& b){return a.begin<b.begin;});
        for(std::size_t a=0;a<windows.size();++a)
            for(std::size_t b=a+1;b<windows.size()&&windows[a].begin==windows[b].begin;++b)
                if(windows[a].end==windows[b].end&&windows[a].label==windows[b].label)return false;
        m_window_tracks[i]={std::move(windows),++m_window_revision};
        return true;
    }
    return false;
}

void Animator::collect_windows(int layer,const State& s,float duration,float raw_end,float dt){
    if(m_window_tracks.empty()||!(s.speed>0.f)||!std::isfinite(s.speed)||!(duration>0.f)||
       !std::isfinite(duration)||!std::isfinite(raw_end)||!std::isfinite(s.time)||raw_end<=s.time||
       s.time<0.f||s.time>duration||(!s.loop&&s.done))return;
    const auto& track=m_window_tracks[s.clip];
    if(track.windows.empty())return;
    const double end=s.loop?raw_end:std::min(raw_end,duration);
    std::size_t emitted=0;
    unsigned cycle=0;
    double start=0;
    do{
        for(std::size_t j=0;j<track.windows.size();++j){
            const auto& w=track.windows[j];
            if(start+w.begin>=end)break;
            const double left=std::max(double(s.time),start+w.begin);
            const double right=std::min(end,start+w.end);
            if(!(left<right))continue; // Полуоткрытый интервал: касание границы не образует отрезок времени.
            float begin_offset=clampf(float((left-s.time)/s.speed),0.f,dt);
            if(emitted++==max_window_spans_per_update){m_window_overflow=true;return;}
            Animation_Window_Span ev{layer,s.clip,s.playback,track.revision,saturating_iteration(double(s.iteration)+cycle),
                        j,float(left-start),float(right-start),begin_offset,clampf(float((right-s.time)/s.speed),0.f,dt),w.label};
            if(m_window_spans.size()<max_window_spans_per_update)m_window_spans.push_back(std::move(ev));
            else{
                m_window_overflow=true;
                auto late=std::max_element(m_window_spans.begin(),m_window_spans.end(),[](const auto& a,const auto& b){return a.update_begin<b.update_begin;});
                if(begin_offset<late->update_begin)*late=std::move(ev);
                else return;
            }
        }
        start+=duration;
        ++cycle;
    }while(s.loop&&start<end);
}

void Animator::update(float dt) {
    m_events.clear();
    m_event_overflow = false;
    m_window_spans.clear();
    m_window_overflow = false;

    // Сначала продвигаем часы слоя: события относятся к интервалу, а не к итоговой позе.
    advance_layers(dt);
    sort_frame_events();
    blend_layers();
    apply_bone_overrides();
}

void Animator::advance_layers(float dt) {
    for (size_t layer_index = 0; layer_index < m_layers.size(); ++layer_index) {
        Layer& layer = m_layers[layer_index];
        if (layer.weight < layer.weight_target) layer.weight = std::min(layer.weight_target, layer.weight + layer.weight_rate * dt);
        else if (layer.weight > layer.weight_target) layer.weight = std::max(layer.weight_target, layer.weight - layer.weight_rate * dt);

        int next_clip = -1;
        float next_fade = 0.2f;
        for (auto& playback : layer.states) {
            if (playback.weight < playback.target) playback.weight = std::min(playback.target, playback.weight + playback.rate * dt);
            else if (playback.weight > playback.target) playback.weight = std::max(playback.target, playback.weight - playback.rate * dt);
            float duration = (*m_clips)[playback.clip].duration;
            const float unwrapped_time=playback.time+dt*playback.speed;
            if(dt>0.f && &playback==&layer.states.back() && playback.target>0.f &&
               (layer.weight>0.f||layer.weight_target>0.f)){
                collect_markers((int)layer_index,playback,duration,unwrapped_time);
                collect_windows((int)layer_index,playback,duration,unwrapped_time,dt);
            }
            else if(layer.weight<=0.f&&layer.weight_target<=0.f&&dt>0.f)
                playback.marker_start_pending=false;
            playback.time=unwrapped_time;
            if (duration > 0) {
                if (playback.loop) {
                    if(std::isfinite(playback.time)&&(playback.time<0.f||playback.time>=duration))
                        playback.iteration=saturating_iteration(double(playback.iteration)+std::floor(double(playback.time)/duration));
                    playback.time = std::fmod(playback.time, duration);
                    if (playback.time < 0) playback.time += duration;
                } else {
                    if (playback.time >= duration) {
                        playback.time = duration;
                        if (!playback.done) {
                            playback.done = true;
                            if (playback.next_clip >= 0 && playback.target >= 1.0f) { next_clip = playback.next_clip; next_fade = playback.next_fade; }
                        }
                    } else if (playback.time < 0) playback.time = 0;
                }
            }
        }
        layer.states.erase(std::remove_if(layer.states.begin(), layer.states.end(),
                                      [](const State& playback) { return playback.target <= 0.0f && playback.weight <= 0.0f; }),
                       layer.states.end());
        if (next_clip >= 0) {
            Play_Params params;
            params.fade = next_fade;
            play((int)layer_index, next_clip, params);
        }
    }
}

void Animator::sort_frame_events() {
    std::stable_sort(m_events.begin(),m_events.end(),[](const auto& a,const auto& b){
        return a.update_offset<b.update_offset;
    });
    std::stable_sort(m_window_spans.begin(),m_window_spans.end(),[](const auto& a,const auto& b){
        return a.update_begin<b.update_begin;
    });
}

void Animator::blend_layers() {
    const int bone_count = (int)m_sk->bones.size();
    // Слои, не анимирующие компонент, не затирают его значением из исходной позы.
    m_pose.reset_to(*m_sk);
    Eval sample;
    std::vector<float> component_coverage;
    for (const Layer& layer : m_layers) {
        if (layer.weight <= 0.0f || layer.states.empty()) continue;
        float layer_coverage = 0;
        eval_layer(layer, sample, component_coverage, layer_coverage);
        if (layer_coverage <= 0.0f) continue;
        for (int bone_index = 0; bone_index < bone_count; ++bone_index) {
            float masked_weight = layer.mask[bone_index] * layer.weight * layer_coverage;
            if (masked_weight <= 0.0f || !sample.touched[bone_index]) continue;
            Transform& output = m_pose.local[bone_index];
            const Transform& bind = m_sk->bones[bone_index].bind;
            const Transform& animated = sample.pose.local[bone_index];
            if (sample.touched[bone_index] & k_translation) {
                float blend_weight = masked_weight * component_coverage[(size_t)bone_index * 3 + 0];
                if (layer.mode == Layer_Mode::Override) output.t = lerp(output.t, animated.t, blend_weight);
                else output.t += (animated.t - bind.t) * blend_weight;
            }
            if (sample.touched[bone_index] & k_rotation) {
                float blend_weight = masked_weight * component_coverage[(size_t)bone_index * 3 + 1];
                if (layer.mode == Layer_Mode::Override) output.r = slerp(output.r, animated.r, blend_weight);
                else {
                    Quat delta = bind.r.conjugate() * animated.r;
                    output.r = (output.r * slerp(Quat{}, delta, blend_weight)).normalized();
                }
            }
            if (sample.touched[bone_index] & k_scale) {
                float blend_weight = masked_weight * component_coverage[(size_t)bone_index * 3 + 2];
                if (layer.mode == Layer_Mode::Override) output.s = lerp(output.s, animated.s, blend_weight);
                else output.s += (animated.s - bind.s) * blend_weight;
            }
        }
    }
}

void Animator::apply_bone_overrides() {
    const int bone_count = (int)m_sk->bones.size();
    // Принудительные позы накладываются последними, поверх результата всех слоёв.
    for (int bone_index = 0; bone_index < bone_count; ++bone_index) {
        const Override& override_value = m_overrides[bone_index];
        if (override_value.weight <= 0.0f || !override_value.comps) continue;
        Transform& output = m_pose.local[bone_index];
        if (override_value.comps & k_translation) output.t = lerp(output.t, override_value.value.t, override_value.weight);
        if (override_value.comps & k_rotation) output.r = slerp(output.r, override_value.value.r, override_value.weight);
        if (override_value.comps & k_scale) output.s = lerp(output.s, override_value.value.s, override_value.weight);
    }
}

// =====================================================================================
// 4. Мировые матрицы и IK
// =====================================================================================
void compute_world(const Skeleton& sk, const Pose& pose, std::vector<Mat4>& world) {
    world.resize(sk.bones.size());
    for (int b : sk.order) {
        Mat4 l = pose.local[b].to_mat4();
        int p = sk.bones[b].parent;
        world[b] = p >= 0 ? world[p] * l : l;
    }
}

void update_world_from(const Skeleton& sk, const Pose& pose, std::vector<Mat4>& world, int bone) {
    std::vector<char> dirty(sk.bones.size(), 0);
    for (int b : sk.order) {
        int p = sk.bones[b].parent;
        if (b == bone || (p >= 0 && dirty[p])) {
            dirty[b] = 1;
            Mat4 l = pose.local[b].to_mat4();
            world[b] = p >= 0 ? world[p] * l : l;
        }
    }
}

namespace {

// Задать мировой поворот кости (локальный пересчитывается), обновить поддерево.
using Limits = const std::vector<Bone_Limits>*;

void set_world_rot(const Skeleton& sk, Pose& pose, std::vector<Mat4>& world, int b, const Quat& new_world, Limits lim) {
    int p = sk.bones[b].parent;
    Quat pr = p >= 0 ? world[p].rotation() : Quat{};
    pose.local[b].r = (pr.conjugate() * new_world).normalized();
    if (lim && b < (int)lim->size() && (*lim)[b].enabled) clamp_bone_limits((*lim)[b], sk.bones[b].bind, pose.local[b]);
    update_world_from(sk, pose, world, b);
}

Vec3 effector_world(const std::vector<Mat4>& world, const IK_Chain& ch) {
    return world[ch.bones.back()].transform_point(ch.effector);
}

void solve_one_bone(const Skeleton& sk, Pose& pose, std::vector<Mat4>& world, const IK_Chain& ch, Vec3 target, Limits lim) {
    int b = ch.bones[0];
    Vec3 origin = world[b].translation();
    Vec3 to = target - origin;
    float value_d = length(to);
    if (value_d < 1e-6f) return;
    Transform& layer_value = pose.local[b];
    Vec3 e = ch.effector;
    // Растяжение вдоль локальной оси Y: подгоняем длину кости под расстояние до цели.
    if ((ch.stretch_max > ch.stretch_min + 1e-6f || ch.stretch_min != 1.0f) && std::fabs(e.y) > 1e-4f) {
        float exz2 = e.x * e.x * layer_value.s.x * layer_value.s.x + e.z * e.z * layer_value.s.z * layer_value.s.z;
        float want = value_d * value_d > exz2 ? std::sqrt(value_d * value_d - exz2) / std::fabs(e.y) : ch.stretch_min;
        layer_value.s.y = clampf(want, ch.stretch_min, ch.stretch_max);
        world[b] = (sk.bones[b].parent >= 0 ? world[sk.bones[b].parent] : Mat4{}) * layer_value.to_mat4();
    }
    Vec3 es{e.x * layer_value.s.x, e.y * layer_value.s.y, e.z * layer_value.s.z};
    Quat rotation_world = world[b].rotation();
    Quat q = Quat::from_to(rotation_world.rotate(es), to / value_d);
    set_world_rot(sk, pose, world, b, q * rotation_world, lim);
}

void solve_two_bone(const Skeleton& sk, Pose& pose, std::vector<Mat4>& world, const IK_Chain& ch, Vec3 target, Limits lim) {
    int value_a = ch.bones[0], value_b = ch.bones[1];
    // Две итерации: если сустав упёрся в предел, вторая подстраивает бедро/плечо под то, что осталось от колена.
    Vec3 shift{};   // смещение эффектора вдоль оси шарнира (кисть/стопа лежит не точно на линии кости)
    for (int pass = 0; pass < 3; ++pass) {
        Vec3 tg = target - shift;
        Vec3 proximal_position = world[value_a].translation(), middle_position = world[value_b].translation(), effector_position = effector_world(world, ch);
        float l1 = length(middle_position - proximal_position), l2 = length(effector_position - middle_position);
        if (l1 < 1e-6f || l2 < 1e-6f) return;
        Vec3 to_t = tg - proximal_position;
        float dist = length(to_t);
        Vec3 dir = dist > 1e-6f ? to_t / dist : normalize(effector_position - proximal_position, {0, -1, 0});
        float d = clampf(dist, std::fabs(l1 - l2) + 1e-4f, l1 + l2 - 1e-4f);
        Vec3 clamped_target = proximal_position + dir * d;
        float a = (l1 * l1 - l2 * l2 + d * d) / (2.0f * d);
        float h = std::sqrt(std::max(0.0f, l1 * l1 - a * a));
        Vec3 perp = ch.pole - dir * dot(ch.pole, dir);
        if (length_sq(perp) < 1e-8f) perp = cross(dir, {0, 1, 0});
        if (length_sq(perp) < 1e-8f) perp = cross(dir, {1, 0, 0});
        perp = normalize(perp);
        Vec3 value_m = proximal_position + dir * a + perp * h;
        Quat q_a = Quat::from_to(middle_position - proximal_position, value_m - proximal_position) * world[value_a].rotation();
        if (lim && (*lim)[value_b].enabled) {
            // Колено — шарнир: его ось X жёстко связана с бедром. Скручиваем бедро вдоль кости так,
            // чтобы ось шарнира встала перпендикулярно плоскости «бедро–колено–цель».
            Vec3 u = normalize(value_m - proximal_position);
            Vec3 n = cross(value_m - proximal_position, clamped_target - proximal_position);
            if (length_sq(n) > 1e-8f) {
                n = normalize(n);
                const Bone_Limits& jl = (*lim)[value_b];
                Vec3 axis = jl.constraint == Joint_Constraint::Euler_XYZ ? Vec3{1,0,0} : normalize(jl.joint_axis,{1,0,0});
                Vec3 ax = q_a.rotate(sk.bones[value_b].bind.r.rotate(axis));
                // сторона сгиба задана пределами: положительный X (колено) или отрицательный (локоть)
                if ((jl.constraint == Joint_Constraint::Euler_XYZ ? jl.min_deg.x + jl.max_deg.x : jl.twist_min_deg + jl.twist_max_deg) < 0.0f) n = n * -1.0f;
                Vec3 a1 = ax - u * dot(ax, u), a2 = n - u * dot(n, u);
                if (length_sq(a1) > 1e-8f && length_sq(a2) > 1e-8f) {
                    float ang = std::atan2(dot(cross(a1, a2), u), dot(a1, a2));
                    // почти прямая конечность: плоскость сгиба не определена, скрутку плавно отключаем
                    float w = saturate((h / l1) / 0.15f);
                    q_a = Quat::from_axis_angle(u, ang * w) * q_a;
                }
            }
        }
        set_world_rot(sk, pose, world, value_a, q_a, lim);
        Vec3 updated_middle_position = world[value_b].translation(), updated_effector_position = effector_world(world, ch);
        set_world_rot(sk, pose, world, value_b, Quat::from_to(updated_effector_position - updated_middle_position, clamped_target - updated_middle_position) * world[value_b].rotation(), lim);
        if (lim && (*lim)[value_b].enabled) {
            const auto& jl = (*lim)[value_b];
            Vec3 axis = jl.constraint == Joint_Constraint::Euler_XYZ ? Vec3{1,0,0} : normalize(jl.joint_axis,{1,0,0});
            Vec3 axw = world[value_a].rotation().rotate(sk.bones[value_b].bind.r.rotate(axis));
            shift = axw * dot(effector_world(world, ch) - world[value_b].translation(), axw);
        }
    }
}

void solve_ccd(const Skeleton& sk, Pose& pose, std::vector<Mat4>& world, const IK_Chain& ch, Vec3 target, Limits lim) {
    for (int it = 0; it < ch.ccd_iterations; ++it) {
        if (distance(effector_world(world, ch), target) < 1e-3f) break;
        for (int j = (int)ch.bones.size() - 1; j >= 0; --j) {
            int b = ch.bones[j];
            Vec3 value_p = world[b].translation();
            Vec3 value_e = effector_world(world, ch);
            if (length_sq(value_e - value_p) < 1e-10f || length_sq(target - value_p) < 1e-10f) continue;
            set_world_rot(sk, pose, world, b, Quat::from_to(value_e - value_p, target - value_p) * world[b].rotation(), lim);
        }
    }
}

}   // namespace

Vec3 solve_ik(const Skeleton& sk, Pose& pose, std::vector<Mat4>& world, const IK_Chain& chain, Vec3 target_model,
             float weight, const std::vector<Bone_Limits>* limits, const Quat* target_rotation_model) {
    if (chain.bones.empty() || weight <= 0.0f) return chain.bones.empty() ? Vec3{} : effector_world(world, chain);
    std::vector<Transform> orig(chain.bones.size());
    for (size_t i = 0; i < chain.bones.size(); ++i) orig[i] = pose.local[chain.bones[i]];

    if (chain.bones.size() == 1) solve_one_bone(sk, pose, world, chain, target_model, limits);
    else if (chain.bones.size() == 2) solve_two_bone(sk, pose, world, chain, target_model, limits);
    else if (chain.bones.size() == 3 &&
             (sk.bones[chain.bones.back()].name.ends_with("_Foot") || sk.bones[chain.bones.back()].name.ends_with("_Hand"))) {
        // Сохраняем заданный клипом поворот последнего сустава; аналитический расчёт
        // двух звеньев использует точку контакта, перенесённую в среднюю кость.
        IK_Chain proximal = chain;
        proximal.bones.pop_back();
        int distal = chain.bones.back();
        if (!target_rotation_model) {
            proximal.effector = pose.local[distal].to_mat4().transform_point(chain.effector);
            solve_two_bone(sk, pose, world, proximal, target_model, limits);
        } else {
            // Целимся в последний сустав, а не в конец кости. После применения ограничений
            // пересчитываем смещение, чтобы позиция оставалась главной целью.
            proximal.effector = pose.local[distal].t;
            Vec3 offset = target_rotation_model->rotate(chain.effector);
            for (int pass=0; pass<4; ++pass) {
                solve_two_bone(sk,pose,world,proximal,target_model-offset,limits);
                set_world_rot(sk,pose,world,distal,*target_rotation_model,limits);
                offset = effector_world(world,chain)-world[distal].translation();
            }
        }
    } else solve_ccd(sk, pose, world, chain, target_model, limits);

    if (weight < 0.9999f) {
        for (size_t i = 0; i < chain.bones.size(); ++i) {
            int b = chain.bones[i];
            pose.local[b] = blend(orig[i], pose.local[b], saturate(weight));
            if (limits) clamp_bone_limits((*limits)[b], sk.bones[b].bind, pose.local[b]);
        }
        update_world_from(sk, pose, world, chain.bones[0]);
    }
    return effector_world(world, chain);
}

// =====================================================================================
// Построение профиля рига
// =====================================================================================
namespace {

std::string lower_str(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
bool has(const std::string& s, const char* sub) { return s.find(sub) != std::string::npos; }

bool is_decor(const std::string& l) {   // пропсы, ткань и т.п. — не конечности
    return l.rfind("prop", 0) == 0 || has(l, "prop_") || has(l, "cloth") || has(l, "cape") || has(l, "scarf") ||
           has(l, "veil") || has(l, "eyes");
}

}   // namespace

Rig_Profile Rig_Profile::auto_detect(const Skeleton& sk) {
    Rig_Profile prof;
    int leg_idx = 0, arm_idx = 0;
    for (int i = 0; i < sk.size(); ++i) {
        std::string l = lower_str(sk.bones[i].name);
        if (is_decor(l)) continue;
        int par = sk.bones[i].parent;
        std::string pl = par >= 0 ? lower_str(sk.bones[par].name) : "";
        bool left = has(l, "left") || l.find("_l") == l.size() - 2 || l.rfind("l_", 0) == 0;
        bool right = has(l, "right") || (l.size() > 2 && l.find("_r") == l.size() - 2) || l.rfind("r_", 0) == 0;

        bool leg = (has(l, "leg") || has(l, "thigh")) && !has(pl, "leg") && !has(pl, "thigh");
        bool arm = has(l, "arm") && !has(l, "forearm") && !has(l, "lowerarm") && !has(pl, "arm");
        if (!leg && !arm) continue;

        // Идём вниз по цепочке: единственный ребёнок с подходящим именем.
        int tip = i;
        while (true) {
            int next = -1;
            for (int c : sk.children[tip]) {
                std::string cl = lower_str(sk.bones[c].name);
                if (is_decor(cl)) continue;
                bool match = leg ? (has(cl, "leg") || has(cl, "shin") || has(cl, "calf") || has(cl, "foot"))
                                 : (has(cl, "forearm") || has(cl, "lowerarm") || has(cl, "hand"));
                if (match) { next = c; break; }
            }
            if (next < 0) break;
            tip = next;
        }
        Limb lm;
        lm.name = sk.bones[i].name;
        lm.root = sk.bones[i].name;
        lm.tip = sk.bones[tip].name;
        lm.group = left ? 0 : (right ? 1 : (leg ? leg_idx : arm_idx) & 1);
        if (leg) {
            lm.pole = {0, 0, 1};
            lm.stretch_min = 0.6f;
            lm.stretch_max = 1.25f;
            prof.legs.push_back(lm);
            ++leg_idx;
        } else {
            lm.pole = {0, 0, -1};
            lm.stretch_min = 0.75f;
            lm.stretch_max = 1.2f;
            prof.arms.push_back(lm);
            ++arm_idx;
        }
    }
    if (!prof.legs.empty()) {
        int r = sk.find(prof.legs[0].root);
        if (r >= 0 && sk.bones[r].parent >= 0) prof.body_bone = sk.bones[sk.bones[r].parent].name;
    }

    // Условия по умолчанию. «Наружу» для левой стороны — отрицательный Z, для правой — положительный.
    auto out_sign = [](const std::string& n) {
        std::string l = lower_str(n);
        return has(l, "left") ? -1.0f : (has(l, "right") ? 1.0f : 0.0f);
    };
    auto z_range = [](float sgn, float out, float in) {   // -> {minZ, maxZ}
        if (sgn < 0) return std::pair<float, float>{-out, in};
        if (sgn > 0) return std::pair<float, float>{-in, out};
        return std::pair<float, float>{-out, out};
    };
    for (const auto& lg : prof.legs) {
        auto [z0, z1] = z_range(out_sign(lg.name), 45.0f, 30.0f);
        prof.limits.emplace_back(lg.root, Bone_Limits::ball({-110, -35, z0}, {60, 35, z1}));
        for (int b = sk.find(lg.tip); b >= 0 && b != sk.find(lg.root); b = sk.bones[b].parent) {
            const auto name = lower_str(sk.bones[b].name);
            prof.limits.emplace_back(sk.bones[b].name, has(name,"foot") ? Bone_Limits::ball({-45,-20,-25},{55,20,25}) : Bone_Limits::hinge(0.0f,150.0f));
        }   // колено гнётся только назад
    }
    for (const auto& ar : prof.arms) {
        auto [z0, z1] = z_range(out_sign(ar.name), 100.0f, 80.0f);
        prof.limits.emplace_back(ar.root, Bone_Limits::ball({-180, -80, z0}, {80, 80, z1}));
        for (int b = sk.find(ar.tip); b >= 0 && b != sk.find(ar.root); b = sk.bones[b].parent) {
            const auto name = lower_str(sk.bones[b].name);
            prof.limits.emplace_back(sk.bones[b].name, has(name,"hand") ? Bone_Limits::ball({-70,-45,-30},{70,45,30}) : Bone_Limits::hinge(-150.0f,5.0f,4.0f));
        }   // локоть гнётся только вперёд
    }
    for (auto& [name,l] : prof.limits) if (name.ends_with("_Foot") || name.ends_with("_Hand")) l.min_offset=l.max_offset={0,0,0};
    // Корпус по умолчанию не ограничен (скручивание в клипах достигает ~90°, там углы Эйлера вырождаются);
    // при необходимости: «Torso cone 100» в файле условий. Голова — диапазоны.
    if (sk.find("Head") >= 0) prof.limits.emplace_back("Head", Bone_Limits::ball({-60, -80, -35}, {60, 80, 35}));
    if (sk.find("Chest") >= 0) {
        auto fixed = [&](const char* name, Bone_Limits l) {
            l.min_offset = l.max_offset = {0,0,0};
            if (sk.find(name)>=0) prof.limits.emplace_back(name,l);
        };
        // Пределы заданы относительно исходной позы и намеренно взяты с запасом.
        fixed("Spine", Bone_Limits::ball({-25,-25,-20},{25,25,20},35));
        fixed("Chest", Bone_Limits::ball({-25,-35,-20},{25,35,20},40));
        fixed("Neck", Bone_Limits::ball({-25,-35,-20},{30,35,20},45));
        fixed("Left_Clavicle", Bone_Limits::ball({-15,-25,-25},{20,25,20},35));
        fixed("Right_Clavicle", Bone_Limits::ball({-15,-25,-20},{20,25,25},35));
        prof.limits.emplace_back("Pelvis", Bone_Limits::ball({-35,-45,-25},{35,45,25},55));
        fixed("Torso", Bone_Limits::ball({-180,-180,-180},{180,180,180}));
        for (auto& [name,l] : prof.limits) {
            l.lock_scale=true;
            // Таз должен сохранять возможность смещения для переноса веса и компенсации движения корня.
            if (name!="Pelvis") l.min_offset=l.max_offset={0,0,0};
        }
    }
    return prof;
}

// =====================================================================================
// 6. Состояние и обновление персонажа
// =====================================================================================
bool Character::add_variant(const std::string& name, const std::string& glb_path, std::string* error) {
    Model m;
    if (!load_glb(glb_path, m, error)) return false;
    return add_variant(name, std::move(m), error);
}

bool Character::add_variant(const std::string& name, Model&& model, std::string* error) {
    auto fail = [&](const std::string& m) {
        if (error) *error = m;
        return false;
    };
    if (!model.skinned) return fail("модель '" + name + "' без скелета (статичный проп) — вариантом быть не может");
    Variant v;
    v.name = name;
    if (m_variants.empty()) {
        m_skeleton = model.skeleton;
        m_clips = model.clips;
        v.joint_to_bone.resize(model.skeleton.bones.size());
        for (size_t i = 0; i < v.joint_to_bone.size(); ++i) v.joint_to_bone[i] = (int)i;
        m_animator.init(&m_skeleton, &m_clips);
        m_animator.add_layer("base", Bone_Mask::all(m_skeleton));
        m_limits.assign(m_skeleton.bones.size(), Bone_Limits{});
        m_final_pose.reset_to(m_skeleton);
        compute_world(m_skeleton, m_final_pose, m_model_matrices);
    } else {
        v.joint_to_bone.resize(model.skeleton.bones.size());
        for (size_t i = 0; i < model.skeleton.bones.size(); ++i) {
            int b = m_skeleton.find(model.skeleton.bones[i].name);
            if (b < 0) return fail("вариант '" + name + "': в основном скелете нет кости '" + model.skeleton.bones[i].name + "'");
            v.joint_to_bone[i] = b;
        }
        for (const Clip& c : model.clips)
            if (find_clip(c.name) < 0) m_warnings.push_back("вариант '" + name + "': клип '" + c.name + "' есть только здесь и не используется");
    }
    for (auto& w : model.warnings) m_warnings.push_back(name + ": " + w);
    v.model = std::move(model);
    m_variants.push_back(std::move(v));
    return true;
}

int Character::find_variant(std::string_view name) const {
    for (size_t i = 0; i < m_variants.size(); ++i)
        if (m_variants[i].name == name) return (int)i;
    return -1;
}

void Character::set_variant(int i) {
    if (i >= 0 && i < (int)m_variants.size()) m_variant = i;
}

int Character::find_clip(std::string_view name) const {
    for (size_t i = 0; i < m_clips.size(); ++i)
        if (m_clips[i].name == name) return (int)i;
    return -1;
}

void Character::estimate_effector(IK_Chain& ch, std::string* warn) const {
    const Model& m = m_variants[0].model;
    int joint = ch.bones.back();
    Vec3 axis = normalize(ch.effector_axis, {0, -1, 0});
    const Mat4& ibm = m.inverse_bind[joint];
    float max_proj = -1e30f, min_proj = 1e30f;
    std::vector<std::pair<Vec3, float>> pts;
    for (const Primitive& p : m.primitives)
        for (const Vertex& v : p.vertices) {
            float w = 0;
            for (int k = 0; k < 4; ++k)
                if (v.joints[k] == joint) w += v.weights[k];
            if (w < 0.5f) continue;
            Vec3 pb = ibm.transform_point(v.pos);
            float pr = dot(pb, axis);
            pts.emplace_back(pb, pr);
            max_proj = std::max(max_proj, pr);
            min_proj = std::min(min_proj, pr);
        }
    if (pts.empty()) {
        if (warn) *warn = "для кости '" + m_skeleton.bones[joint].name + "' нет вершин — effector по умолчанию";
        ch.effector = axis * 0.5f;
        return;
    }
    float slab = std::max(0.03f, 0.05f * (max_proj - min_proj));
    Vec3 sum;
    int n = 0;
    for (auto& [p, pr] : pts)
        if (pr >= max_proj - slab) { sum += p; ++n; }
    Vec3 c = sum / (float)n;
    ch.effector = c + axis * (max_proj - dot(c, axis));   // центр слоя в плоскости, но самая крайняя точка по оси
}

void Character::finish_chain(IK_Chain& ch) {
    const Mat4& wt = m_skeleton.bones[ch.bones.back()].bind_world;
    ch.bind_effector_model = wt.transform_point(ch.effector);
    ch.root_bind_model = m_skeleton.bones[ch.bones[0]].bind_world.translation();
    float reach = 0;
    for (size_t i = 0; i + 1 < ch.bones.size(); ++i)
        reach += distance(m_skeleton.bones[ch.bones[i + 1]].bind_world.translation(), m_skeleton.bones[ch.bones[i]].bind_world.translation());
    reach += distance(ch.bind_effector_model, wt.translation());
    if (ch.bones.size() == 3 && (m_skeleton.bones[ch.bones.back()].name.ends_with("_Foot") || m_skeleton.bones[ch.bones.back()].name.ends_with("_Hand"))) {
        Vec3 mid = m_skeleton.bones[ch.bones[1]].bind_world.translation();
        reach = distance(ch.root_bind_model,mid) + distance(mid,ch.bind_effector_model);
    }
    ch.reach = reach;
    ch.foot_height = ch.bind_effector_model.y;
}

bool Character::build_rig(std::string* error) { return build_rig(Rig_Profile::auto_detect(m_skeleton), error); }

bool Character::build_rig(const Rig_Profile& prof, std::string* error) {
    if (m_variants.empty()) {
        if (error) *error = "сначала addVariant";
        return false;
    }
    m_chains.clear();
    m_locomotion.m_legs.clear();
    m_locomotion.m_body_bone = -1;
    m_locomotion.reset();
    m_have_prev_final = false;
    m_limits.assign(m_skeleton.bones.size(), Bone_Limits{});
    for (const auto& [bn, lim] : prof.limits) {
        int b = m_skeleton.find(bn);
        if (b >= 0) m_limits[b] = lim;
    }

    auto make_chain = [&](const Rig_Profile::Limb& l, bool leg) -> int {
        int r = m_skeleton.find(l.root), t = m_skeleton.find(l.tip.empty() ? l.root : l.tip);
        if (r < 0 || t < 0) {
            m_warnings.push_back("риг: кости для '" + l.name + "' не найдены");
            return -1;
        }
        std::vector<int> path;
        for (int b = t; b >= 0; b = m_skeleton.bones[b].parent) {
            path.push_back(b);
            if (b == r) break;
        }
        if (path.back() != r) {
            m_warnings.push_back("риг: '" + l.tip + "' не лежит в поддереве '" + l.root + "'");
            return -1;
        }
        std::reverse(path.begin(), path.end());
        IK_Chain ch;
        ch.name = l.name;
        ch.bones = std::move(path);
        ch.pole = l.pole;
        ch.effector_axis = l.axis;
        ch.stretch_min = l.stretch_min;
        ch.stretch_max = l.stretch_max;
        ch.is_leg = leg;
        std::string w;
        estimate_effector(ch, &w);
        if (!w.empty()) m_warnings.push_back("риг: " + w);
        finish_chain(ch);
        if ((ch.bones.size() == 2 || (ch.bones.size() == 3 && (m_skeleton.bones[ch.bones.back()].name.ends_with("_Foot") || m_skeleton.bones[ch.bones.back()].name.ends_with("_Hand")))) && m_limits[ch.bones[1]].enabled) {
            // В bind-позе сустав слегка согнут: «выпрямить ногу» значит довернуть сустав на этот угол.
            // Условие шарнира расширяем на сторону выпрямления, иначе прямая нога была бы недоступна.
            Vec3 jp = m_skeleton.bones[ch.bones[1]].bind_world.translation();
            Vec3 u = normalize(jp - m_skeleton.bones[ch.bones[0]].bind_world.translation());
            Vec3 v = normalize(ch.bind_effector_model - jp);
            float bend = std::acos(clampf(dot(u, v), -1.0f, 1.0f)) * k_rad2_deg + 1.0f;
            Bone_Limits& jl = m_limits[ch.bones[1]];
            if (jl.constraint != Joint_Constraint::Euler_XYZ) { /* Явные анатомические пределы оставляем без изменений. */ }
            else if (jl.min_deg.x >= -1e-3f) jl.min_deg.x -= bend;        // сгиб «в плюс» (колено): выпрямление — в минус
            else if (jl.max_deg.x <= 10.0f) jl.max_deg.x += bend;     // сгиб «в минус» (локоть): выпрямление — в плюс
        }
        m_chains.push_back(std::move(ch));
        return (int)m_chains.size() - 1;
    };

    for (const auto& l : prof.legs) {
        int ci = make_chain(l, true);
        if (ci < 0) continue;
        const IK_Chain& ch = m_chains[ci];
        Locomotion::Leg leg;
        leg.name = l.name;
        leg.chain = ci;
        float layer_value = std::max(ch.reach, 0.05f);
        leg.params.step_height = 0.30f * layer_value;
        leg.params.trigger_dist = 0.35f * layer_value;
        leg.params.settle_dist = 0.06f * layer_value;
        leg.params.group = l.group;
        leg.home_model = ch.bind_effector_model;
        leg.hip_model = ch.root_bind_model;
        // Длину подошвы берём из вершин с весами этой кости, а не из условного размера ботинка.
        int tip = ch.bones.back();
        if (ch.bones.size()==3 && m_skeleton.bones[tip].name.ends_with("_Foot")) {
            const auto& model = m_variants[0].model;
            const auto& bind = m_skeleton.bones[tip].bind_world;
            leg.sole_bind = bind.rotation();
            float heel=1e30f, toe=-1e30f, left=1e30f, right=-1e30f, bottom=1e30f;
            for (const auto& prim:model.primitives) for (const auto& v:prim.vertices) {
                float w=0; for(int k=0;k<4;++k) if(v.joints[k]==tip) w+=v.weights[k];
                if(w<.5f || v.pos.y>ch.bind_effector_model.y+std::max(.035f,layer_value*.04f)) continue;
                heel=std::min(heel,v.pos.z); toe=std::max(toe,v.pos.z);
                left=std::min(left,v.pos.x); right=std::max(right,v.pos.x); bottom=std::min(bottom,v.pos.y);
            }
            if(toe-heel>1e-4f) {
                auto inv=bind.affine_inverse(); Vec3 p=ch.bind_effector_model;
                p.y=bottom; p.z=heel; leg.heel_local=inv.transform_point(p);
                p.z=toe; leg.toe_local=inv.transform_point(p);
                leg.sole_bind_height=bottom;
                leg.sole_side_local=inv.transform_dir({std::max(0.f,(right-left)*.5f-std::fabs(ch.bind_effector_model.x-(right+left)*.5f)),0,0});
                leg.articulated_foot=true;
            }
        }
        if (ch.bones.size() == 1) {
            leg.len_max = length(ch.effector) * ch.stretch_max;
            leg.len_min = length(ch.effector) * ch.stretch_min;
        } else {
            leg.len_max = ch.reach * 0.999f;
            leg.len_min = 0.2f * ch.reach;
            if (ch.bones.size() == 2 || (ch.bones.size() == 3 && m_skeleton.bones[ch.bones.back()].name.ends_with("_Foot"))) {
                // Минимальное расстояние бедро–стопа задаёт предел сгиба колена (теорема косинусов).
                float l1 = distance(m_skeleton.bones[ch.bones[1]].bind_world.translation(), m_skeleton.bones[ch.bones[0]].bind_world.translation());
                float l2 = distance(ch.bind_effector_model, m_skeleton.bones[ch.bones[1]].bind_world.translation());
                const Bone_Limits& kl = m_limits[ch.bones[1]];
                float flex = kl.enabled ? std::max(std::fabs(kl.min_deg.x), std::fabs(kl.max_deg.x)) : 120.0f;
                flex = clampf(flex, 10.0f, 170.0f);
                float phi = k_pi - flex * k_deg2_rad;
                leg.len_min = std::sqrt(std::max(0.0f, l1 * l1 + l2 * l2 - 2.0f * l1 * l2 * std::cos(phi))) * 1.03f;
            }
        }
        m_locomotion.m_legs.push_back(std::move(leg));
    }
    for (const auto& a : prof.arms) make_chain(a, false);

    if (!prof.body_bone.empty()) m_locomotion.m_body_bone = m_skeleton.find(prof.body_bone);
    if (m_locomotion.m_body_bone < 0 && !m_locomotion.m_legs.empty()) {
        int r = m_chains[m_locomotion.m_legs[0].chain].bones[0];
        m_locomotion.m_body_bone = m_skeleton.bones[r].parent;
    }
    if (!m_locomotion.m_legs.empty() && m_locomotion.m_body_bone < 0) m_warnings.push_back("риг: кость тела не найдена — тело не будет двигаться под ноги");
    build_mass_profile();
    build_actuators();
    build_secondary_motion();
    return true;
}

int Character::find_chain(std::string_view name) const {
    for (size_t i = 0; i < m_chains.size(); ++i)
        if (m_chains[i].name == name) return (int)i;
    return -1;
}

void Character::set_ik(std::string_view chain, Vec3 target_world, float weight, float blend_time) {
    int i = find_chain(chain);
    if (i < 0) return;
    IK_Chain& c = m_chains[i];
    c.target_world = target_world;
    c.weight_target = saturate(weight);
    c.weight_rate = blend_time > 0 ? std::fabs(c.weight_target - c.weight) / blend_time : 1e9f;
}

bool Character::set_ik_orientation(std::string_view chain, Quat rotation_world) {
    int i=find_chain(chain);
    if (i<0 || m_chains[i].is_leg || m_chains[i].bones.size()!=3 ||
        !m_skeleton.bones[m_chains[i].bones.back()].name.ends_with("_Hand") ||
        !std::isfinite(dot(rotation_world,rotation_world)) || dot(rotation_world,rotation_world)<1e-12f) return false;
    m_chains[i].orientation_enabled=true;
    m_chains[i].target_rotation_world=rotation_world.normalized();
    return true;
}
void Character::clear_ik_orientation(std::string_view chain) {
    int i=find_chain(chain); if(i>=0) m_chains[i].orientation_enabled=false;
}

void Character::clear_ik(std::string_view chain, float blend_time) {
    int i = find_chain(chain);
    if (i < 0) return;
    IK_Chain& c = m_chains[i];
    c.weight_target = 0;
    c.weight_rate = blend_time > 0 ? c.weight / blend_time : 1e9f;
}

namespace {
float rndf(uint32_t& st) {
    st = st * 1664525u + 1013904223u;
    return (float)(st >> 8) * (1.0f / 16777216.0f);
}
}   // namespace

int Character::add_wander(const Wander_Driver& d) {
    int b = m_skeleton.find(d.bone);
    if (b < 0) return -1;
    Wander_Driver w = d;
    w.bone_index = b;
    w.weight_target = w.weight;
    w.seed = w.seed * 2654435761u + 12345u + (uint32_t)m_wanders.size() * 7919u;
    m_wanders.push_back(w);
    return (int)m_wanders.size() - 1;
}

void Character::set_wander_weight(int i, float w, float fade_time) {
    if (i < 0 || i >= (int)m_wanders.size()) return;
    Wander_Driver& s = m_wanders[i];
    s.weight_target = saturate(w);
    s.weight_rate = fade_time > 0 ? std::fabs(s.weight_target - s.weight) / fade_time : 1e9f;
}

// ---- ограничения суставов: доступ и текстовые правила ----
Bone_Limits& Character::limits(std::string_view bone) {
    static Bone_Limits dummy;
    int b = m_skeleton.find(bone);
    if (b < 0) { dummy = Bone_Limits{}; return dummy; }
    return m_limits[b];
}

bool Character::has_limits(std::string_view bone) const {
    int b = m_skeleton.find(bone);
    return b >= 0 && m_limits[b].enabled;
}

void Character::set_limits(std::string_view bone, const Bone_Limits& l) {
    int b = m_skeleton.find(bone);
    if (b >= 0) m_limits[b] = l;
}

bool Character::load_limits(std::string_view text, std::string* error) {
    std::istringstream in{std::string(text)};
    std::string line;
    int ln = 0;
    auto fail = [&](const std::string& m) {
        if (error) *error = "limits, строка " + std::to_string(ln) + ": " + m;
        return false;
    };
    while (std::getline(in, line)) {
        ++ln;
        if (size_t h = line.find('#'); h != std::string::npos) line.resize(h);
        std::istringstream ls(line);
        std::vector<std::string> tok;
        for (std::string t; ls >> t;) tok.push_back(t);
        if (tok.empty()) continue;
        int b = m_skeleton.find(tok[0]);
        if (b < 0) continue;   // в другом риге такой кости нет — правило пропускаем
        Bone_Limits layer_value = m_limits[b];
        layer_value.enabled = true;
        bool mirror = false;
        auto num = [&](size_t& i, float& out) {
            if (i + 1 >= tok.size()) return false;
            char* e = nullptr;
            out = std::strtof(tok[i + 1].c_str(), &e);
            if (e == tok[i + 1].c_str()) return false;
            ++i;
            return true;
        };
        auto axis_idx = [](const std::string& a) { return a == "x" ? 0 : (a == "y" ? 1 : (a == "z" ? 2 : -1)); };
        auto at = [](Vec3& v, int i) -> float& { return i == 0 ? v.x : (i == 1 ? v.y : v.z); };
        for (size_t i = 1; i < tok.size(); ++i) {
            const std::string& k = tok[i];
            int ax = axis_idx(k);
            if (ax >= 0) {
                float lo, hi;
                if (!num(i, lo) || !num(i, hi)) return fail("после '" + k + "' нужны два числа (мин макс)");
                if (lo > hi) return fail("мин больше макс для оси " + k);
                at(layer_value.min_deg, ax) = lo;
                at(layer_value.max_deg, ax) = hi;
            } else if (k == "cone") {
                if (!num(i, layer_value.cone_deg)) return fail("после 'cone' нужно число");
            } else if (k == "speed") {
                if (!num(i, layer_value.max_speed_deg)) return fail("после 'speed' нужно число");
            } else if (k == "offset") {
                if (i + 1 >= tok.size() || axis_idx(tok[i + 1]) < 0) return fail("после 'offset' нужна ось x|y|z");
                int oa = axis_idx(tok[++i]);
                float lo, hi;
                if (!num(i, lo) || !num(i, hi)) return fail("offset: нужны два числа (мин макс)");
                at(layer_value.min_offset, oa) = lo;
                at(layer_value.max_offset, oa) = hi;
            } else if (k == "mirror") mirror = true;
            else if (k == "off") layer_value.enabled = false;
            else if (k == "free") { layer_value = Bone_Limits{}; }
            else return fail("неизвестное слово '" + k + "'");
        }
        m_limits[b] = layer_value;
        if (mirror) {
            std::string n = tok[0], m;
            size_t p;
            if ((p = n.find("Left")) != std::string::npos) { m = n; m.replace(p, 4, "Right"); }
            else if ((p = n.find("Right")) != std::string::npos) { m = n; m.replace(p, 5, "Left"); }
            int b2 = m.empty() ? -1 : m_skeleton.find(m);
            if (b2 >= 0) {
                Bone_Limits layer_second = layer_value;
                layer_second.min_deg.y = -layer_value.max_deg.y; layer_second.max_deg.y = -layer_value.min_deg.y;   // зеркало: скручивание и отведение меняют знак
                layer_second.min_deg.z = -layer_value.max_deg.z; layer_second.max_deg.z = -layer_value.min_deg.z;
                layer_second.min_offset.x = -layer_value.max_offset.x; layer_second.max_offset.x = -layer_value.min_offset.x;
                m_limits[b2] = layer_second;
            }
        }
    }
    return true;
}

bool Character::load_limits_file(const std::string& path, std::string* error) {
    std::ifstream f(path);
    if (!f) {
        if (error) *error = "не удалось открыть " + path;
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return load_limits(text, error);
}

// Привести позу к условиям: диапазоны углов, конус, смещения; при speed_limit — ещё и предельная угловая скорость.
void Character::enforce_limits(Pose& pose, float dt, bool speed_limit) {
    for (int b : m_skeleton.order) {
        const Bone_Limits& layer_value = m_limits[b];
        if (!layer_value.enabled) continue;
        Transform& value_t = pose.local[b];
        clamp_bone_limits(layer_value, m_skeleton.bones[b].bind, value_t);
        if (speed_limit && layer_value.max_speed_deg > 0.0f && m_have_prev_pose && dt > 1e-6f) {
            const Quat& prev = m_prev_pose.local[b].r;
            float ang = 2.0f * std::acos(std::min(1.0f, std::fabs(dot(prev, value_t.r)))) * k_rad2_deg;
            float max_step = layer_value.max_speed_deg * dt;
            if (ang > max_step) {
                value_t.r = slerp(prev, value_t.r, max_step / ang);
                clamp_bone_limits(layer_value, m_skeleton.bones[b].bind, value_t);
            }
        }
    }
}

void Character::set_root(Vec3 position, float yaw_rad) {
    m_root_position = position;
    m_root_yaw = yaw_rad;
}

void Character::teleport(Vec3 position, float yaw_rad) {
    m_root_position = position;
    m_root_yaw = yaw_rad;
    m_teleported = true;
}

Mat4 Character::root_matrix() const { return Mat4::from_trs(m_root_position, Quat::from_yaw(m_root_yaw), {1, 1, 1}); }

Mat4 Character::bone_world_matrix(std::string_view bone) const {
    int b = m_skeleton.find(bone);
    return b < 0 ? root_matrix() : root_matrix() * m_model_matrices[b];
}

void Character::apply_body_offset(float dy, const Quat& tilt, Vec3 horizontal) {
    int b = m_locomotion.m_body_bone;
    if (b < 0) return;
    int p = m_skeleton.bones[b].parent;
    Quat pr = p >= 0 ? m_model_matrices[p].rotation() : Quat{};
    Transform& value_t = m_final_pose.local[b];
    value_t.t += pr.conjugate().rotate(horizontal + Vec3{0, dy, 0});
    value_t.r = (pr.conjugate() * tilt * pr * value_t.r).normalized();
    clamp_bone_limits(m_limits[b], m_skeleton.bones[b].bind, value_t);
    update_world_from(m_skeleton, m_final_pose, m_model_matrices, b);
}

void Character::enforce_final_speed(float dt) {
    // Ограничитель именно итоговой позы: IK больше не обходит скорость.
    // При конфликте скорость важнее контакта; ошибка контакта видна через bone_world().
    if (m_locomotion.anatomy.enabled && m_have_prev_final && !m_teleported) {
        for (int b : m_skeleton.order) {
            float rate = m_locomotion.anatomy.max_angular_speed_deg;
            float specific = m_limits[b].enabled ? m_limits[b].max_speed_deg : 0;
            if (specific > 0) rate = rate > 0 ? std::min(rate,specific) : specific;
            if (rate <= 0) continue;
            auto& value_t = m_final_pose.local[b]; const auto& prev = m_prev_final.local[b].r;
            Quat d = (prev.conjugate()*value_t.r).normalized();
            float angle = 2*std::atan2(length(Vec3{d.x,d.y,d.z}),std::fabs(d.w))*k_rad2_deg;
            if (angle > rate*dt && angle > 1e-6f) value_t.r = slerp(prev,value_t.r,rate*dt/angle);
            clamp_bone_limits(m_limits[b],m_skeleton.bones[b].bind,value_t);
        }
        compute_world(m_skeleton,m_final_pose,m_model_matrices);
    }
}

void Character::solve_full_body(float dt) {
    auto& result=m_full_body_state;
    result={};
    auto reset=[&](){m_previous_pelvis_assist={};m_previous_torso_assist={};};
    if(!m_full_body.enabled || !m_locomotion.enabled || !m_locomotion.gait.enabled ||
       !m_locomotion.params.adjust_body || m_locomotion.params.weight<.999f ||
       dt<=0 || m_teleported || !m_have_prev_final || m_locomotion.m_body_bone<0){reset();return;}

    struct Body_Adjustment {Vec3 shift,torso;};
    auto limit_magnitude=[](Vec3 v,float r) {float n=length(v);return n>r ? v*(r/n) : v;};
    int chest_bone=m_skeleton.find("Chest");
    if(chest_bone<0)chest_bone=m_skeleton.find("Torso");
    if(chest_bone<0)m_previous_torso_assist={};
    const bool had_assist=length_sq(m_previous_pelvis_assist)>1e-8f||length_sq(m_previous_torso_assist)>1e-5f;
    const bool can_release=m_full_body.smooth_release&&had_assist;
    float mean_leg_reach=0;int leg_count=0;
    if(had_assist){
        for(const auto& l:m_locomotion.m_legs)if(l.articulated_foot){mean_leg_reach+=m_chains[l.chain].reach;++leg_count;}
        if(leg_count)mean_leg_reach/=float(leg_count);
    }
    const float blend_dt=std::min(dt,.1f);
    auto fade_toward_zero=[&](Vec3 value,float max_rate,float cutoff){
        float fraction=1.f-std::exp2(-blend_dt/clampf(m_full_body.release_half_life,.015f,.3f));
        Vec3 move=limit_magnitude(value*fraction,max_rate*blend_dt);
        Vec3 left=value-move;
        return length_sq(left)<cutoff*cutoff?Vec3{}:left;
    };
    auto fade_adjustment=[&](){
        return Body_Adjustment{fade_toward_zero(m_previous_pelvis_assist,clampf(m_full_body.max_assist_speed,.15f,8.f)*mean_leg_reach,.0002f),
                        fade_toward_zero(m_previous_torso_assist,clampf(m_full_body.max_torso_speed_deg,8.f,280.f),.025f)};
    };
    auto apply_adjustment=[&](Body_Adjustment adjustment){
        if(length_sq(adjustment.shift)>0)apply_body_offset(adjustment.shift.y,{},Vec3{adjustment.shift.x,0,adjustment.shift.z});
        if(chest_bone<0 || length_sq(adjustment.torso)<=1e-8f)return;
        int parent=m_skeleton.bones[chest_bone].parent;
        Quat parent_rotation=parent<0?Quat{}:m_model_matrices[parent].rotation();
        float degrees=length(adjustment.torso);
        auto& t=m_final_pose.local[chest_bone];
        t.r=(parent_rotation.conjugate()*Quat::from_axis_angle(adjustment.torso/degrees,degrees*k_deg2_rad)*parent_rotation*t.r).normalized();
        clamp_bone_limits(m_limits[chest_bone],m_skeleton.bones[chest_bone].bind,t);
        update_world_from(m_skeleton,m_final_pose,m_model_matrices,chest_bone);
    };
    auto release_without_support=[&](){
        if(!can_release){reset();return;}
        Body_Adjustment adjustment=fade_adjustment();
        // Мягкое смещение таза сохраняем только в явно заданной фазе полёта:
        // иначе оно может потянуть за собой стопу, стоящую на земле.
        if(m_locomotion.gait.grounded){
            adjustment.shift={};
            // В пользовательском риге нога может быть дочерней костью Torso, а не Pelvis.
            // Без подтверждённой опоры затухание поворота груди не должно двигать такую ногу.
            if(chest_bone>=0)for(const auto& ch:m_chains)if(ch.is_leg&&!ch.bones.empty()){
                for(int b=ch.bones.front();b>=0;b=m_skeleton.bones[b].parent)
                    if(b==chest_bone){adjustment.torso={};break;}
            }
        }
        if(length_sq(adjustment.shift)+length_sq(adjustment.torso)==0){reset();return;}
        apply_adjustment(adjustment);
        enforce_final_speed(dt);
        result.pelvis_assist_model=m_previous_pelvis_assist=adjustment.shift;
        result.torso_assist_deg=m_previous_torso_assist=adjustment.torso;
        result.releasing=true;
    };
    if(!m_locomotion.gait.grounded || !m_ground){release_without_support();return;}

    const Mat4 root=root_matrix(), world_to_model=root.affine_inverse();
    const Quat inverse_root_yaw=Quat::from_yaw(-m_root_yaw);
    auto angle=[](Quat a,Quat b){
        Quat d=(a.conjugate()*b).normalized();
        return 2.f*std::atan2(length(Vec3{d.x,d.y,d.z}),std::fabs(d.w));
    };
    struct Hand_Target {
        const IK_Chain* chain;
        Vec3 target_position;
        Quat target_rotation;
        float initial_error;
    };
    std::vector<Hand_Target> hands;
    float baseline_cost=0,baseline_position_error=0,weight_sum=0;
    Vec3 pull{};
    for(const auto& ch:m_chains)if(!ch.is_leg && ch.weight>.025f && !ch.bones.empty()){
        Vec3 p=world_to_model.transform_point(ch.target_world), now=effector_world(m_model_matrices,ch);
        Quat q=(inverse_root_yaw*ch.target_rotation_world).normalized();
        float err=distance(p,now);
        if(!std::isfinite(err))continue;
        float r=ch.orientation_enabled?angle(m_model_matrices[ch.bones.back()].rotation(),q)*.16f*ch.reach:0.f;
        hands.push_back({&ch,p,q,err});
        baseline_cost+=ch.weight*(err*err+r*r);
        baseline_position_error+=ch.weight*err*err;
        weight_sum+=ch.weight;
        pull+=(p-now)*ch.weight;
    }
    result.active_hands=int(hands.size());
    const bool releasing=hands.empty() || baseline_cost<1e-9f;
    if(releasing&&!can_release){reset();return;}
    if(weight_sum>0)result.hand_error_before=result.hand_error_after=std::sqrt(baseline_position_error/weight_sum);

    float reach = 0.0f;
    float baseline_pivot_cost = 0.0f;
    auto feet = collect_full_body_support(root, world_to_model, reach, baseline_pivot_cost);
    if(!result.supports){release_without_support();return;}
    reach/=float(feet.size());
    const float shift_limit=clampf(m_full_body.max_pelvis_shift,0,.40f)*reach;
    const float torso_limit=clampf(m_full_body.max_torso_angle_deg,0,26.f);
    const float shift_step=clampf(m_full_body.max_assist_speed,0,8.f)*reach*std::min(dt,.10f);
    const float torso_step=clampf(m_full_body.max_torso_speed_deg,0,280.f)*std::min(dt,.10f);
    m_previous_pelvis_assist=limit_magnitude(m_previous_pelvis_assist,shift_limit);
    m_previous_torso_assist=limit_magnitude(m_previous_torso_assist,torso_limit);
    Body_Adjustment best{};
    float best_cost=baseline_cost+baseline_pivot_cost;
    m_full_body_base_pose=m_final_pose;
    m_full_body_best_pose=m_final_pose;
    auto try_adjustment=[&](Body_Adjustment adjustment,bool decay=false) {
        if(result.trials>=40)return false;
        // Скорость затухания уже ограничена, но если такая поза нарушает опору,
        // сохранение опоры важнее длительности перехода.
        adjustment.shift=decay?limit_magnitude(adjustment.shift,shift_limit):limit_magnitude(m_previous_pelvis_assist+limit_magnitude(adjustment.shift-m_previous_pelvis_assist,shift_step),shift_limit);
        adjustment.torso=chest_bone<0?Vec3{}:decay?limit_magnitude(adjustment.torso,torso_limit):limit_magnitude(m_previous_torso_assist+limit_magnitude(adjustment.torso-m_previous_torso_assist,torso_step),torso_limit);
        if(length_sq(adjustment.shift-best.shift)+length_sq(adjustment.torso-best.torso)<1e-12f)return false;
        ++result.trials;
        // Все пробы сравниваются с одной позой. Отклонённая проба не меняет следующую.
        m_final_pose=m_full_body_base_pose;
        compute_world(m_skeleton,m_final_pose,m_model_matrices);
        apply_adjustment(adjustment);
        for (const auto& foot : feet) stabilize_full_body_foot(foot);
        for(const auto& hand : hands){
            // Вес влияния ручного IK применяем один раз к оставшейся ошибке:
            // исходная поза уже частично учла эту цель.
            const auto& c=*hand.chain;
            Vec3 p=lerp(effector_world(m_model_matrices,c),hand.target_position,c.weight);
            Quat q=slerp(m_model_matrices[c.bones.back()].rotation(),hand.target_rotation,c.weight);
            solve_ik(m_skeleton,m_final_pose,m_model_matrices,c,p,1.f,&m_limits,c.orientation_enabled?&q:nullptr);
        }
        enforce_final_speed(dt);
        float worst_drift=0.f,pivot_cost=0,worst_regression=0;
        for (const auto& foot : feet) {
            if (!check_full_body_support(foot, worst_drift, pivot_cost, worst_regression)) return false;
        }
        float cost=0,position=0;
        for(const auto& hand : hands){
            const IK_Chain& c=*hand.chain;
            float e=distance(hand.target_position,effector_world(m_model_matrices,c));
            if(!std::isfinite(e)||e>hand.initial_error+clampf(m_full_body.max_hand_regression,0,.10f)*c.reach)return false;
            float a=c.orientation_enabled ? angle(m_model_matrices[c.bones.back()].rotation(),hand.target_rotation)*.16f*c.reach : 0.f;
            cost+=c.weight*(e*e+a*a);
            position+=c.weight*e*e;
        }
        cost+=pivot_cost+.60f*worst_drift*worst_drift+.015f*length_sq(adjustment.shift)+.006f*reach*reach*length_sq(adjustment.torso)*k_deg2_rad*k_deg2_rad;
        if(!decay && !(cost+1e-8f<best_cost))return false;
        best_cost = cost;
        best = adjustment;
        m_full_body_best_pose = m_final_pose;
        result.max_stance_drift = worst_drift;
        result.max_pivot_regression = worst_regression;
        if (weight_sum > 0) result.hand_error_after = std::sqrt(position / weight_sum);
        result.applied=!decay;result.releasing=decay;
        return true;
    };
    if(releasing){
        Body_Adjustment goal=fade_adjustment();
        if(length_sq(goal.shift)+length_sq(goal.torso)>0){
            if(!try_adjustment(goal,true))
                for(float scale:{.92f,.80f,.62f,0.f})
                    if(try_adjustment({goal.shift*scale,goal.torso},true))break;
        }
        m_final_pose=m_full_body_best_pose;
        compute_world(m_skeleton,m_final_pose,m_model_matrices);
        result.pelvis_assist_model=m_previous_pelvis_assist=best.shift;
        result.torso_assist_deg=m_previous_torso_assist=best.torso;
        return;
    }
    try_adjustment({m_previous_pelvis_assist,m_previous_torso_assist});
    if(length_sq(pull)>1e-10f)try_adjustment({m_previous_pelvis_assist+normalize(pull)*shift_step,m_previous_torso_assist});
    int passes=std::clamp(m_full_body.passes,1,3);
    for(int i=0;i<passes;++i){
        float k=std::ldexp(1.f,-i);
        Body_Adjustment start=result.applied?best:Body_Adjustment{m_previous_pelvis_assist,m_previous_torso_assist};
        for(Vec3 axis:{Vec3{1,0,0},Vec3{0,1,0},Vec3{0,0,1}})for(float sign:{-1.f,1.f}) {
            try_adjustment({start.shift+axis*(k*sign*shift_step),start.torso});
            if(chest_bone>=0)try_adjustment({start.shift,start.torso+axis*(k*sign*torso_step)});
        }
    }
    m_final_pose=m_full_body_best_pose;
    compute_world(m_skeleton,m_final_pose,m_model_matrices);
    result.pelvis_assist_model=m_previous_pelvis_assist=best.shift;
    result.torso_assist_deg=m_previous_torso_assist=best.torso;
}

std::vector<Character::Full_Body_Foot> Character::collect_full_body_support(
    const Mat4& model_to_world, const Mat4& world_to_model, float& reach, float& baseline_pivot_cost) {
    auto& result = m_full_body_state;
    // Сначала подтверждаем углы подошвы поверхностью. Пробы позы ниже используют именно эти углы.
    std::vector<Full_Body_Foot> feet;
    for(const auto& leg:m_locomotion.m_legs)if(leg.articulated_foot){
        const auto& chain=m_chains[leg.chain];
        const Mat4& base_foot_matrix=m_model_matrices[chain.bones.back()];
        Full_Body_Foot foot{&chain,base_foot_matrix,&leg,{leg.heel_local-leg.sole_side_local,leg.heel_local+leg.sole_side_local,
                         leg.toe_local-leg.sole_side_local,leg.toe_local+leg.sole_side_local}};
        if(leg.swinging)++result.swinging_feet;
        auto phase=leg.contact.phase;
        if(leg.contact.valid&&!leg.swinging &&
           (phase==Foot_Phase::Flat||phase==Foot_Phase::Heel_Contact||phase==Foot_Phase::Toe_Off)){
            const float contact_tolerance=clampf(m_locomotion.balance.contact_tolerance,.025f,.065f)*chain.reach;
            for(unsigned corner_index=0;corner_index<4;++corner_index){
                if((phase==Foot_Phase::Heel_Contact&&corner_index>=2)||(phase==Foot_Phase::Toe_Off&&corner_index<2))continue;
                Vec3 pos=model_to_world.transform_point(base_foot_matrix.transform_point(foot.corners[corner_index]));
                auto surface=m_ground->sample(pos.x,pos.z,m_root_position.y,m_locomotion.params.ground_max_up*chain.reach,m_locomotion.params.ground_max_down*chain.reach);
                if(!surface.hit||!std::isfinite(surface.y)||std::fabs(pos.y-surface.y)>contact_tolerance)continue;
                foot.confirmed|=1u<<corner_index;
                foot.normal[corner_index]=normalize(world_to_model.transform_dir(surface.normal),{0,1,0});
                if(!std::isfinite(foot.normal[corner_index].y)||foot.normal[corner_index].y<.10f)foot.normal[corner_index]={0,1,0};
                ++result.support_corners;
            }
            if(foot.confirmed)++result.supports;
            if(m_full_body.protect_landing_pivot){
                foot.pivot_local=phase==Foot_Phase::Toe_Off?leg.toe_local:leg.heel_local;
                foot.pivot_goal=world_to_model.transform_point(leg.contact.pivot_world);
                Vec3 delta=foot.pivot_goal-base_foot_matrix.transform_point(foot.pivot_local);
                foot.pivot_error=length(delta);
                foot.has_pivot_goal=std::isfinite(foot.pivot_error);
                if(foot.has_pivot_goal) {
                    foot.pivot_tolerance=.022f*chain.reach;
                    float excess=std::max(0.f,foot.pivot_error-foot.pivot_tolerance);
                    baseline_pivot_cost+=.85f*excess*excess;
                    // Подводим опорный край подошвы к исходной цели шага.
                    // Не ставим его туда мгновенно: пределы суставов и допустимое скольжение остаются в силе.
                    if(foot.confirmed&&foot.pivot_error>1e-6f)
                        foot.correction=delta*(std::min(.65f*excess,.014f*chain.reach)/foot.pivot_error);
                }
            }
        }
        feet.push_back(foot);
        reach+=chain.reach;
    }
    return feet;
}

void Character::stabilize_full_body_foot(const Full_Body_Foot& foot) {
    const IK_Chain& chain=*foot.chain;
    const int foot_bone=chain.bones.back();
    auto corner_weight=[&](unsigned n){return !foot.confirmed || (foot.confirmed&(1u<<n))?1.f:.72f;};
    auto corner_target=[&](unsigned n){
        const bool pinned=(foot.confirmed&(1u<<n))!=0;
        return foot.baseline.transform_point(foot.corners[n])+foot.correction*(pinned?1.f:.52f);
    };
    auto measure_error=[&](){
        float sum=0;
        for(unsigned n=0;n<4;++n){
            auto corner=foot.corners[n];
            sum+=corner_weight(n)*length_sq(m_model_matrices[foot_bone].transform_point(corner)-corner_target(n));
        }
        return sum;
    };
    float starting_error=measure_error();
    if(starting_error<.000001f*chain.reach*chain.reach)return;
    // Исходную позу колена сохраняем как начальное приближение локального поиска.
    // Повторное аналитическое решение может сбить уже уточнённую постановку,
    // особенно на асимметричных стопах Луны.
    if(chain.bones.size()!=3){
        Quat foot_rotation=foot.baseline.rotation();
        solve_ik(m_skeleton,m_final_pose,m_model_matrices,chain,foot.baseline.transform_point(chain.effector)+foot.correction,1.f,&m_limits,&foot_rotation);
        return;
    }
    std::array<Transform,3> starting_pose;
    for(std::size_t j=0;j<3;++j)starting_pose[j]=m_final_pose.local[chain.bones[j]];
    Quat foot_rotation=foot.baseline.rotation();
    solve_ik(m_skeleton,m_final_pose,m_model_matrices,chain,foot.baseline.transform_point(chain.effector)+foot.correction,1.f,&m_limits,&foot_rotation);
    float analytic_cost=measure_error();
    if(analytic_cost<.000065f*chain.reach*chain.reach)return;
    auto analytic_pose=starting_pose;
    for(std::size_t j=0;j<3;++j){
        analytic_pose[j]=m_final_pose.local[chain.bones[j]];
        m_final_pose.local[chain.bones[j]]=starting_pose[j];
    }
    update_world_from(m_skeleton,m_final_pose,m_model_matrices,chain.bones[0]);
    float local_cost=starting_error;
    for(int pass=0;pass<2;++pass){
        for(int bone_index:chain.bones){
            for(Vec3 axis:{Vec3{1,0,0},Vec3{0,1,0},Vec3{0,0,1}}){
                Vec3 pivot=m_model_matrices[bone_index].translation();
                float sine_sum=0,cosine_sum=0;
                for(unsigned n=0;n<4;++n){
                    auto corner=foot.corners[n];
                    Vec3 current_offset=m_model_matrices[foot_bone].transform_point(corner)-pivot, target_offset=corner_target(n)-pivot;
                    sine_sum+=corner_weight(n)*dot(cross(current_offset,target_offset),axis);
                    cosine_sum+=corner_weight(n)*(dot(current_offset,target_offset)-dot(current_offset,axis)*dot(target_offset,axis));
                }
                if(std::fabs(sine_sum)+std::fabs(cosine_sum)<1e-8f)continue;
                float angle_step=clampf(std::atan2(sine_sum,cosine_sum),-.14f,.14f);
                if(std::fabs(angle_step)<1e-5f)continue;
                auto old_transform=m_final_pose.local[bone_index];
                set_world_rot(m_skeleton,m_final_pose,m_model_matrices,bone_index,Quat::from_axis_angle(axis,angle_step)*m_model_matrices[bone_index].rotation(),&m_limits);
                float new_cost=measure_error();
                if(new_cost<local_cost)local_cost=new_cost;
                else{m_final_pose.local[bone_index]=old_transform;update_world_from(m_skeleton,m_final_pose,m_model_matrices,bone_index);}
            }
        }
        if(local_cost<.000065f*chain.reach*chain.reach)break;
    }
    if(analytic_cost<local_cost){
        for(std::size_t j=0;j<3;++j)m_final_pose.local[chain.bones[j]]=analytic_pose[j];
        update_world_from(m_skeleton,m_final_pose,m_model_matrices,chain.bones[0]);
    }
}

bool Character::check_full_body_support(const Full_Body_Foot& foot, float& worst_drift,
                                        float& pivot_cost, float& worst_regression) const {
    const Mat4& foot_transform=m_model_matrices[foot.chain->bones.back()];
    if(foot.has_pivot_goal){
        float error=distance(foot_transform.transform_point(foot.pivot_local),foot.pivot_goal);
        float increase=(error-foot.pivot_error)/foot.chain->reach;
        const float limit=std::max(foot.pivot_error+clampf(m_full_body.max_pivot_regression,0,.025f)*foot.chain->reach,
                                   foot.pivot_tolerance);
        if(!std::isfinite(error)||error>limit+1e-6f)return false;
        worst_regression=std::max(worst_regression,increase);
        float excess=std::max(0.f,error-foot.pivot_tolerance);
        pivot_cost+=.85f*excess*excess;
    }
    for(unsigned n=0;n<4;++n){
        bool confirmed=(foot.confirmed&(1u<<n))!=0;
        float max_drift=(confirmed?clampf(m_full_body.max_stance_drift,0,.05f)
                               : foot.leg->swinging?.055f:.032f)*foot.chain->reach;
        auto corner=foot.corners[n];
        Vec3 drift=foot_transform.transform_point(corner)-foot.baseline.transform_point(corner);
        float error=length(drift);
        if(!std::isfinite(error)||error>max_drift+1e-6f)return false;
        if(confirmed) {
            // Не даём опорному краю уйти глубже в найденную плоскость.
            // Одной проверки горизонтального смещения для этого недостаточно.
            if(dot(drift,foot.normal[n])<-.016f*foot.chain->reach)return false;
            worst_drift=std::max(worst_drift,error);
        }
    }
    return true;
}

namespace {
Vec3 angular_error(Quat goal,Quat current){
    Quat dq=(goal*current.conjugate()).normalized();
    Vec3 axis{dq.x,dq.y,dq.z};
    if(dq.w<0)axis=axis*-1;
    float len=length(axis);
    return len<1e-7f ? axis*2.f : axis*(2.f*std::atan2(len,std::fabs(dq.w))/len);
}
Vec3 cap_magnitude(Vec3 v,float cap){
    float len=length(v);
    return len>cap?v*(cap/len):v;
}
}

void Character::build_actuators(){
    m_drives.clear();
    m_actuator_states.clear();
    auto ancestor=[&](int root,int bone){
        for(int b=bone;b>=0;b=m_skeleton.bones[b].parent)if(b==root)return true;
        return false;
    };
    // Приводы строим только для плеча и предплечья именованных цепочек рук.
    // Нельзя поворачивать этой подсистемой кость, от которой зависит процедурная нога.
    for(int bone:m_skeleton.order){
        for(int j=0;j<(int)m_chains.size();++j){
            const auto& ch=m_chains[j];
            if(ch.is_leg||ch.bones.empty())continue;
            bool shoulder=ch.bones.front()==bone&&lower_str(m_skeleton.bones[bone].name).ends_with("_arm");
            bool elbow=ch.bones.size()>1&&ch.bones[1]==bone&&lower_str(m_skeleton.bones[bone].name).ends_with("_forearm");
            if(!shoulder&&!elbow)continue;
            bool safe=true;
            for(const auto& leg:m_chains)if(leg.is_leg&&!leg.bones.empty()&&ancestor(bone,leg.bones.front()))safe=false;
            if(safe)m_drives.push_back({bone,j,elbow,false,{},{}});
            break;
        }
    }
    m_actuator_states.resize(m_drives.size());
    for(std::size_t i=0;i<m_drives.size();++i)m_actuator_states[i].bone=m_drives[i].bone;
}

bool Character::set_arm_joint_profile(std::string_view name,Arm_Joint_Profile profile){
    auto valid=[](float v){return std::isfinite(v)&&v>=0.f&&v<=4.f;};
    if(!valid(profile.strength)||!valid(profile.fatigue_rate_scale)||!valid(profile.recovery_rate_scale))return false;
    int bone=m_skeleton.find(name);
    for(std::size_t i=0;i<m_drives.size();++i)if(m_drives[i].bone==bone){
        m_drives[i].profile=profile;
        report_actuator_capacity(i);
        return true;
    }
    return false;
}

bool Character::get_arm_joint_profile(std::string_view name,Arm_Joint_Profile& profile) const {
    int bone=m_skeleton.find(name);
    for(const auto& a:m_drives)if(a.bone==bone){profile=a.profile;return true;}
    return false;
}

void Character::report_actuator_capacity(std::size_t i){
    const auto& a=m_drives[i];
    auto& s=m_actuator_states[i];
    float base=a.elbow?m_actuators.elbow_torque:m_actuators.shoulder_torque;
    base=std::isfinite(base)?clampf(base,0,10000.f):0.f;
    float loss=m_actuators.max_fatigue_loss;
    loss=std::isfinite(loss)?clampf(loss,0,.90f):.50f;
    s.fatigue=a.fatigue;
    s.fresh_torque=m_actuators.enabled?std::min(10000.f,base*a.profile.strength):0.f;
    s.available_torque=s.fresh_torque*(1.f-loss*a.fatigue);
}

void Character::reset_arm_fatigue(){
    for(std::size_t i=0;i<m_drives.size();++i){
        m_drives[i].fatigue=0;
        report_actuator_capacity(i);
    }
}

void Character::drive_arms(float dt,bool powered_ik_pass){
    if(m_drives.empty())return;
    auto param=[](float value,float lo,float hi,float fallback){
        return std::isfinite(value)?clampf(value,lo,hi):fallback;
    };
    auto base_capacity=[&](const Arm_Drive& a){
        return std::min(10000.f,param(a.elbow?m_actuators.elbow_torque:m_actuators.shoulder_torque,
                                      0,10000.f,0.f)*a.profile.strength);
    };
    const float loss=param(m_actuators.max_fatigue_loss,0,.90f,.50f);
    auto capacity=[&](const Arm_Drive& a){return base_capacity(a)*(1.f-loss*a.fatigue);};
    auto report=[&](std::size_t i){
        m_actuator_states[i].fatigue=m_drives[i].fatigue;
        m_actuator_states[i].fresh_torque=m_actuators.enabled?base_capacity(m_drives[i]):0.f;
        m_actuator_states[i].available_torque=m_actuators.enabled?capacity(m_drives[i]):0.f;
    };
    if(!m_actuators.enabled||!std::isfinite(dt)||dt<=0||m_teleported||!m_have_prev_final){
        for(std::size_t i=0;i<m_drives.size();++i){
            if(!m_actuators.fatigue_enabled)m_drives[i].fatigue=0;
            m_drives[i].initialized=false;
            m_actuator_states[i]={};m_actuator_states[i].bone=m_drives[i].bone;
            report(i);
        }
        return;
    }
    auto update_fatigue=[&](Arm_Drive& a,float used,float step){
        if(!m_actuators.fatigue_enabled){a.fatigue=0;return;}
        float u=saturate(used);
        float gain=param(m_actuators.fatigue_rate,0,20.f,.40f)*a.profile.fatigue_rate_scale*u*u;
        float rest=param(m_actuators.recovery_rate,0,20.f,.65f)*a.profile.recovery_rate_scale*(1.f-u)*(1.f-u);
        float speed=gain+rest;
        if(speed>1e-6f){
            float equilibrium=gain/speed;
            a.fatigue=saturate(lerp(a.fatigue,equilibrium,-std::expm1(-speed*step)));
        }
    };
    // Подшаги на секунду одинаковы при частотах 30/60/120 Гц.
    // Допуск нужен, чтобы округление числа чуть выше 8 не добавило девятый подшаг.
    const float frame=std::min(dt,.10f);
    const int steps=std::clamp(int(std::lround(frame*240.f)),1,24);
    const float h=frame/steps;
    const float omega=param(m_actuators.frequency,.3f,8.f,4.f)*2*k_pi;
    const float damping=param(m_actuators.damping,.1f,2.f,1.f);
    const float gravity=param(m_actuators.gravity,0,50.f,9.81f);
    const float compensation=param(m_actuators.gravity_compensation,0,1,.8f);
    bool any=false;
    for(std::size_t i=0;i<m_drives.size();++i){
        auto& a=m_drives[i];auto& state=m_actuator_states[i];
        a.integrate=false;
        bool has_ik=false;
        for(const auto& ch:m_chains)if(!ch.is_leg&&ch.weight>0&&
            std::find(ch.bones.begin(),ch.bones.end(),a.bone)!=ch.bones.end()){
            has_ik=true;break;
        }
        if(powered_ik_pass&&(!m_actuators.limit_ik||!has_ik))continue;
        state={};state.bone=a.bone;
        if(!m_actuators.fatigue_enabled)a.fatigue=0;
        if(!powered_ik_pass&&has_ik){
            state.reserved_by_ik=true;
            if(!m_actuators.limit_ik){
                a.initialized=false;
                // При принудительной кинематической позе привод не совершает работы.
                update_fatigue(a,0,frame);
            }
            report(i);continue;
        }
        report(i);
        state.follows_ik=powered_ik_pass;
        auto& local=m_final_pose.local[a.bone];
        a.target=local.r; // Целевой поворот IK; нагрузку считаем по фактической позе.
        if(!a.initialized){
            a.velocity={};a.rotation=m_prev_final.local[a.bone].r;a.initialized=true;
        }
        local.r=a.rotation;
        clamp_bone_limits(m_limits[a.bone],m_skeleton.bones[a.bone].bind,local);
        a.rotation=local.r;
        a.integrate=any=true;
    }
    if(!any)return;
    // До расчёта матриц восстанавливаем все повороты приводов.
    // Иначе плечо получит плечо нагрузки от предплечья, ещё не достигшего цели.
    compute_world(m_skeleton,m_final_pose,m_model_matrices);
    for(int k=0;k<steps;++k){
        // Все приводы читают одну фактическую позу на подшаге. Сначала записываем
        // локальные повороты, затем один раз пересчитываем матрицы для следующего подшага.
        for(std::size_t i=0;i<m_drives.size();++i){
            auto& a=m_drives[i];if(!a.integrate)continue;
            auto& state=m_actuator_states[i];
            const auto& bone=m_skeleton.bones[a.bone];
            const auto& lim=m_limits[a.bone];
            auto& local=m_final_pose.local[a.bone];
            const Quat inv_parent=bone.parent>=0?m_model_matrices[bone.parent].rotation().conjugate():Quat{};
            const Vec3 pivot=m_model_matrices[a.bone].translation();
            Vec3 g=inv_parent.rotate({0,-gravity,0}),external{};
            float inertia=.055f;
            bool hinge=lim.enabled&&lim.constraint==Joint_Constraint::Hinge;
            const Vec3 axis=bone.bind.r.rotate(normalize(lim.joint_axis,{1,0,0}));
            auto allowed=[&](Vec3 v){return hinge?axis*dot(axis,v):v;};
            state.load=0;
            for(const auto& m:m_masses){
                if(m.mass<=0)continue;
                int b=m.bone;
                while(b>=0&&b!=a.bone)b=m_skeleton.bones[b].parent;
                if(b<0)continue;
                Vec3 r=inv_parent.rotate(m_model_matrices[m.bone].transform_point(m.center_local)-pivot);
                if(!std::isfinite(length_sq(r)))continue;
                state.load+=m.mass;
                external+=cross(r,g*m.mass);
                inertia+=m.mass*(hinge?length_sq(cross(r,axis)):length_sq(r));
            }
            if(!std::isfinite(inertia)||!std::isfinite(length_sq(external))){
                // Ошибочные данные о массе не должны приводить к скачку поворота.
                a.velocity={};a.integrate=false;state.driving=false;continue;
            }
            external=allowed(external);
            state.inertia=inertia;state.gravity_torque=length(external);
            const float torque_limit=capacity(a);
            float max_speed=param(m_actuators.max_speed_deg,0,1440.f,520.f);
            if(lim.enabled&&lim.max_speed_deg>0)max_speed=std::min(max_speed,lim.max_speed_deg);
            if(m_locomotion.anatomy.enabled&&m_locomotion.anatomy.max_angular_speed_deg>0)
                max_speed=std::min(max_speed,m_locomotion.anatomy.max_angular_speed_deg);
            max_speed*=k_deg2_rad;

            Vec3 error=allowed(angular_error(a.target,a.rotation));
            Vec3 requested=error*(inertia*omega*omega)-a.velocity*(2*damping*omega*inertia)
                          -external*compensation;
            Vec3 effort=cap_magnitude(requested,torque_limit);
            const float applied=length(effort);
            state.used_torque=std::max(state.used_torque,applied);
            update_fatigue(a,torque_limit>1e-6f?applied/torque_limit:0.f,h);
            report(i);
            state.saturated|=length_sq(requested)>torque_limit*torque_limit+1e-6f;
            a.velocity=cap_magnitude(allowed(a.velocity+(effort+external)*(h/inertia)),max_speed);
            float speed=length(a.velocity);
            Quat before=a.rotation;
            if(speed>1e-7f)local.r=(Quat::from_axis_angle(a.velocity/speed,speed*h)*before).normalized();
            else local.r=before;
            if(clamp_bone_limits(lim,bone.bind,local))a.velocity=allowed(angular_error(local.r,before)/h);
            a.rotation=local.r;
            state.driving=true;
            state.error_deg=length(angular_error(a.target,a.rotation))*k_rad2_deg;
        }
        compute_world(m_skeleton,m_final_pose,m_model_matrices);
    }
}

void Character::sync_actuators(){
    if(!m_actuators.enabled)return;
    for(auto& a:m_drives)if(a.initialized){
        Quat applied=m_final_pose.local[a.bone].r;
        if(length_sq(angular_error(applied,a.rotation))>1e-9f)a.velocity={};
        a.rotation=applied;
    }
}

void Character::build_secondary_motion(){
    m_secondary_drives.clear();m_secondary_states.clear();
    m_secondary_pairs.clear();
    rebuild_secondary_contacts();
    auto carries_limb=[&](int bone){
        for(const auto& ch:m_chains)for(int part:ch.bones)
            for(int p=part;p>=0;p=m_skeleton.bones[p].parent)if(p==bone)return true;
        return false;
    };
    for(int bone:m_skeleton.order){
        auto name=lower_str(m_skeleton.bones[bone].name);
        // Подсистема включается соглашением об именах декоративных костей.
        // Эффекты, предметы и состояния лица в неё намеренно не входят.
        if(!name.starts_with("cloth_")&&!name.starts_with("hair_")&&
           !name.starts_with("scarf_")&&!name.starts_with("cape_")&&
           !name.starts_with("cloak_")&&!name.starts_with("ribbon_"))continue;
        if(carries_limb(bone))continue;
        Secondary_Bone_Params p;
        if(name.find("hem")!=std::string::npos){p.frequency=1.8f;p.max_angle_deg=14.f;p.drag=.065f;}
        if(name.find("middle")!=std::string::npos){p.frequency=2.15f;p.max_angle_deg=14.f;p.drag=.075f;}
        if(name.find("scarf")!=std::string::npos){p.frequency=3.2f;p.drag=.15f;p.max_angle_deg=25.f;}
        Secondary_Drive d{};d.bone=bone;d.profile=p;
        m_secondary_drives.push_back(d);
        m_secondary_states.push_back({bone,{}});
    }
}

bool Character::set_secondary_bone_profile(std::string_view name,Secondary_Bone_Params p){
    auto in=[](float v,float lo,float hi){return std::isfinite(v)&&v>=lo&&v<=hi;};
    if(!in(length_sq(p.axis),.0001f,100.f)||!in(p.frequency,.2f,8.f)||
       !in(p.max_angle_deg,0,55.f)||!in(p.max_speed_deg,0,360.f)||
       !in(p.drag,0,1.f)||!in(p.inertia,0,.20f)||!in(p.turn_lag,0,.20f))return false;
    int b=m_skeleton.find(name);
    for(auto& d:m_secondary_drives)if(d.bone==b){p.axis=normalize(p.axis);d.profile=p;return true;}
    return false;
}

bool Character::add_secondary_body_contact(std::string_view cloth,Vec3 point,std::string_view body,
                                        Vec3 a,Vec3 b,float radius){
    return add_secondary_limb_contact(cloth,point,body,a,body,b,radius);
}

bool Character::add_secondary_limb_contact(std::string_view cloth,Vec3 point,
                                        std::string_view joint_a,Vec3 a,
                                        std::string_view joint_b,Vec3 b,float radius){
    return add_secondary_contact(m_skeleton.find(cloth),point,m_skeleton.find(joint_a),a,
                               m_skeleton.find(joint_b),b,radius,false);
}

bool Character::add_secondary_fabric_contact(std::string_view cloth,Vec3 point,
                                          std::string_view edge_a,Vec3 a,
                                          std::string_view edge_b,Vec3 b,float thickness){
    return add_secondary_contact(m_skeleton.find(cloth),point,m_skeleton.find(edge_a),a,
                               m_skeleton.find(edge_b),b,thickness,true);
}

bool Character::add_secondary_contact(int sample,Vec3 point,int end_a,Vec3 a,
                                    int end_b,Vec3 b,float radius,bool fabric){
    auto valid=[](Vec3 v){return length_sq(v)<=10000.f;};
    if(sample<0||end_a<0||end_b<0||!valid(point)||!valid(a)||!valid(b)||
       !(radius>0.f&&radius<=100.f)||m_secondary_pairs.size()>=64)return false;
    bool probe_driven=false,a_driven=false,b_driven=false,relative=false;
    for(const auto& d:m_secondary_drives){
        const bool on_probe=m_skeleton.is_descendant(sample,d.bone);
        const bool on_a=m_skeleton.is_descendant(end_a,d.bone);
        const bool on_b=m_skeleton.is_descendant(end_b,d.bone);
        probe_driven|=on_probe;a_driven|=on_a;b_driven|=on_b;
        relative|=on_probe!=on_a||on_probe!=on_b;
    }
    if(!probe_driven||(fabric?(!a_driven||!b_driven||!relative):(a_driven||b_driven)))return false;
    m_secondary_pairs.push_back({sample,end_a,end_b,point,a,b,radius,fabric,0.f,{},{}});
    rebuild_secondary_contacts();
    return true;
}

void Character::rebuild_secondary_contacts(){
    m_secondary_contact_fraction=1.f;
    for(unsigned mask=1;mask<m_secondary_plans.size();++mask){
        auto& plan=m_secondary_plans[mask];
        plan.pairs.clear();
        plan.drives.clear();
        plan.fk_order.clear();
        for(std::size_t i=0;i<m_secondary_pairs.size();++i)
            if(mask&(m_secondary_pairs[i].fabric?2u:1u))plan.pairs.push_back(i);
        if(plan.pairs.empty())continue;
        std::vector<bool> required(m_skeleton.size());
        for(std::size_t i=0;i<m_secondary_drives.size();++i){
            const int bone=m_secondary_drives[i].bone;
            bool used=false;
            auto add_path=[&](int endpoint){
                if(!m_skeleton.is_descendant(endpoint,bone))return;
                used=true;
                for(int p=endpoint;p!=bone;p=m_skeleton.bones[p].parent)required[p]=true;
                required[bone]=true;
            };
            for(auto pair_index:plan.pairs){
                const auto& pair=m_secondary_pairs[pair_index];
                add_path(pair.cloth);
                if(pair.fabric){add_path(pair.end_a);add_path(pair.end_b);}
            }
            if(used)plan.drives.push_back({i,{},{}});
        }
        for(int bone:m_skeleton.order)if(required[bone])plan.fk_order.push_back(bone);
    }
}

void Character::clear_secondary_body_contacts(){
    std::erase_if(m_secondary_pairs,[](const auto& pair){return !pair.fabric;});
    rebuild_secondary_contacts();
}

void Character::clear_secondary_fabric_contacts(){
    std::erase_if(m_secondary_pairs,[](const auto& pair){return pair.fabric;});
    rebuild_secondary_contacts();
}

static float distance_to_segment_sq(Vec3 p,Vec3 a,Vec3 b){
    Vec3 axis=b-a;
    const float d=length_sq(axis);
    const float t=d>1e-12f?std::clamp(dot(p-a,axis)/d,0.f,1.f):0.f;
    return length_sq(p-(a+axis*t));
}

void Character::limit_secondary_contacts(Secondary_Contact_Plan& plan,bool advance){
    // Матрицы пока описывают базовую позу. Ограничитель не исправляет исходное
    // пересечение из клипа или скиннинга, но не даёт ему стать глубже.
    for(auto i:plan.pairs){
        auto& pair=m_secondary_pairs[i];
        pair.world_a=m_model_matrices[pair.end_a].transform_point(pair.a);
        pair.world_b=m_model_matrices[pair.end_b].transform_point(pair.b);
        const float clear=distance_to_segment_sq(m_model_matrices[pair.cloth].transform_point(pair.point),
                                              pair.world_a,pair.world_b);
        pair.min_distance_sq=std::max(0.f,std::min(clear,pair.radius*pair.radius)-1e-6f);
    }
    for(auto& p:plan.drives)p.candidate=m_final_pose.local[m_secondary_drives[p.drive].bone].r;
    auto apply=[&](float amount){
        for(const auto& p:plan.drives){
            const int bone=m_secondary_drives[p.drive].bone;
            m_final_pose.local[bone].r=amount==0.f?p.authored:amount==1.f?p.candidate:
                slerp(p.authored,p.candidate,amount);
        }
        for(int bone:plan.fk_order){
            const int p=m_skeleton.bones[bone].parent;
            const Mat4 m=m_final_pose.local[bone].to_mat4();
            m_model_matrices[bone]=p>=0?m_model_matrices[p]*m:m;
        }
    };
    auto safe=[&]{
        for(auto i:plan.pairs){
            const auto& pair=m_secondary_pairs[i];
            const Vec3 a=pair.fabric?m_model_matrices[pair.end_a].transform_point(pair.a):pair.world_a;
            const Vec3 b=pair.fabric?m_model_matrices[pair.end_b].transform_point(pair.b):pair.world_b;
            const float d=distance_to_segment_sq(m_model_matrices[pair.cloth].transform_point(pair.point),a,b);
            if(!(d>=pair.min_distance_sq))return false;
        }
        return true;
    };
    // Проверяем путь от базовых углов к предложенным, а не только последнюю позу:
    // в конечной точке образец может уже выйти с другой стороны препятствия.
    float lo=0.f,hi=1.f;
    for(int i=1;i<=8;++i){
        const float t=float(i)/8.f;
        apply(t);
        if(!safe()){hi=t;break;}
        lo=t;
    }
    if(lo==1.f){compute_world(m_skeleton,m_final_pose,m_model_matrices);return;}
    for(int i=0;i<7;++i){
        const float mid=(lo+hi)*.5f;
        apply(mid);
        if(safe())lo=mid;else hi=mid;
    }
    apply(lo);
    compute_world(m_skeleton,m_final_pose,m_model_matrices);
    m_secondary_contact_fraction=lo;
    for(const auto& p:plan.drives){
        auto& drive=m_secondary_drives[p.drive];
        const Vec3 applied=angular_error(m_final_pose.local[drive.bone].r,p.authored);
        if(advance){
            drive.offset=applied;
            drive.velocity={};  // Сбрасываем накопленную скорость внутрь препятствия.
        }
        m_secondary_states[p.drive].offset_deg=applied*k_rad2_deg;
    }
}

void Character::step_secondary_motion(float dt){
    m_secondary_contact_fraction=1.f;
    if(m_secondary_drives.empty())return;
    const Mat4 value_r=root_matrix();
    const Quat root=Quat::from_yaw(m_root_yaw);
    const Vec3 wind=std::isfinite(length_sq(m_secondary.wind_world))?
        cap_magnitude(m_secondary.wind_world,12.f):Vec3{};
    bool changed=false;
    for(std::size_t i=0;i<m_secondary_drives.size();++i){
        auto& d=m_secondary_drives[i];auto& info=m_secondary_states[i];info.offset_deg={};
        const auto& p=d.profile;
        if(!m_secondary.enabled||!p.enabled||!std::isfinite(dt)||m_teleported){
            d.initialized=false;d.offset={};d.velocity={};d.anchor_velocity={};continue;
        }
        const int parent_bone=m_skeleton.bones[d.bone].parent;
        Quat parent=parent_bone>=0?(root*m_model_matrices[parent_bone].rotation()).normalized():root;
        Vec3 anchor=value_r.transform_point(m_model_matrices[d.bone].translation());
        if(!std::isfinite(length_sq(anchor))){d.initialized=false;continue;}
        if(!d.initialized||length_sq(anchor-d.anchor)>4.f){
            d.initialized=true;d.anchor=anchor;d.parent=parent;
            d.offset={};d.velocity={};d.anchor_velocity={};continue;
        }
        if(dt<=1e-6f) {
            // Пересчитываем позу, не продвигая состояние пружины.
            info.offset_deg=d.offset*k_rad2_deg;
            continue;
        }
        float step=std::min(dt,.1f);
        Vec3 raw=cap_magnitude((anchor-d.anchor)/dt,12.f);
        Vec3 speed=lerp(d.anchor_velocity,raw,-std::expm1(-18.f*step));
        Vec3 acceleration=cap_magnitude((speed-d.anchor_velocity)/step,28.f);
        Vec3 turn=cap_magnitude(angular_error(parent,d.parent)/dt,12.f);
        d.anchor=anchor;d.parent=parent;d.anchor_velocity=speed;

        auto& local=m_final_pose.local[d.bone];
        Vec3 axis=local.r.rotate(p.axis);
        Vec3 in_parent=parent.conjugate().rotate((wind-speed)*p.drag-acceleration*p.inertia);
        Vec3 goal=cross(axis,in_parent)-parent.conjugate().rotate(turn)*p.turn_lag;
        const float bound=p.max_angle_deg*k_deg2_rad;
        goal=cap_magnitude(goal,bound);
        // Аналитическое решение пружины с критическим затуханием устойчиво для постоянной цели,
        // не требует шагов Эйлера на частоте рендера.
        float w=p.frequency*2.f*k_pi,e=std::exp(-w*step);
        Vec3 err=d.offset-goal,j=d.velocity+err*w;
        Vec3 next=cap_magnitude(goal+(err+j*step)*e,bound);
        Vec3 move=next-d.offset;
        const float speed_cap=p.max_speed_deg*k_deg2_rad*step;
        if(length_sq(move)>speed_cap*speed_cap){
            move=cap_magnitude(move,speed_cap);
            d.velocity=move/step;
        }else d.velocity=(d.velocity-j*(w*step))*e;
        d.offset=cap_magnitude(d.offset+move,bound);
        info.offset_deg=d.offset*k_rad2_deg;
    }
    const unsigned mask=(m_secondary.protect_body?1u:0u)|(m_secondary.protect_fabric?2u:0u);
    auto& plan=m_secondary_plans[mask];
    bool protect=m_secondary.enabled&&!plan.drives.empty();
    if(protect){
        protect=false;
        for(auto& p:plan.drives){
            const auto& d=m_secondary_drives[p.drive];
            p.authored=m_final_pose.local[d.bone].r;
            protect |= d.initialized&&length_sq(d.offset)>1e-12f;
        }
    }
    // Читаем исходные опорные точки до изменения их родителей.
    // Затем накладываем все смещения, включая цепочки костей одного плаща.
    for(std::size_t i=0;i<m_secondary_drives.size();++i){
        auto& d=m_secondary_drives[i];
        if(!d.initialized)continue;
        float rad=length(d.offset);
        if(rad<=1e-6f)continue;
        auto& local=m_final_pose.local[d.bone]; Quat authored=local.r;
        local.r=(Quat::from_axis_angle(d.offset/rad,rad)*authored).normalized();
        const auto& lim=m_limits[d.bone];
        bool limited=false;
        if(m_have_prev_final&&m_locomotion.anatomy.enabled&&dt>0.f){
            float rate=m_locomotion.anatomy.max_angular_speed_deg;
            if(lim.enabled&&lim.max_speed_deg>0.f)rate=rate>0.f?std::min(rate,lim.max_speed_deg):lim.max_speed_deg;
            Quat prev=m_prev_final.local[d.bone].r;
            float degrees=length(angular_error(local.r,prev))*k_rad2_deg;
            if(rate>0.f&&degrees>rate*dt){local.r=slerp(prev,local.r,rate*dt/degrees);limited=true;}
        }
        if(clamp_bone_limits(lim,m_skeleton.bones[d.bone].bind,local)||limited){
            d.offset=cap_magnitude(angular_error(local.r,authored),d.profile.max_angle_deg*k_deg2_rad);
            local.r=authored;
            float applied=length(d.offset);
            if(applied>1e-7f)local.r=(Quat::from_axis_angle(d.offset/applied,applied)*authored).normalized();
            clamp_bone_limits(lim,m_skeleton.bones[d.bone].bind,local);
            d.velocity={};
            m_secondary_states[i].offset_deg=angular_error(local.r,authored)*k_rad2_deg;
        }
        changed=true;
    }
    if(protect)limit_secondary_contacts(plan,dt>1e-6f);
    else if(changed)compute_world(m_skeleton,m_final_pose,m_model_matrices);
}

void Character::update(float dt) {
    if (m_variants.empty()) return;
    dt = std::max(0.0f, dt);

    prepare_base_pose(dt);
    m_locomotion.update(*this, dt);
    drive_arms(dt);

    // Ноги уже получили опору. Теперь руки могут тянуться к цели,
    // а Full Body IK проверяет, не разрушит ли помощь корпуса эту опору.
    solve_hand_targets();
    enforce_final_speed(dt);
    solve_full_body(dt);
    apply_powered_hand_targets(dt);
    sync_actuators();

    // Ткань должна увидеть окончательную позу тела, включая ограничения приводов.
    step_secondary_motion(dt);
    measure_foot_contacts();
    m_locomotion.finish_balance(*this, dt);

    m_prev_final = m_final_pose;
    m_have_prev_final = true;
    m_teleported = false;
    build_skin_matrices();
}

void Character::prepare_base_pose(float dt) {
    for (auto& chain : m_chains) {
        if (chain.weight < chain.weight_target) chain.weight = std::min(chain.weight_target, chain.weight + chain.weight_rate * dt);
        else if (chain.weight > chain.weight_target) chain.weight = std::max(chain.weight_target, chain.weight - chain.weight_rate * dt);
    }

    m_animator.update(dt);
    m_final_pose = m_animator.pose();
    apply_bone_wander(dt);

    // Запоминаем позу до IK: ограничения скорости клипов сравнивают её с прошлым кадром.
    enforce_limits(m_final_pose, dt, true);
    m_prev_pose = m_final_pose;
    m_have_prev_pose = true;
    compute_world(m_skeleton, m_final_pose, m_model_matrices);
}

void Character::apply_bone_wander(float dt) {
    for (auto& driver : m_wanders) {
        if (driver.weight < driver.weight_target) driver.weight = std::min(driver.weight_target, driver.weight + driver.weight_rate * dt);
        else if (driver.weight > driver.weight_target) driver.weight = std::max(driver.weight_target, driver.weight - driver.weight_rate * dt);
        if (!driver.init) {
            driver.init = true;
            driver.cur = driver.goal = {};
            driver.hold = lerp(driver.hold_min, driver.hold_max, rndf(driver.seed));
        }
        Vec3 to_goal = driver.goal - driver.cur;
        float goal_distance = length(to_goal), max_step = driver.max_speed_deg * dt;
        if (goal_distance <= max_step) {   // дошли до цели: стоим, потом выбираем новую внутри диапазона
            driver.cur = driver.goal;
            driver.hold -= dt;
            if (driver.hold <= 0.0f) {
                driver.goal = {lerp(driver.min_deg.x, driver.max_deg.x, rndf(driver.seed)), lerp(driver.min_deg.y, driver.max_deg.y, rndf(driver.seed)),
                          lerp(driver.min_deg.z, driver.max_deg.z, rndf(driver.seed))};
                driver.hold = lerp(driver.hold_min, driver.hold_max, rndf(driver.seed));
            }
        } else driver.cur += to_goal / goal_distance * max_step;
        Transform& bone_transform = m_final_pose.local[driver.bone_index];
        bone_transform.r = (bone_transform.r * slerp(Quat{}, from_euler_xyz_deg(driver.cur), driver.weight)).normalized();
    }
}

void Character::solve_hand_targets() {
    Mat4 world_to_model = root_matrix().affine_inverse();
    for (auto& chain : m_chains) {
        if (chain.is_leg || chain.weight <= 0.0f) continue;
        Quat target_rotation_model = Quat::from_yaw(-m_root_yaw) * chain.target_rotation_world;
        solve_ik(m_skeleton, m_final_pose, m_model_matrices, chain, world_to_model.transform_point(chain.target_world), chain.weight, &m_limits,
                chain.orientation_enabled ? &target_rotation_model : nullptr);
    }
}

void Character::apply_powered_hand_targets(float dt) {
    if (!m_actuators.enabled || !m_actuators.limit_ik) return;
    drive_arms(dt, true);

    // Отчёт должен показывать достигнутую позу руки, а не цель,
    // до которой привод ещё не успел повернуться.
    if (m_full_body_state.active_hands <= 0 ||
        !std::any_of(m_actuator_states.begin(), m_actuator_states.end(),
                     [](const auto& state) { return state.driving && state.follows_ik; })) return;

    const Mat4 world_to_model = root_matrix().affine_inverse();
    float squared_error_sum = 0.0f;
    float weight_sum = 0.0f;
    for (const auto& chain : m_chains) {
        if (chain.is_leg || !(chain.weight > .025f) || chain.bones.empty()) continue;
        const float error = distance(effector_world(m_model_matrices, chain), world_to_model.transform_point(chain.target_world));
        if (std::isfinite(error)) {
            squared_error_sum += chain.weight * error * error;
            weight_sum += chain.weight;
        }
    }
    if (weight_sum > 0) m_full_body_state.hand_error_after = std::sqrt(squared_error_sum / weight_sum);
}

void Character::measure_foot_contacts() {
    if (!m_locomotion.gait.enabled || !m_locomotion.gait.grounded || !m_locomotion.enabled || !m_ground || !(m_locomotion.params.weight > 0)) return;
    // Сравниваем цель опоры с фактической позой после всех ограничителей.
    for (auto& leg : m_locomotion.m_legs) {
        if (!leg.articulated_foot) continue;
        const auto& chain = m_chains[leg.chain];
        auto& contact = leg.contact;
        const Mat4 foot_world = root_matrix() * m_model_matrices[chain.bones.back()];
        contact.actual_world = foot_world.transform_point(chain.effector);
        contact.actual_pivot_world = foot_world.transform_point(contact.pitch_deg > 0 ? leg.toe_local : leg.heel_local);
        contact.actual_rotation_world = foot_world.rotation();
        contact.position_error = distance(contact.actual_world, contact.target_world);
        contact.pivot_error = distance(contact.actual_pivot_world, contact.pivot_world);
    }
}

void Character::build_skin_matrices() {
    const Variant& active_variant = m_variants[m_variant];
    m_skin_matrices.resize(active_variant.model.inverse_bind.size());
    for (size_t joint = 0; joint < m_skin_matrices.size(); ++joint) m_skin_matrices[joint] = m_model_matrices[active_variant.joint_to_bone[joint]] * active_variant.model.inverse_bind[joint];
}

std::vector<Vec3> Character::skin_positions(int primitive) const {
    const Model& m = m_variants[m_variant].model;
    std::vector<Vec3> out;
    if (primitive < 0 || primitive >= (int)m.primitives.size()) return out;
    const Primitive& p = m.primitives[primitive];
    out.resize(p.vertices.size());
    for (size_t i = 0; i < p.vertices.size(); ++i) {
        const Vertex& v = p.vertices[i];
        Vec3 r;
        for (int k = 0; k < 4; ++k) {
            if (v.weights[k] <= 0.0f) continue;
            r += m_skin_matrices[v.joints[k]].transform_point(v.pos) * v.weights[k];
        }
        out[i] = r;
    }
    return out;
}

// =====================================================================================
// 5. Locomotion — процедурные ноги
// =====================================================================================
// Массу распределяем по частям тела независимо от плотности треугольников.
void Character::build_mass_profile() {
    m_masses.clear();
    const int n=m_skeleton.size();
    std::vector<Vec3> lo(n,{1e30f,1e30f,1e30f}), hi(n,{-1e30f,-1e30f,-1e30f});
    const auto& variant=m_variants[0];
    // Новые кости плаща Луны перераспределяют веса вершин, но не массу тела.
    // Для расчёта массы их вклад возвращаем костям, от которых взяли веса.
    const int cape_upper=m_skeleton.find("Cloth_Moon_Cape_Upper");
    const int cape_middle=m_skeleton.find("Cloth_Moon_Cape_Middle");
    const int cape_hem=m_skeleton.find("Cloth_Moon_Cape_Hem");
    std::vector<int> mass_bone=variant.joint_to_bone;
    if(cape_upper>=0)for(auto& bone:mass_bone){
        if(bone==cape_upper)bone=m_skeleton.find("Torso");
        else if(bone==cape_middle||bone==cape_hem)bone=m_skeleton.find("Pelvis");
    }
    for(const auto& prim:variant.model.primitives) for(const auto& v:prim.vertices) {
        int k=0; for(int i=1;i<4;++i) if(v.weights[i]>v.weights[k]) k=i;
        if(v.weights[k]<=0 || v.joints[k]>=variant.joint_to_bone.size()) continue;
        int b=variant.joint_to_bone[v.joints[k]];
        if(cape_upper>=0){
            float dominant=-1;
            for(int i=0;i<4;++i)if(v.weights[i]>0&&v.joints[i]<mass_bone.size()){
                int donor=mass_bone[v.joints[i]];
                float total=0;
                for(int o=0;o<4;++o)if(v.joints[o]<mass_bone.size()&&mass_bone[v.joints[o]]==donor)total+=v.weights[o];
                if(total>dominant){b=donor;dominant=total;}
            }
        }
        if(b<0 || b>=n) continue;
        lo[b]={std::min(lo[b].x,v.pos.x),std::min(lo[b].y,v.pos.y),std::min(lo[b].z,v.pos.z)};
        hi[b]={std::max(hi[b].x,v.pos.x),std::max(hi[b].y,v.pos.y),std::max(hi[b].z,v.pos.z)};
    }
    for(int b=0;b<n;++b) {
        const auto& bone=m_skeleton.bones[b]; const auto name=lower_str(bone.name);
        float mass=0;
        if(name=="pelvis") mass=14;
        else if(name=="spine") mass=5;
        else if(name=="torso") mass=15;
        else if(name=="chest") mass=13;
        else if(name=="head") mass=7;
        else if(name=="neck") mass=1;
        else if(name.ends_with("_clavicle")) mass=1;
        else if(name.ends_with("_forearm")) mass=1.6f;
        else if(name.ends_with("_hand")) mass=.7f;
        else if(name.ends_with("_arm") && !name.starts_with("prop_")) mass=2.7f;
        else if(name.ends_with("_leg")) mass=10;
        else if(name.ends_with("_shin")) mass=4.5f;
        else if(name.ends_with("_foot")) mass=1.4f;
        else if(name=="prop_axe") mass=9;
        else if(name=="prop_shield") mass=6;
        else if(name.starts_with("cloth_")&&!name.starts_with("cloth_moon_cape_")) mass=.5f;
        // Магические эффекты по умолчанию невесомы; игра может задать массу явно.
        if(mass<=0) continue;
        Vec3 center=bone.bind_world.translation();
        if(lo[b].x<=hi[b].x) center=(lo[b]+hi[b])*.5f;
        else if(!m_skeleton.children[b].empty()) center=lerp(center,m_skeleton.bones[m_skeleton.children[b][0]].bind_world.translation(),.5f);
        m_masses.push_back({b,mass,bone.bind_world.affine_inverse().transform_point(center)});
    }
}
bool Character::set_segment_mass(std::string_view name,float mass,Vec3 center) {
    int b=m_skeleton.find(name);
    if(b<0 || !std::isfinite(mass) || mass<0 || !std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z)) return false;
    for(auto& m:m_masses) if(m.bone==b) {m.mass=mass;m.center_local=center;m_locomotion.m_have_balance_history=false;return true;}
    m_masses.push_back({b,mass,center});m_locomotion.m_have_balance_history=false;return true;
}
float Character::total_mass() const {float total=0;for(auto& m:m_masses)total+=m.mass;return total;}
Vec3 Character::center_of_mass_world() const {
    Vec3 p{};float total=0;
    for(auto& m:m_masses) if(m.mass>0) {
        const Mat4& w=m_model_matrices.size()==m_skeleton.bones.size()?m_model_matrices[m.bone]:m_skeleton.bones[m.bone].bind_world;
        p+=w.transform_point(m.center_local)*m.mass;total+=m.mass;
    }
    return total>0?root_matrix().transform_point(p/total):m_root_position;
}
static float cross_xz(Vec3 a,Vec3 b,Vec3 c){return (b.x-a.x)*(c.z-a.z)-(b.z-a.z)*(c.x-a.x);}
static void make_hull(std::vector<Vec3>& pts) {
    for(auto& p:pts)p.y=0;
    std::sort(pts.begin(),pts.end(),[](Vec3 a,Vec3 b){return a.x<b.x||(a.x==b.x&&a.z<b.z);});
    pts.erase(std::unique(pts.begin(),pts.end(),[](Vec3 a,Vec3 b){return a.x==b.x&&a.z==b.z;}),pts.end());
    if(pts.size()<3)return;
    std::vector<Vec3> h;h.reserve(pts.size()*2);
    for(auto p:pts){while(h.size()>=2&&cross_xz(h[h.size()-2],h.back(),p)<=0)h.pop_back();h.push_back(p);}
    size_t lower=h.size();
    for(size_t i=pts.size()-1;i-->0;){auto p=pts[i];while(h.size()>lower&&cross_xz(h[h.size()-2],h.back(),p)<=0)h.pop_back();h.push_back(p);}
    h.pop_back();pts.swap(h);
}
static Vec3 nearest_support(const std::vector<Vec3>& h,Vec3 p) {
    p.y=0;if(h.empty())return p;if(h.size()==1)return h[0];
    bool inside=h.size()>2;Vec3 best=h[0];float cost=1e30f;
    for(size_t i=0;i<h.size();++i){Vec3 a=h[i],b=h[(i+1)%h.size()],d=b-a;
        if(cross_xz(a,b,p)<0)inside=false;
        Vec3 q=a+d*saturate(dot(p-a,d)/std::max(1e-12f,length_sq(d)));
        float e=length_sq(q-p);if(e<cost){cost=e;best=q;}}
    return inside?p:best;
}
static float support_margin(const std::vector<Vec3>& h,Vec3 p) {
    p.y=0;if(h.empty())return 0;
    Vec3 q=nearest_support(h,p);float d=distance(p,q);if(d>1e-6f)return -d;
    if(h.size()<3)return 0;
    float margin=1e30f;for(size_t i=0;i<h.size();++i)margin=std::min(margin,cross_xz(h[i],h[(i+1)%h.size()],p)/std::max(1e-8f,distance(h[i],h[(i+1)%h.size()])));
    return std::max(0.f,margin);
}
static void add_sole_points(std::vector<Vec3>& out,const Locomotion::Leg& l,Vec3 eff,Quat rot,Vec3 local_eff,Foot_Phase phase) {
    auto edge=[&](Vec3 local){for(float sign:{-1.f,1.f})out.push_back(eff+rot.rotate(local-local_eff+l.sole_side_local*sign));};
    if(phase==Foot_Phase::Flat||phase==Foot_Phase::Heel_Contact)edge(l.heel_local);
    if(phase==Foot_Phase::Flat||phase==Foot_Phase::Toe_Off)edge(l.toe_local);
}
void Locomotion::finish_balance(Character& c,float dt) {
    auto& value_b=m_balance_state;
    if(!balance.enabled || !gait.enabled){value_b={};m_have_balance_history=false;return;}
    value_b.total_mass=c.total_mass();value_b.valid=value_b.total_mass>0 && std::isfinite(value_b.total_mass);
    value_b.center_of_mass_world=c.center_of_mass_world();
    if(!m_have_balance_history || c.m_teleported)value_b.velocity_world={};
    else if(dt>1e-6f)value_b.velocity_world=lerp(value_b.velocity_world,(value_b.center_of_mass_world-m_previous_center_of_mass)/dt,1-std::exp(-12*dt));
    if(dt>1e-6f || !m_have_balance_history || c.m_teleported)m_previous_center_of_mass=value_b.center_of_mass_world;
    m_have_balance_history=true;
    value_b.actual_hull.clear(); value_b.support_weights.assign(m_legs.size(),0);
    float surface_y=0,weight_sum=0;int count=0;
    if(enabled&&gait.grounded&&c.m_ground&&params.weight>0)for(size_t i=0;i<m_legs.size();++i){
        const auto& l=m_legs[i];const auto& f=l.contact;
        if(!l.articulated_foot||!f.valid)continue;
        const auto& ch=c.m_chains[l.chain];float tol=std::max(0.f,balance.contact_tolerance)*ch.reach;
        if(f.pivot_error>tol)continue;
        std::vector<Vec3> points;add_sole_points(points,l,f.actual_world,f.actual_rotation_world,ch.effector,f.phase);
        Vec3 center{};int accepted=0;
        for(auto p:points){auto g=c.m_ground->sample(p.x,p.z,c.m_root_position.y,params.ground_max_up*ch.reach,params.ground_max_down*ch.reach);
            if(g.hit&&std::fabs(p.y-g.y)<=tol){value_b.actual_hull.push_back(p);surface_y+=g.y;++count;center+=p;++accepted;}}
        if(accepted){center=center/float(accepted);Vec3 delta=center-value_b.center_of_mass_world;delta.y=0;
            value_b.support_weights[i]=1/std::max(.02f*ch.reach,length(delta));weight_sum+=value_b.support_weights[i];}
    }
    make_hull(value_b.actual_hull);value_b.has_support=!value_b.actual_hull.empty();
    if(weight_sum>0)for(auto& w:value_b.support_weights)w/=weight_sum;
    value_b.capture_point_world=value_b.center_of_mass_world;
    if(value_b.has_support){float h=std::max(.01f,value_b.center_of_mass_world.y-surface_y/count);float t=std::sqrt(h/std::max(.01f,balance.gravity));
        Vec3 v=value_b.velocity_world;v.y=0;value_b.capture_point_world+=v*t;value_b.capture_point_world.y=surface_y/count;}
    value_b.margin=value_b.has_support?support_margin(value_b.actual_hull,value_b.capture_point_world):0;
    value_b.stable=value_b.valid&&value_b.has_support&&value_b.margin>=-1e-5f;
}

void Locomotion::clear_recovery() {
    m_recovery_state = {};
    m_recovery_cue = {};
    m_recovery_wait = 0;
    m_recovery_crouch = m_recovery_crouch_target = 0;
    m_recovery_was_outside = false;
}

bool Locomotion::request_recovery(Vec3 cue) {
    if (!enabled || !recovery.enabled || !gait.enabled || !gait.grounded ||
        !balance.enabled || params.weight <= 0 || !m_was_active ||
        !std::isfinite(cue.x) || !std::isfinite(cue.z)) return false;
    bool has_foot = std::any_of(m_legs.begin(), m_legs.end(), [](const Leg& l){return l.articulated_foot;});
    cue.y=0;
    cue.x=clampf(cue.x,-1e5f,1e5f);cue.z=clampf(cue.z,-1e5f,1e5f);
    if(!has_foot || length_sq(cue)<1e-10f) return false;
    // Цель уже начатого шага в воздухе не меняем. Следующий толчок может
    // запросить ещё один шаг после завершения текущего.
    if(m_recovery_state.phase==Recovery_Phase::Stepping) return false;
    float reach=0;
    for(const auto& l:m_legs)reach+=l.len_max;
    reach/=m_legs.size();
    float cap=clampf(recovery.max_cue_speed,.1f,12.f)*reach;
    m_recovery_cue+=cue;
    float mag=length(m_recovery_cue);
    if(mag>cap)m_recovery_cue*=cap/mag;
    m_recovery_wait=clampf(recovery.search_time,.05f,1.f);
    m_recovery_state={};
    m_recovery_state.phase=Recovery_Phase::Seeking;
    m_recovery_was_outside=false;
    return true;
}

float Locomotion::rnd() {
    seed = seed * 1664525u + 1013904223u;
    return (float)(seed >> 8) * (1.0f / 16777216.0f);
}

float Locomotion::swing_progress(int i) const {
    if (i < 0 || i >= (int)m_legs.size() || !m_legs[i].swinging) return 0.0f;
    const Leg& l = m_legs[i];
    float dx = l.swing_to.x - l.pos.x, dz = l.swing_to.z - l.pos.z;
    return saturate(1.0f - std::sqrt(dx * dx + dz * dz) / l.swing_dist0);
}

int Locomotion::find_leg(std::string_view name) const {
    for (size_t i = 0; i < m_legs.size(); ++i)
        if (m_legs[i].name == name) return (int)i;
    return -1;
}

static float move_toward(float current, float goal, float max_step) {
    float d = goal - current;
    return std::fabs(d) <= max_step ? goal : current + (d > 0 ? max_step : -max_step);
}

void Locomotion::update(Character& character, float dt) {
    if (m_legs.empty()) return;
    const I_Ground* ground = character.m_ground;
    const Mat4 model_to_world = character.root_matrix();
    const Mat4 world_to_model = model_to_world.affine_inverse();
    const Vec3 root_position = character.m_root_position;
    const Locomotion_Params& settings = params;
    const bool active = enabled && ground != nullptr && settings.weight > 0.0f && (!gait.enabled || gait.grounded);
    const bool reactivated = active && !m_was_active;
    m_was_active = active;
    const int leg_count = (int)m_legs.size();
    const bool use_gait = gait.enabled;
    const bool gait_changed = use_gait != m_gait_was_enabled;
    m_gait_was_enabled = use_gait;
    const bool use_balance=balance.enabled && use_gait;
    const bool balance_changed=use_balance!=m_balance_was_enabled;
    m_balance_was_enabled=use_balance;

    // --- вертикальный «щелчок» корня (воксельная физика подбрасывает сущность на ступеньку сразу) ---
    float root_step = m_have_previous_position && !character.m_teleported && !(use_gait && reactivated) ? root_position.y - m_previous_root_position.y : 0.0f;
    if (settings.absorb_root_step && std::fabs(root_step) > settings.root_step_threshold) m_body_height_offset -= root_step;

    // --- скорость корня (в плоскости XZ) ---
    if (!m_have_previous_position || character.m_teleported || (use_gait && reactivated)) {
        m_root_velocity = {};
        m_root_speed = 0;
        m_have_previous_position = true;
    } else if (dt > 1e-6f) {
        Vec3 v = (root_position - m_previous_root_position) / dt;
        v.y = 0;
        float k = 1.0f - std::exp(-20.0f * dt);
        m_root_velocity = lerp(m_root_velocity, v, k);
        m_root_speed = length(m_root_velocity);
    }
    m_previous_root_position = root_position;

    auto foot_height = [&](const Leg& leg) { return sole_height(character, leg, use_balance); };
    auto leg_reach = [&](const Leg& leg) { return std::max(character.m_chains[leg.chain].reach, 0.05f); };
    auto sample_ground = [&](const Leg& leg, float x, float z) -> Ground_Sample {
        float r = leg_reach(leg);
        return ground->sample(x, z, root_position.y, settings.ground_max_up * r, settings.ground_max_down * r);
    };
    auto home_world = [&](const Leg& leg) { return model_to_world.transform_point(leg.home_model); };
    auto has_articulated_gait = [&](const Leg& leg) { return use_gait && leg.articulated_foot; };
    auto flat_foot_rotation = [&](const Leg& leg, Ground_Sample g, float yaw) {
        Vec3 n = g.hit ? normalize(g.normal) : Vec3{0,1,0};
        if (!std::isfinite(n.x)||!std::isfinite(n.y)||!std::isfinite(n.z)||n.y<=0) n={0,1,0};
        float a=std::acos(clampf(n.y,-1,1));
        Quat q=Quat::from_to({0,1,0},n);
        float cap=clampf(gait.max_slope_deg,0,80)*k_deg2_rad;
        if(a>cap && a>1e-6f) q=slerp(Quat{},q,cap/a);
        return (q*Quat::from_yaw(yaw)*leg.sole_bind).normalized();
    };
    auto yaw_error = [&](const Leg& leg) { return std::fabs(std::remainder(character.m_root_yaw-leg.planted_yaw,2*k_pi))*k_rad2_deg; };
    auto step_threshold = [&](const Leg& leg, bool moving) {
        if(!moving) return leg.params.settle_dist;
        float t=leg.params.trigger_dist;
        return has_articulated_gait(leg) ? clampf(t+std::max(0.f,gait.stride_speed_gain)*m_root_speed,t,t*std::max(1.f,gait.max_stride_scale)) : t;
    };

    // --- (пере)инициализация опорных точек ---
    bool reset_anchors = !active || character.m_teleported || gait_changed || balance_changed || (use_gait && reactivated);
    for (auto& leg : m_legs) {
        if (!reset_anchors && leg.initialized) continue;
        Vec3 h = home_world(leg);
        float gy = root_position.y;
        Ground_Sample g;
        if (ground) {
            g = sample_ground(leg, h.x, h.z);
            if (g.hit) gy = g.y;
        }
        h.y = gy + foot_height(leg);
        leg.planted = leg.current = h;
        leg.swinging = false;
        leg.swing_time = 0;
        leg.pos = h;
        leg.contact = {}; leg.stance_time = std::max(0.f,gait.heel_time);
        leg.planted_yaw = character.m_root_yaw;
        leg.planted_flat = flat_foot_rotation(leg,g,leg.planted_yaw);
        leg.initialized = true;
    }
    if (reset_anchors || !anatomy.enabled) m_anatomy_state = {};
    if (reset_anchors || !balance.enabled || !use_gait) { m_balance_state = {}; m_have_balance_history = false; }
    if(!use_balance || !recovery.enabled || reset_anchors) clear_recovery();
    if (!active) {
        m_body_height_offset = 0;
        m_body_tilt = Quat{};
        return;
    }

    // Проверяем опору по всей подошве на выбранных XZ. Пятка и носок
    // должны опираться на одну локальную поверхность, а не только на центральный столбец.
    auto sample_landing_footprint = [&](const Leg& leg, Vec3& at, Quat& rot, float yaw, std::vector<Vec3>& points) {
        auto g=sample_ground(leg,at.x,at.z);
        if(!g.hit || !std::isfinite(g.y))return false;
        const auto& ch=character.m_chains[leg.chain];
        auto n=normalize(g.normal);
        if(!std::isfinite(n.y) || n.y<std::cos(clampf(gait.max_slope_deg,0,80)*k_deg2_rad))return false;
        rot=flat_foot_rotation(leg,g,yaw);
        at.y=g.y+foot_height(leg);
        points.clear();
        add_sole_points(points,leg,at,rot,ch.effector,Foot_Phase::Flat);
        float tol=.022f*leg_reach(leg);
        for(const auto& p:points){
            auto corner=sample_ground(leg,p.x,p.z);
            if(!corner.hit || !std::isfinite(corner.y) || std::fabs(p.y-corner.y)>tol)return false;
        }
        return true;
    };

    // --- 1. шаги в полёте: только условия, без заранее заданных траекторий ---
    //  • по горизонтали стопа идёт к цели с ограниченной скоростью;
    //  • по вертикали стремится на step_height выше самой высокой точки пути впереди, со скоростью не выше lift_speed;
    //  • под поверхность стопа не может уйти никогда;
    //  • как только горизонтальная цель достигнута и высота совпала с целевой — стопа опорная.
    int swinging = 0;
    std::vector<Vec3> safety_points;
    for (auto& leg : m_legs) {
        if (!leg.swinging) continue;
        leg.swing_time += dt;
        const float fh = foot_height(leg);
        Ground_Sample gt = sample_ground(leg, leg.swing_to.x, leg.swing_to.z);
        if (gt.hit) leg.swing_to.y = gt.y + fh;   // поверхность в цели могла измениться
        int leg_index=int(&leg-m_legs.data());
        if(m_recovery_state.phase==Recovery_Phase::Stepping && m_recovery_state.leg==leg_index) {
            Vec3 goal=leg.swing_to;Quat rot;
            if(leg.swing_time<=std::max(.12f,leg.params.max_swing_time) && sample_landing_footprint(leg,goal,rot,leg.swing_to_yaw,safety_points)){
                leg.swing_to=goal;leg.swing_to_flat=rot;m_recovery_state.landing_world=goal;
            } else {
                m_recovery_state.phase=Recovery_Phase::Interrupted;
                Vec3 back=leg.planted;
                if(sample_landing_footprint(leg,back,rot,leg.planted_yaw,safety_points)) {
                    leg.swing_to=back;leg.swing_to_flat=rot;leg.swing_to_yaw=leg.planted_yaw;leg.swing_time=0;
                    gt=sample_ground(leg,back.x,back.z);
                } else {
                    leg.swinging=false;leg.planted=leg.current=leg.pos;
                    leg.stance_time=std::max(0.f,gait.heel_time);
                    continue;
                }
            }
        }

        float dx = leg.swing_to.x - leg.pos.x, dz = leg.swing_to.z - leg.pos.z;
        float dh = std::sqrt(dx * dx + dz * dz);
        float hv = std::max(leg.params.foot_speed, leg.params.foot_speed_mul * m_root_speed) * leg.speed_mul;
        float step = hv * dt;
        Vec3 dir = dh > 1e-6f ? Vec3{dx / dh, 0, dz / dh} : Vec3{};
        if (dh <= step) { leg.pos.x = leg.swing_to.x; leg.pos.z = leg.swing_to.z; dh = 0; }
        else { leg.pos.x += dir.x * step; leg.pos.z += dir.z * step; dh -= step; }

        // самая высокая поверхность на ближайшем участке пути (сейчас и на look_ahead вперёд)
        float ahead = std::min(leg.params.look_ahead, dh);
        float top = -1e30f;
        for (float a : {0.0f, 0.5f * ahead, ahead}) {
            Ground_Sample g = sample_ground(leg, leg.pos.x + dir.x * a, leg.pos.z + dir.z * a);
            if (g.hit) top = std::max(top, g.y);
        }
        if (gt.hit && dh <= ahead + 1e-4f) top = std::max(top, gt.y);
        // опускаться начинаем, когда осталось не больше land_dist, или раньше — если иначе по высоте не успеть
        float land_d = std::max(leg.params.land_dist, (leg.pos.y - leg.swing_to.y) / std::max(leg.params.lift_speed, 1e-3f) * hv);
        bool landing = dh <= land_d;
        float target_height = landing ? leg.swing_to.y : (top > -1e29f ? top + fh + settings.clearance + leg.params.step_height : leg.pos.y);
        if (!landing) target_height = std::max(target_height, leg.swing_to.y);
        leg.pos.y = move_toward(leg.pos.y, target_height, leg.params.lift_speed * dt);
        // жёсткое правило: не ниже поверхности под стопой и чуть впереди
        float floor_y = -1e30f;
        for (float a : {0.0f, std::min(ahead, 0.25f)}) {
            Ground_Sample g = sample_ground(leg, leg.pos.x + dir.x * a, leg.pos.z + dir.z * a);
            if (g.hit) floor_y = std::max(floor_y, g.y + fh + (landing ? 0.0f : settings.clearance));
        }
        if (floor_y > -1e29f) leg.pos.y = std::max(leg.pos.y, floor_y);

        bool done = dh <= 1e-5f && std::fabs(leg.pos.y - leg.swing_to.y) <= 1e-4f;
        if (has_articulated_gait(leg) && !gt.hit && (done || leg.swing_time >= leg.params.max_swing_time)) {
            // Пропавший блок не является опорой. Если можно, возвращаем стопу к последней опоре.
            Ground_Sample old = sample_ground(leg,leg.planted.x,leg.planted.z);
            if(old.hit) {
                leg.swing_to=leg.planted; leg.swing_to.y=old.y+fh;
                leg.swing_to_flat=leg.planted_flat; leg.swing_to_yaw=leg.planted_yaw;
                leg.swing_time=0;
                leg.swing_dist0=std::max(.001f,length(Vec3{leg.swing_to.x-leg.pos.x,0,leg.swing_to.z-leg.pos.z}));
            }
            if(old.hit) { leg.current=leg.pos; ++swinging; }
            else { // Обе опоры исчезли: освобождаем возможность шага для другой ноги.
                leg.swinging=false; leg.planted=leg.current=leg.pos;
                leg.planted_flat=leg.swing_to_flat; leg.planted_yaw=leg.swing_to_yaw;
                leg.stance_time=std::max(0.f,gait.heel_time);
            }
        } else if (done || (!has_articulated_gait(leg) && leg.swing_time >= leg.params.max_swing_time)) {
            leg.swinging = false;
            leg.planted = leg.swing_to;
            leg.current = leg.planted;
            if(has_articulated_gait(leg)) { leg.planted_flat=leg.swing_to_flat; leg.planted_yaw=leg.swing_to_yaw; leg.stance_time=0; }
            ++leg.steps_done;
            if(m_recovery_state.phase==Recovery_Phase::Stepping && m_recovery_state.leg==leg_index)
                m_recovery_state.phase=Recovery_Phase::Landed; // Достигнута цель шага; устойчивость тела этим не доказана.
        } else {
            leg.current = leg.pos;
            ++swinging;
        }
    }

    // --- 2. решаем, какие ноги начинают шаг ---
    const bool moving = m_root_speed > 0.05f;
    const Vec3 move_direction = moving ? m_root_velocity / m_root_speed : Vec3{};
    const int max_swing = settings.max_swinging > 0 ? settings.max_swinging : std::max(1, leg_count / 2);

    if (m_recovery_state.phase==Recovery_Phase::Seeking && dt>0.f) {
        // Предыдущая измеренная поза остаётся основой. Ограничиваем сигнал толчка,
        // а не фактическую игровую скорость. Воздушную опору не выдумываем.
        auto& rec=m_recovery_state;
        const auto& value_b=m_balance_state;
        m_recovery_wait-=dt;
        if(value_b.has_support && value_b.valid && swinging==0){
            float reach=0,surface=0,weight=0;
            for(int i=0;i<leg_count;++i) {
                reach+=leg_reach(m_legs[i]);
                if(i<(int)value_b.support_weights.size()){
                    float w=value_b.support_weights[i];weight+=w;
                    surface+=m_legs[i].contact.actual_pivot_world.y*w;
                }
            }
            reach/=leg_count;
            float h=std::max(.01f,value_b.center_of_mass_world.y-(weight>0?surface/weight:root_position.y));
            Vec3 v=m_root_velocity+m_recovery_cue;
            rec.capture_world=value_b.center_of_mass_world+v*std::sqrt(h/std::max(.01f,balance.gravity));
            rec.capture_world.y=weight>0?surface/weight:root_position.y;
            float margin_now=support_margin(value_b.actual_hull,rec.capture_world);
            // Отклонение от опоры после толчка, а не обычное решение сделать шаг.
            if(margin_now>=-std::max(0.f,recovery.min_outside)*reach){
                rec.phase=m_recovery_was_outside?Recovery_Phase::No_Foothold:Recovery_Phase::Idle;
                m_recovery_cue={};
            } else {
                m_recovery_was_outside=true;
                rec.before_margin=rec.landing_margin=margin_now;
                Vec3 dir=rec.capture_world-nearest_support(value_b.actual_hull,rec.capture_world);
                dir.y=0;dir=normalize(dir);
                Vec3 side={-dir.z,0,dir.x};
                float best_score=-1e30f, chosen_drop=0.f;
                int chosen=-1;
                Vec3 chosen_target;Quat chosen_rotation;
                std::vector<Vec3> sole,base_hull,trial;
                auto too_close = [&](int index,Vec3 foot, const Leg& leg) {
                    Vec3 model=world_to_model.transform_point(foot);
                    // Удерживаем левую и правую стопы по своим сторонам линии опоры,
                    // чтобы компенсирующий шаг не скрещивал ноги.
                    for(int k=0;k<leg_count;++k){
                        const auto& other=m_legs[k];
                        if(k==index || other.swinging || !other.contact.valid)continue;
                        float diff=leg.home_model.x-other.home_model.x;
                        if(std::fabs(diff)>.01f*reach) {
                            float step_diff=model.x-world_to_model.transform_point(other.planted).x;
                            float spacing=length(leg.sole_side_local)+length(other.sole_side_local);
                            if(step_diff*(diff>0?1.f:-1.f)<.85f*spacing)return true;
                        }
                    }
                    return false;
                };
                for(int i=0;i<leg_count;++i){
                    const auto& leg=m_legs[i]; if(!has_articulated_gait(leg))continue;
                    base_hull.clear();
                    for(int k=0;k<leg_count;++k) {
                        if(k==i || k>=(int)value_b.support_weights.size() || value_b.support_weights[k]<=0)continue;
                        const auto& hold=m_legs[k]; const auto& f=hold.contact;
                        // Проверяем опору заново после изменения блоков: контур из диагностики
                        // был рассчитан на прошлом обновлении и мог устареть.
                        if(sample_ground(hold,hold.planted.x,hold.planted.z).hit)
                            add_sole_points(base_hull,hold,f.actual_world,f.actual_rotation_world,character.m_chains[hold.chain].effector,f.phase);
                    }
                    if(base_hull.empty())continue;
                    Vec3 home=home_world(leg);
                    Vec3 hip=model_to_world.transform_point(leg.hip_model+Vec3{0,m_body_height_offset*settings.weight,0});
                    // Поиск ограничен: проверяем несколько расстояний в направлении шага
                    // и небольшие смещения поперёк.
                    for(float stride:{.095f,.13f,.22f,.33f,.46f,.60f,.72f})
                    for(float across:{0.f,-.095f,.095f,-.19f,.19f}){
                        Vec3 at=home+(dir*stride+side*across)*leg_reach(leg);
                        Quat rotation;
                        if(!sample_landing_footprint(leg,at,rotation,character.m_root_yaw,sole))continue;
                        Vec3 delta=at-leg.planted;delta.y=0;
                        if(length(delta)<.09f*reach || too_close(i,at,leg))continue;
                        float len=.98f*leg.len_max;
                        Vec3 rel=hip-at;
                        float room=len*len-rel.x*rel.x-rel.z*rel.z;
                        if(room<=0)continue;
                        float max_vertical=std::sqrt(room);
                        if(rel.y < -max_vertical)continue;
                        float drop=std::max(0.f,rel.y-max_vertical);
                        float cap=settings.adjust_body?clampf(recovery.max_crouch,0,.2f)*reach:0.f;
                        if(drop>cap)continue;
                        trial=base_hull;
                        trial.insert(trial.end(),sole.begin(),sole.end());
                        make_hull(trial);
                        float margin=support_margin(trial,rec.capture_world);
                        if(margin-rec.before_margin<std::max(0.f,recovery.min_progress)*reach)continue;
                        // Если проекция тела уже помещается в опоре, отдаём предпочтение
                        // короткому шагу, чтобы не растягивать стойку без необходимости.
                        float score=std::min(margin,.025f*reach)-.055f*length(delta)-.18f*drop;
                        if(score<=best_score)continue;
                        best_score=score;chosen=i;chosen_target=at;chosen_rotation=rotation;chosen_drop=drop;
                        rec.landing_margin=margin;
                    }
                }
                if(chosen>=0){
                    auto& leg=m_legs[chosen];
                    leg.swing_from=leg.planted;leg.pos=leg.planted;leg.swing_to=chosen_target;
                    leg.swing_from_flat=leg.planted_flat;leg.swing_to_flat=chosen_rotation;leg.swing_to_yaw=character.m_root_yaw;
                    leg.swing_from_pitch=leg.contact.pitch_deg;leg.swing_time=0;
                    Vec3 d=chosen_target-leg.planted;d.y=0;
                    leg.swing_dist0=std::max(.001f,length(d));
                    leg.speed_mul=clampf(recovery.touchdown_speed,1.f,2.f);
                    leg.swinging=true;++swinging;
                    rec.phase=Recovery_Phase::Stepping;rec.leg=chosen;rec.landing_world=chosen_target;
                    m_recovery_crouch_target=chosen_drop>.0001f ?
                        std::min(chosen_drop+.02f*reach,clampf(recovery.max_crouch,0,.2f)*reach) : 0.f;
                    m_recovery_cue={};
                }
            }
        }
        if(rec.phase==Recovery_Phase::Seeking){
            m_recovery_cue*=std::exp2(-dt/clampf(recovery.cue_half_life,.05f,2.f));
            if(m_recovery_wait<=0){rec.phase=Recovery_Phase::No_Foothold;m_recovery_cue={};}
        }
    }

    struct Cand { int i; float need; bool emergency; };
    std::vector<Cand> cands;
    for (int i = 0; i < leg_count; ++i) {
        Leg& leg = m_legs[i];
        if (leg.swinging) continue;
        // Опорная нога следует за изменениями поверхности под ней (сломали блок и т.п.).
        Ground_Sample g = sample_ground(leg, leg.planted.x, leg.planted.z);
        if (g.hit) leg.planted.y = g.y + foot_height(leg);
        if(has_articulated_gait(leg)) {
            leg.stance_time+=dt;
            if(g.hit) leg.planted_flat=flat_foot_rotation(leg,g,leg.planted_yaw);
        }
        leg.current = leg.planted;

        Vec3 home = home_world(leg);
        float dx = leg.planted.x - home.x, dz = leg.planted.z - home.z;
        float dxz = std::sqrt(dx * dx + dz * dz);
        float trig = step_threshold(leg,moving);
        Vec3 hip_world = model_to_world.transform_point(leg.hip_model + Vec3{0, m_body_height_offset, 0});
        float reach3 = distance(hip_world, leg.planted + Vec3{0, 0, 0});
        bool emergency = dxz > trig * 3.0f + 0.05f * leg_reach(leg) || reach3 > leg.len_max * 1.05f;
        // Нога тянется и по горизонтали, и по вертикали: начинаем шаг заранее, пока не упёрлись в предел длины.
        float need = dxz / std::max(trig, 1e-4f);
        if (dxz > (has_articulated_gait(leg)? .75f : .25f) * trig) need = std::max(need, reach3 / std::max(leg.len_max * 0.95f, 1e-4f));   // не шагаем «на месте» из-за одной растяжки
        if(has_articulated_gait(leg)) need=std::max(need,yaw_error(leg)/std::max(1.f,gait.turn_step_deg));
        if (!(has_articulated_gait(leg)&&(reactivated || (g.hit && leg.stance_time<std::max(0.f,gait.heel_time)))) && (need > 1.0f || emergency || (has_articulated_gait(leg)&&!g.hit))) cands.push_back({i, need, emergency});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.need > b.need; });

    for (const Cand& cd : cands) {
        Leg& leg = m_legs[cd.i];
        bool allowed = swinging < max_swing && m_recovery_state.phase!=Recovery_Phase::Stepping;
        if (allowed && settings.mode == Gait_Mode::Alternating) {
            for (const Leg& o : m_legs)
                if (o.swinging && o.params.group != leg.params.group) { allowed = false; break; }
        }
        if (!allowed && (has_articulated_gait(leg) || !cd.emergency)) continue;

        float trig = step_threshold(leg,moving);
        float hv = std::max(leg.params.foot_speed, leg.params.foot_speed_mul * m_root_speed);
        Vec3 home = home_world(leg);
        Vec3 target = home;
        if (moving) {
            float est = std::sqrt((home.x - leg.planted.x) * (home.x - leg.planted.x) + (home.z - leg.planted.z) * (home.z - leg.planted.z)) / hv;
            target += m_root_velocity * est + move_direction * (trig * leg.params.overshoot);
        }
        Ground_Sample g = sample_ground(leg, target.x, target.z);
        target.y = (g.hit ? g.y : root_position.y) + foot_height(leg);
        {   // условие досягаемости: к моменту приземления бедро будет примерно там же, где «дом» — цель не дальше длины ноги
            Vec3 hip_now = model_to_world.transform_point(leg.hip_model + Vec3{0, m_body_height_offset, 0});
            Vec3 hip_soon = hip_now;
            if (moving) {
                float est = std::sqrt((home.x - leg.planted.x) * (home.x - leg.planted.x) + (home.z - leg.planted.z) * (home.z - leg.planted.z)) / hv;
                hip_soon += m_root_velocity * est;
            }
            float vy = hip_soon.y - target.y;
            float hmax = std::sqrt(std::max(0.0f, (0.93f * leg.len_max) * (0.93f * leg.len_max) - vy * vy));
            float ox = target.x - hip_soon.x, oz = target.z - hip_soon.z, od = std::sqrt(ox * ox + oz * oz);
            if (od > hmax && od > 1e-6f) { target.x = hip_soon.x + ox / od * hmax; target.z = hip_soon.z + oz / od * hmax; }
        }

        if(has_articulated_gait(leg)) {
            // Ограничение по длине ноги может перенести цель на соседний столбец блоков.
            g=sample_ground(leg,target.x,target.z);
            if(!g.hit) continue;
            // Перестановка стопы на том же месте не считается новым шагом.
            Vec3 delta=target-leg.planted; delta.y=0;
            if(length(delta)<.12f*leg_reach(leg) && yaw_error(leg)<std::max(1.f,gait.turn_step_deg)
                && sample_ground(leg,leg.planted.x,leg.planted.z).hit && std::fabs(g.y+foot_height(leg)-leg.planted.y)<.02f*leg_reach(leg)) continue;
            target.y=g.y+foot_height(leg);
            leg.swing_from_flat=leg.planted_flat;
            leg.swing_to_flat=flat_foot_rotation(leg,g,character.m_root_yaw);
            leg.swing_to_yaw=character.m_root_yaw;
            leg.swing_from_pitch=leg.contact.pitch_deg;
        }
        leg.swing_from = leg.planted;
        leg.swing_to = target;
        leg.pos = leg.planted;
        leg.swing_dist0 = std::max(1e-3f, std::sqrt((target.x - leg.planted.x) * (target.x - leg.planted.x) + (target.z - leg.planted.z) * (target.z - leg.planted.z)));
        leg.swing_time = 0;
        leg.speed_mul = 1.0f + (rnd() * 2.0f - 1.0f) * leg.params.speed_jitter;
        leg.swinging = true;
        ++swinging;
    }

    // Сначала ставим корпус, затем решаем IK ног. Позднее смещение таза сломало бы опору.
    fit_body_to_ground(character, model_to_world, root_position, moving, use_gait, use_balance, dt);
    update_support_shift(character, *ground, world_to_model, dt);
    if (settings.adjust_body) character.apply_body_offset(m_body_height_offset * settings.weight, slerp(Quat{}, m_body_tilt, settings.weight), m_anatomy_state.body_shift_model*settings.weight);
    apply_gait_counter_rotation(character);

    auto foot_goal = [&](Leg& leg) {
        const Ground_Sample support = sample_ground(leg, leg.planted.x, leg.planted.z);
        update_foot_goal(character, leg, support, home_world(leg), step_threshold(leg, moving),
                         moving, move_direction, use_balance);
    };
    if (balance.enabled && use_gait) {
        auto& value_b=m_balance_state;
        value_b.planned_hull.clear();
        float reach=0;
        for(auto& leg:m_legs) {
            reach+=leg_reach(leg);
            if(!has_articulated_gait(leg) || leg.swinging) continue;
            foot_goal(leg);
            if(leg.contact.valid) add_sole_points(value_b.planned_hull,leg,leg.contact.target_world,leg.contact.target_rotation_world,character.m_chains[leg.chain].effector,leg.contact.phase);
        }
        reach/=leg_count;
        make_hull(value_b.planned_hull);
        Vec3 com=character.center_of_mass_world();
        Vec3 predicted=com+m_root_velocity*clampf(balance.prediction_time,0,.4f);
        Vec3 goal{};
        if(!value_b.planned_hull.empty()) {
            value_b.planned_margin=support_margin(value_b.planned_hull,predicted);
            Vec3 delta=nearest_support(value_b.planned_hull,predicted)-Vec3{predicted.x,0,predicted.z};
            goal=world_to_model.transform_dir(delta)*clampf(balance.gain,0,1);
        } else value_b.planned_margin=0;
        float cap=std::max(0.f,balance.max_shift)*reach;
        if(length(goal)>cap) goal=normalize(goal)*cap;
        float w=std::max(0.f,balance.frequency)*2*k_pi;
        Vec3 x=value_b.correction_model-goal, v=value_b.correction_velocity_model, j=v+x*w;
        float e=std::exp(-w*dt);
        Vec3 next=goal+(x+j*dt)*e;
        Vec3 step=next-value_b.correction_model;
        float max_step=std::max(0.f,balance.max_speed)*reach*dt;
        value_b.correction_velocity_model=(v-j*(w*dt))*e;
        if(length(step)>max_step) {step=normalize(step)*max_step; value_b.correction_velocity_model=dt>0?step/dt:Vec3{};}
        value_b.correction_model+=step;
        if(!settings.adjust_body || m_body_bone<0 || value_b.planned_hull.empty()) {
            value_b.correction_model={}; value_b.correction_velocity_model={};
        } else character.apply_body_offset(0,{},value_b.correction_model*settings.weight);
    }

    // --- 4. IK ног ---
    for (auto& leg : m_legs) {
        if (leg.swinging) {   // цель летящей стопы должна лежать в достижимом кольце вокруг бедра
            Vec3 hip_world = anatomy.enabled ? model_to_world.transform_point(character.m_model_matrices[character.m_chains[leg.chain].bones.front()].translation()) : model_to_world.transform_point(leg.hip_model + Vec3{0, m_body_height_offset * settings.weight, 0});
            Vec3 d = leg.current - hip_world;
            float len = length(d), max_leg_length = leg.len_max * 0.98f, min_leg_length = leg.len_min * 1.02f;
            if (len > max_leg_length) leg.current = hip_world + d * (max_leg_length / len);
            else if (len < min_leg_length && len > 1e-5f) leg.current = hip_world + d * (min_leg_length / len);
        }
        const IK_Chain& ch = character.m_chains[leg.chain];
        if(has_articulated_gait(leg)) {
            foot_goal(leg);
            auto& f=leg.contact;
            Quat rot=f.target_rotation_world;
            float pitch=f.pitch_deg;
            Vec3 pivot=pitch>0?leg.toe_local:leg.heel_local;
            Quat model_rotation=(Quat::from_yaw(-character.m_root_yaw)*rot).normalized();
            Vec3 target=world_to_model.transform_point(f.target_world);
            solve_ik(character.m_skeleton,character.m_final_pose,character.m_model_matrices,ch,target,settings.weight,&character.m_limits,&model_rotation);
            if(f.valid && settings.weight>.999f) {
                // Ограниченное уточнение поворотов: учитываем оба края подошвы, но активный
                // край важнее. Каждая проба соблюдает пределы суставов.
                refine_sole_contact(character, leg, ch, world_to_model, target, model_rotation, pitch, pivot);
            }
        } else {
            leg.contact={};
            solve_ik(character.m_skeleton, character.m_final_pose, character.m_model_matrices, ch, world_to_model.transform_point(leg.current), settings.weight, &character.m_limits);
        }
    }
}

float Locomotion::sole_height(const Character& character, const Leg& leg, bool use_balance) const {
    const float mesh_offset = use_balance && leg.articulated_foot ? leg.sole_bind_height : 0.0f;
    return character.m_chains[leg.chain].foot_height - mesh_offset;
}

void Locomotion::fit_body_to_ground(Character& character, const Mat4& model_to_world,
                                    Vec3 root_position, bool moving, bool use_gait, bool use_balance, float dt) {
    const int leg_count = (int)m_legs.size();
    const auto& settings = params;
    // Стопа в переносе влияет на плавный наклон, но не ограничивает высоту жёстко.
    Quat target_tilt{};
    float target_height_offset = 0, min_body_height = -1e30f, max_body_height = 1e30f;
    if (settings.adjust_body && m_body_bone >= 0) {
        float average_ground_height = 0, min_reachable_height = -1e30f, max_reachable_height = 1e30f, soft_max_height = 1e30f;
        float mx = 0, mz = 0, mh = 0;
        std::vector<float> relative_heights(leg_count);
        std::vector<Vec3> projected_feet(leg_count);   // непрерывная позиция стопы на поверхности: в полёте — плавный переход from→to без дуги
        for (int i = 0; i < leg_count; ++i) {
            const Leg& leg = m_legs[i];
            projected_feet[i] = leg.swinging ? lerp(leg.swing_from, leg.swing_to, swing_progress(i)) : leg.planted;   // от старта к цели без дуги
        }
        for (int i = 0; i < leg_count; ++i) {
            const Leg& leg = m_legs[i];
            Vec3 foot = projected_feet[i];
            relative_heights[i] = foot.y - sole_height(character, leg, use_balance) - root_position.y;   // высота поверхности под ногой относительно корня
            average_ground_height += relative_heights[i];
            mx += leg.home_model.x;
            mz += leg.home_model.z;
            mh += relative_heights[i];
        }
        average_ground_height /= leg_count;
        mx /= leg_count; mz /= leg_count; mh /= leg_count;
        float sxx = 0, szz = 0, sxh = 0, szh = 0;
        for (int i = 0; i < leg_count; ++i) {
            const Leg& leg = m_legs[i];
            Vec3 foot = projected_feet[i];
            const float relative_sole_height = foot.y - root_position.y;
            Vec3 hip_world = model_to_world.transform_point(leg.hip_model);
            float horizontal_distance_squared = (hip_world.x - foot.x) * (hip_world.x - foot.x) + (hip_world.z - foot.z) * (hip_world.z - foot.z);
            float max_leg_height = std::sqrt(std::max(0.0f, (leg.len_max * 0.98f) * (leg.len_max * 0.98f) - horizontal_distance_squared));
            float soft_leg_height = std::sqrt(std::max(0.0f, (leg.len_max * ((use_gait && leg.articulated_foot)? .96f : .90f)) * (leg.len_max * ((use_gait && leg.articulated_foot)? .96f : .90f)) - horizontal_distance_squared));   // цель тела — заранее, до жёсткого предела
            float min_leg_height = std::sqrt(std::max(0.0f, (leg.len_min * 1.02f) * (leg.len_min * 1.02f) - horizontal_distance_squared));
            min_leg_height = std::max(min_leg_height, 0.15f * leg.len_min);
            if (!leg.swinging) {   // жёсткие границы — только от опорных ног; летящая нога подстраивается проекцией
                min_reachable_height = std::max(min_reachable_height, relative_sole_height + min_leg_height - leg.hip_model.y);
                max_reachable_height = std::min(max_reachable_height, relative_sole_height + max_leg_height - leg.hip_model.y);
                soft_max_height = std::min(soft_max_height, relative_sole_height + soft_leg_height - leg.hip_model.y);
            }
            float ex = leg.home_model.x - mx, ez = leg.home_model.z - mz, eh = relative_heights[i] - mh;
            sxx += ex * ex; szz += ez * ez; sxh += ex * eh; szh += ez * eh;
        }
        float average_leg_length = 0;
        for (const auto& leg : m_legs) average_leg_length += leg.len_max;
        average_leg_length /= leg_count;
        float desired_height = average_ground_height - (moving ? settings.crouch * average_leg_length * (use_gait ? clampf(gait.crouch_scale,0,2) : 1.f) : 0.0f);
        target_height_offset = min_reachable_height <= max_reachable_height ? clampf(desired_height, min_reachable_height, std::max(min_reachable_height, std::min(max_reachable_height, soft_max_height))) : 0.5f * (min_reachable_height + max_reachable_height);
        min_body_height = min_reachable_height;
        max_body_height = max_reachable_height;
        if (settings.tilt) {
            float slope_x = sxx > 1e-4f ? sxh / sxx : 0.0f;
            float slope_z = szz > 1e-4f ? szh / szz : 0.0f;
            float max_tilt = settings.max_tilt_deg * k_deg2_rad;
            float roll = clampf(std::atan(slope_x) * settings.tilt_weight, -max_tilt, max_tilt);
            float pitch = clampf(-std::atan(slope_z) * settings.tilt_weight, -max_tilt, max_tilt);
            target_tilt = (Quat::from_axis_angle({0, 0, 1}, roll) * Quat::from_axis_angle({1, 0, 0}, pitch)).normalized();
        }
    }
    if(m_recovery_state.phase!=Recovery_Phase::Stepping)m_recovery_crouch_target=0;
    if(settings.adjust_body && (m_recovery_crouch>0 || m_recovery_crouch_target>0)){
        m_recovery_crouch=lerp(m_recovery_crouch,m_recovery_crouch_target,1.f-std::exp(-16.f*dt));
        if(m_recovery_crouch<1e-5f)m_recovery_crouch=0;
        target_height_offset-=m_recovery_crouch;
    }else m_recovery_crouch=0;
    // тело движется к цели с ограниченной скоростью; досягаемость ног — жёсткое ограничение
    m_body_height_offset = move_toward(m_body_height_offset, target_height_offset, settings.body_max_speed * dt);
    if (min_body_height <= max_body_height) m_body_height_offset = clampf(m_body_height_offset, min_body_height, max_body_height);
    {
        float angle = 2.0f * std::acos(std::min(1.0f, std::fabs(dot(m_body_tilt, target_tilt)))) * k_rad2_deg;
        float max_step = settings.tilt_max_speed_deg * dt;
        m_body_tilt = angle <= max_step ? target_tilt : slerp(m_body_tilt, target_tilt, max_step / angle);
    }
}

void Locomotion::update_support_shift(Character& character, const I_Ground& ground,
                                      const Mat4& world_to_model, float dt) {
    const int leg_count = (int)m_legs.size();
    if (anatomy.enabled) {
        // Опора вычисляется только по неподвижным ногам с реальной поверхностью.
        auto& state = m_anatomy_state;
        state.support_count = 0; state.support_center_world = {};
        Vec3 neutral_center{}; float mean_reach = 0; float stride = 0;
        for (const auto& leg : m_legs) {
            const float leg_reach = std::max(character.m_chains[leg.chain].reach, 0.05f);
            mean_reach += leg_reach;
            neutral_center += leg.home_model;
            if (!leg.swinging && ground.sample(leg.planted.x, leg.planted.z, character.m_root_position.y,
                    params.ground_max_up * leg_reach, params.ground_max_down * leg_reach).hit) {
                state.support_center_world += leg.planted; ++state.support_count;
            }
            if (leg.swinging) stride += (leg.params.group % 2 == 0 ? 1.0f : -1.0f)*std::sin(k_pi*swing_progress(int(&leg-m_legs.data())));
        }
        mean_reach /= leg_count; neutral_center = neutral_center/float(leg_count);
        Vec3 target_shift{};
        if (state.support_count) {
            state.support_center_world = state.support_center_world/float(state.support_count);
            target_shift = world_to_model.transform_point(state.support_center_world)-neutral_center; target_shift.y = 0;
            target_shift *= clampf(anatomy.support_shift,0,1);
            float max_shift = std::max(0.0f,anatomy.max_shift)*mean_reach;
            float target_length = length(target_shift); if (target_length > max_shift && target_length > 1e-6f) target_shift *= max_shift/target_length;
        }
        // Аналитическое решение критически затухающей пружины (не зависит от частоты кадров при постоянной цели).
        float angular_frequency = std::max(0.0f,anatomy.shift_frequency)*2*k_pi;
        float decay = std::exp(-angular_frequency*dt);
        Vec3 shift_error = state.body_shift_model-target_shift, previous_velocity = state.shift_velocity_model;
        Vec3 spring_term = previous_velocity+shift_error*angular_frequency;
        Vec3 next_shift = target_shift+(shift_error+spring_term*dt)*decay;
        Vec3 step = next_shift-state.body_shift_model;
        float max_step = std::max(0.0f,anatomy.max_shift_speed)*mean_reach*dt;
        float step_length = length(step);
        state.shift_velocity_model = (previous_velocity-spring_term*(angular_frequency*dt))*decay;
        if (step_length > max_step && step_length > 1e-8f) {
            step *= max_step/step_length;
            state.shift_velocity_model = dt > 0 ? step/dt : Vec3{};
        }
        state.body_shift_model += step;
        state.stride = lerp(state.stride,clampf(stride,-1,1),1-std::exp(-12*dt));
    }
}

void Locomotion::apply_gait_counter_rotation(Character& character) {
    if (anatomy.enabled) {
        auto rotate_local = [&](int bone_index, Vec3 axis, float degrees) {
            if (bone_index < 0) return;
            auto& bone_transform = character.m_final_pose.local[bone_index];
            bone_transform.r = (bone_transform.r*Quat::from_axis_angle(axis,degrees*k_deg2_rad*params.weight)).normalized();
            clamp_bone_limits(character.m_limits[bone_index],character.m_skeleton.bones[bone_index].bind,bone_transform);
            update_world_from(character.m_skeleton,character.m_final_pose,character.m_model_matrices,bone_index);
        };
        int torso_bone = character.m_skeleton.find("Torso");
        // Не накладывать походку на грудную клетку во время активного ручного IK.
        bool has_active_hand_target = false;
        for (const auto& chain : character.m_chains) if (!chain.is_leg && chain.weight > 0.01f) has_active_hand_target = true;
        if (!has_active_hand_target) {
            int chest_bone = character.m_skeleton.find("Chest"), spine_bone = character.m_skeleton.find("Spine");
            float counter_yaw = -m_anatomy_state.stride*anatomy.counter_yaw_deg;
            if (chest_bone >= 0 && spine_bone >= 0) {
                rotate_local(spine_bone,{0,1,0},counter_yaw*.30f);
                rotate_local(torso_bone,{0,1,0},counter_yaw*.30f);
                rotate_local(chest_bone,{0,1,0},counter_yaw*.40f);
                rotate_local(character.m_skeleton.find("Neck"),{0,1,0},-counter_yaw*.45f);
            } else rotate_local(torso_bone,{0,1,0},counter_yaw);
        }
        for (const auto& chain : character.m_chains) if (!chain.is_leg && chain.weight <= 0.01f && !chain.bones.empty()) {
            const auto name = lower_str(chain.name);
            float sign = has(name,"left") ? 1.0f : (has(name,"right") ? -1.0f : 0.0f);
            rotate_local(chain.bones.front(),{1,0,0},sign*m_anatomy_state.stride*anatomy.arm_swing_deg);
        }
    }
}

void Locomotion::update_foot_goal(const Character& character, Leg& leg, Ground_Sample ground_sample,
                                  Vec3 home_world, float step_trigger, bool moving,
                                  Vec3 move_direction, bool use_balance) {
    // Фаза определяет край подошвы, который остаётся на земле при вращении стопы.
    const auto& chain=character.m_chains[leg.chain];
    auto& contact=leg.contact;
    contact.valid=!leg.swinging && ground_sample.hit;
    Quat flat_rotation=leg.planted_flat;
    float pitch=0;
    if(leg.swinging) {
        float blend=smoothstep01(swing_progress(int(&leg-m_legs.data())));
        flat_rotation=slerp(leg.swing_from_flat,leg.swing_to_flat,blend);
        pitch=lerp(leg.swing_from_pitch,-clampf(gait.heel_deg,0,40),blend);
        contact.phase=Foot_Phase::Swing;
    } else if(!ground_sample.hit) contact.phase=Foot_Phase::Unsupported;
    else if(leg.stance_time < std::max(.001f,gait.heel_time)) {
        pitch=-clampf(gait.heel_deg,0,40)*(1-smoothstep01(leg.stance_time/std::max(.001f,gait.heel_time)));
        contact.phase=Foot_Phase::Heel_Contact;
    } else {
        Vec3 home_offset=home_world-leg.planted; home_offset.y=0;
        float need=0;
        // Перекатываем стопу только при движении вперёд, не боком и не назад.
        Vec3 forward=flat_rotation.rotate(leg.sole_bind.conjugate().rotate({0,0,1}));
        need=std::max(0.f,dot(home_offset,forward))/std::max(.001f,step_trigger);
        float start=clampf(gait.toe_start,0,.95f);
        float blend=smoothstep01((need-start)/(1-start));
        pitch=moving ? clampf(gait.toe_deg,0,45)*blend*std::max(0.f,dot(move_direction,forward)) : 0;
        if(pitch<=.01f) pitch=0;
        contact.phase=pitch>0 ? Foot_Phase::Toe_Off : Foot_Phase::Flat;
    }
    if(use_balance) {
        // Длинная жёсткая воксельная стопа требует меньшего угла, чем гибкая человеческая.
        float sole_length=distance(leg.heel_local,leg.toe_local);
        float pitch_cap=std::asin(clampf(balance.max_sole_lift*chain.reach/std::max(sole_length,1e-6f),0,1))*k_rad2_deg;
        pitch=clampf(pitch,-pitch_cap,pitch_cap);
        if(std::fabs(pitch)<.01f && contact.valid) {pitch=0; contact.phase=Foot_Phase::Flat;}
    }
    Vec3 axis=leg.sole_bind.conjugate().rotate({1,0,0});
    Quat ankle_rotation=(flat_rotation*Quat::from_axis_angle(axis,pitch*k_deg2_rad)).normalized();
    Vec3 pivot=pitch>0 ? leg.toe_local : leg.heel_local;
    // При вращении голеностопа сохраняем положение активного края подошвы.
    Vec3 effector_to_pivot=pivot-chain.effector;
    contact.pivot_world=leg.current+flat_rotation.rotate(effector_to_pivot);
    contact.target_world=contact.pivot_world-ankle_rotation.rotate(effector_to_pivot);
    contact.target_rotation_world=ankle_rotation; contact.pitch_deg=pitch;
}

void Locomotion::refine_sole_contact(Character& character, const Leg& leg, const IK_Chain& chain,
                                      const Mat4& world_to_model, Vec3 target, Quat model_rotation,
                                      float pitch, Vec3 pivot) {
    const auto& contact = leg.contact;
    const int foot_bone=chain.bones.back();
    const Vec3 pivot_target=world_to_model.transform_point(contact.pivot_world);
    const Vec3 other_endpoint=pitch>0?leg.heel_local:leg.toe_local;
    const Vec3 other_target=target+model_rotation.rotate(other_endpoint-chain.effector);
    auto measure_error=[&]() {
        return length_sq(character.m_model_matrices[foot_bone].transform_point(pivot)-pivot_target)
             + .6f*length_sq(character.m_model_matrices[foot_bone].transform_point(other_endpoint)-other_target);
    };
    float best_error=measure_error();
    if(best_error>chain.reach*chain.reach*.0001f) for(int pass=0;pass<std::clamp(gait.refinement_passes,0,4);++pass) {
        float degrees=12.f/std::pow(2.f,float(pass));
        for(int joint_index=0;joint_index<3;++joint_index) {
            int bone_index=chain.bones[joint_index];
            for(Vec3 axis:{Vec3{1,0,0},Vec3{0,1,0},Vec3{0,0,1}}) {
                Transform original_transform=character.m_final_pose.local[bone_index], best_transform=original_transform;
                for(float sign:{-1.f,1.f}) {
                    auto trial=original_transform;
                    trial.r=(original_transform.r*Quat::from_axis_angle(axis,sign*degrees*k_deg2_rad)).normalized();
                    clamp_bone_limits(character.m_limits[bone_index],character.m_skeleton.bones[bone_index].bind,trial);
                    character.m_final_pose.local[bone_index]=trial;
                    update_world_from(character.m_skeleton,character.m_final_pose,character.m_model_matrices,bone_index);
                    float error=measure_error(); if(error<best_error) {best_error=error;best_transform=trial;}
                }
                character.m_final_pose.local[bone_index]=best_transform;
                update_world_from(character.m_skeleton,character.m_final_pose,character.m_model_matrices,bone_index);
            }
        }
    }
}

}   // namespace oa
