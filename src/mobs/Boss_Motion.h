#pragma once

#include "Opti_Anim.hpp"
#include "mobs/Mob_Model.h"
#include <algorithm>
#include <limits>
#include <array>
#include <string_view>
#include <unordered_map>
#include <type_traits>

// Адаптер не загружает GLB повторно: индексы костей и ключи берём из уже
// проверенного Mob_Model. Рендер сохраняет свою иерархию и inverse bind.
class Boss_Motion_Rig {
public:
    explicit Boss_Motion_Rig(const Mob_Model& model) {
        for (const Mob_Bone& bone : model.get_bones()) {
            skeleton.bones.push_back({bone.name, bone.parent_index,
                {vector_of(bone.bind_translation), quaternion_of(bone.bind_rotation),
                 vector_of(bone.bind_scale)}, {}});
        }
        skeleton.rebuild();
        pelvis = skeleton.find("Pelvis");
        back = skeleton.find("Spine_Lumbar");
        chest = skeleton.find("Chest");
        if (chest < 0) chest = skeleton.find("Torso");
        cape = skeleton.find("Cloth_Cape_Upper");
        hem = skeleton.find("Cloth_Cape_Hem");
        left_coat = skeleton.find("Cloth_Left_Hem");
        right_coat = skeleton.find("Cloth_Right_Hem");
        coat = skeleton.find("Cloth_Sun_Coat_and_Locks");
        const int axe = skeleton.find("Prop_Axe");
        // Названия в GLB исторические: определяем свободную руку по тому,
        // в чьей цепочке на самом деле находится хват топора.
        if (axe >= 0) {
            const int left = skeleton.find("Left_Arm");
            const int right = skeleton.find("Right_Arm");
            if (left >= 0 && skeleton.is_descendant(axe, left)) {
                guard_shoulder = right;
                guard_clavicle = skeleton.find("Right_Arm_Clavicle");
            } else if (right >= 0 && skeleton.is_descendant(axe, right)) {
                guard_shoulder = left;
                guard_clavicle = skeleton.find("Left_Arm_Clavicle");
            }
        }
        left_forearm = skeleton.find("Left_Forearm");
        right_forearm = skeleton.find("Right_Forearm");
        for (std::size_t i = 0; i < legs.size(); ++i) {
            const std::string side = i ? "Right" : "Left";
            const int thigh = skeleton.find(side + "_Leg");
            const int shin = skeleton.find(side + "_Leg_Shin");
            const int foot = skeleton.find(side + "_Foot");
            if (thigh < 0 || shin < 0 || foot < 0) continue;
            // Цель цепочки — голеностоп. Саму стопу доворачиваем отдельно:
            // так ботинок не повторяет наклон голени при переносе веса.
            legs[i].chain.bones = {thigh, shin};
            legs[i].chain.effector = skeleton.bones[foot].bind.t;
            legs[i].chain.pole = {0, 0, 1};
            legs[i].foot = foot;
        }
        if (guard_shoulder >= 0) {
            // Ботинки фаз отличаются толщиной, особенно шерстяная фаза.
            // Привязываем цель к вершинам подошвы, а не к высоте голеностопа.
            for (const auto& vertex : model.get_cpu_vertices()) {
                int dominant = 0;
                for (int i = 1; i < 4; ++i)
                    if (vertex.joint_weights[i] > vertex.joint_weights[dominant]) dominant = i;
                const int joint = vertex.joint_indices[dominant];
                if (joint < 0 || joint >= skeleton.size()) continue;
                for (std::size_t i = 0; i < legs.size(); ++i) {
                    const int foot = legs[i].foot;
                    if (foot < 0 || !skeleton.is_descendant(joint, foot)) continue;
                    const auto local = model.get_bones()[foot].inverse_bind_matrix *
                        glm::vec4(vertex.position, 1.f);
                    const auto point = skeleton.bones[foot].bind_world.rotation().rotate({local.x, local.y, local.z});
                    sole_offsets[i] = std::min(sole_offsets[i], point.y);
                }
            }
        }
    }

    const oa::Clip& converted(const Animation_Clip& source) {
        if (const auto it = clips.find(&source); it != clips.end()) return it->second;
        oa::Clip clip{source.name, source.duration, {}};
        for (const auto& channel : source.channels) {
            append_keys(clip, channel.bone_index, oa::k_translation, channel.translation_keys);
            append_keys(clip, channel.bone_index, oa::k_rotation, channel.rotation_keys);
            append_keys(clip, channel.bone_index, oa::k_scale, channel.scale_keys);
        }
        return clips.emplace(&source, std::move(clip)).first->second;
    }

    void sample(const Animation_Clip& source, float time, oa::Pose& pose) {
        thread_local std::vector<uint8_t> touched;
        pose.reset_to(skeleton);
        touched.assign(pose.local.size(), 0);
        // Наследуем формат и интерполяцию ключей OptiAnim, время оставляем
        // игровое: от этого же времени ИИ открывает окна попаданий.
        const oa::Animator sampler;
        sampler.sample_clip(converted(source), time, pose, touched);
    }

    std::array<glm::vec3, 2> knight_foot_probes(float scale, float width) const {
        std::array<glm::vec3, 2> result{};
        for (std::size_t i = 0; i < legs.size(); ++i) {
            if (legs[i].foot < 0) continue;
            const auto ankle = skeleton.bones[legs[i].foot].bind_world.translation();
            // Щуп стоит в середине подошвы, чуть впереди голеностопа.
            result[i] = {ankle.x * scale * width, 0.f, (ankle.z + .09f) * scale};
        }
        return result;
    }

    void animate_knight_stance(oa::Pose& pose, const Animation_Clip& idle,
                               std::array<float, 2> ground, float width, float scale, float model_floor, float weight) {
        if (pelvis < 0 || scale <= .01f || weight <= .001f) return;
        if (!rest_ready) {
            oa::Pose neutral;
            sample(idle, 0.f, neutral);
            std::vector<oa::Mat4> neutral_world;
            oa::compute_world(skeleton, neutral, neutral_world);
            for (std::size_t i = 0; i < legs.size(); ++i)
                if (legs[i].foot >= 0) rest_ankles[i] = neutral_world[legs[i].foot].translation();
            rest_ready = true;
        }
        auto resolved = pose;
        const float lowest = std::min({0.f, ground[0] / scale, ground[1] / scale});
        // Для дальнего нижнего блока таз опускается. Нога на верхнем блоке
        // сгибается сильнее, не вытягивая соседнюю за предел длины костей.
        resolved.local[pelvis].t.y += std::clamp(lowest * 1.04f, -.61f, 0.f) - .025f;
        resolved.local[pelvis].t.x += std::clamp((ground[1] - ground[0]) * .06f, -.075f, .075f);
        thread_local std::vector<oa::Mat4> world;
        oa::compute_world(skeleton, resolved, world);
        for (std::size_t i = 0; i < legs.size(); ++i) {
            const auto& [chain, foot] = legs[i];
            if (foot < 0) continue;
            auto target = rest_ankles[i];
            target.x *= width;
            if (std::isfinite(model_floor) && std::isfinite(sole_offsets[i]))
                target.y = model_floor - sole_offsets[i];
            target.y += ground[i] / scale;
            oa::solve_ik(skeleton, resolved, world, chain, target, 1.f);
            const int parent = skeleton.bones[foot].parent;
            if (parent >= 0) resolved.local[foot].r = world[parent].rotation().conjugate() *
                skeleton.bones[foot].bind_world.rotation();
        }
        for (std::size_t i = 0; i < pose.local.size(); ++i)
            pose.local[i] = oa::blend(pose.local[i], resolved.local[i], weight);
    }

    void animate_stride(oa::Pose& pose, float cycle, float speed, float direction,
                        float lateral, float scale, std::array<float, 2> ground) const {
        if (speed < .04f || !(scale > .01f)) return;
        const float weight = std::clamp(speed / 2.f, 0.f, 1.f);
        // За 61% цикла персонаж проходит ровно длину опорной части шага.
        const float stride = std::clamp(.61f * std::max(1.3f, scale * 1.12f) / scale, .32f, .82f);
        const float sway = std::sin(cycle * 2.f * oa::k_pi);
        const float lower_support = std::min({0.f, ground[0], ground[1]}) / scale;
        if (pelvis >= 0) {
            // Чуть подсаживаем корпус, оставляя коленям запас на разгибание.
            pose.local[pelvis].t.y = skeleton.bones[pelvis].bind.t.y + weight * (-.09f + .023f * std::abs(sway) + std::clamp(lower_support, -.53f, 0.f));
            pose.local[pelvis].t.x += weight * sway * .025f;
        }
        lean(pose, back, {0.f, -5.f * sway * weight, 2.f * sway * weight});
        lean(pose, chest, {-5.f * direction * weight, 8.f * sway * weight, -2.f * sway * weight});
        thread_local std::vector<oa::Mat4> world;
        oa::compute_world(skeleton, pose, world);
        for (std::size_t i = 0; i < legs.size(); ++i) {
            const auto& [chain, foot] = legs[i];
            if (foot < 0) continue;
            const float phase = std::fmod(cycle + .5f * static_cast<float>(i), 1.f);
            // Пока нога опорная, она едет назад относительно таза, а не
            // относительно мира. В фазе переноса поднимаем её синусом.
            const bool planted = phase < .61f;
            const float transfer = planted ? 0.f : (phase - .61f) / .39f;
            const float along = planted ? .5f - phase / .61f : -.5f + oa::smoothstep01(transfer);
            auto target = skeleton.bones[foot].bind_world.translation();
            target.z += along * stride * direction;
            target.x += along * stride * lateral;
            target.y += std::clamp(ground[i] / scale, -.56f, .22f)
                + (planted ? 0.f : std::sin(oa::k_pi * transfer) * .21f * weight);
            oa::solve_ik(skeleton, pose, world, chain, target, weight);
            const int parent = skeleton.bones[foot].parent;
            if (parent >= 0) {
                const auto level = world[parent].rotation().conjugate() * skeleton.bones[foot].bind_world.rotation();
                pose.local[foot].r = oa::slerp(pose.local[foot].r, level, weight);
            }
        }
    }

    void guard_knight_free_arm(oa::Pose& pose, const Animation_Clip& idle, std::string_view clip) {
        if (clip != "Attack_Slash" && clip != "Attack_Double" && clip != "Attack_Rage" &&
            clip != "Attack_Slam" && clip != "Spin") return;
        if (guard_shoulder < 0 || pelvis < 0) return;

        // Клип замаха двигал обе руки, а довесок торса усиливал зеркальность.
        // Возвращаем свободной руке защитную стойку относительно таза;
        // цепочка хвата топора остаётся на прежних ключах.
        thread_local oa::Pose guard;
        thread_local std::vector<oa::Mat4> guard_world, current_world;
        sample(idle, 0.f, guard);
        oa::compute_world(skeleton, guard, guard_world);
        for (int joint : skeleton.order) {
            if (joint == guard_clavicle || skeleton.is_descendant(joint, guard_shoulder))
                pose.local[joint] = guard.local[joint];
        }
        oa::compute_world(skeleton, pose, current_world);
        const int parent = skeleton.bones[guard_shoulder].parent;
        if (parent >= 0) {
            const auto relative = guard_world[pelvis].rotation().conjugate() * guard_world[guard_shoulder].rotation();
            pose.local[guard_shoulder].r = (current_world[parent].rotation().conjugate() *
                current_world[pelvis].rotation() * relative).normalized();
        }
    }

    void animate_knight_jump(oa::Pose& pose, float compression, float tuck) const {
        if (pelvis < 0) return;
        const float bend = std::clamp(compression, 0.f, 1.f);
        const float knees_up = std::clamp(tuck, 0.f, 1.f);
        thread_local std::vector<oa::Mat4> world;
        oa::compute_world(skeleton, pose, world);
        std::array<oa::Vec3, 2> ankles{};
        for (std::size_t i = 0; i < legs.size(); ++i)
            if (legs[i].foot >= 0) ankles[i] = world[legs[i].foot].translation();
        pose.local[pelvis].t.y -= .31f * bend;
        // Наклон только вперёд, без крена и поворота бёдер из старого клипа.
        lean(pose, back, {12.f * bend + 3.f * knees_up, 0.f, 0.f});
        lean(pose, chest, {8.f * bend, 0.f, 0.f});
        oa::compute_world(skeleton, pose, world);
        for (std::size_t i = 0; i < legs.size(); ++i) {
            const auto& [chain, foot] = legs[i];
            if (foot < 0) continue;
            const auto target = ankles[i] + oa::Vec3{0.f, .23f * knees_up, .15f * knees_up};
            oa::solve_ik(skeleton, pose, world, chain, target, 1.f);
            const int parent = skeleton.bones[foot].parent;
            if (parent >= 0) pose.local[foot].r = world[parent].rotation().conjugate() *
                skeleton.bones[foot].bind_world.rotation();
        }
    }

    void animate_knight_windup(oa::Pose& pose, std::string_view clip, float time) const {
        float end = 0.f;
        oa::Vec3 twist;
        if (clip == "Attack_Slash") {end = .21f; twist = {-5.f, -17.f, 4.f};}
        else if (clip == "Attack_Double") {end = .20f; twist = {-4.f, 15.f, -4.f};}
        else if (clip == "Attack_Rage") {end = .43f; twist = {-13.f, -17.f, 5.f};}
        if (!(time > 0.f && time < end)) return;
        // Отдельно разворачиваем грудь и поясницу на замахе, оставляя
        // стойку ног. К началу контакта полностью возвращаем ключи клипа.
        const float load = std::sin(oa::k_pi * time / end);
        lean(pose, back, twist * (.36f * load));
        lean(pose, chest, twist * (.64f * load));
    }

    void animate_flight(oa::Pose& pose, Boss_Motion_Profile type, std::string_view clip,
                        float time, float duration) const {
        if (!(duration > 0.f)) return;
        const float phase = 2.f * oa::k_pi * time / duration;
        const float wave = std::sin(phase);
        const bool moon = type == Boss_Motion_Profile::Moon;
        if (clip == "Moon_Idle" || clip == "Sun_Idle" || clip == "Moon_Swoop") {
            // У Луны спокойная осанка, у Солнца более собранная. Наклон
            // добавляется позвоночнику, а не поворачивает ноги вместе с ним.
            const float rest_pitch = clip == "Moon_Swoop" ? 9.f : moon ? 0.f : -3.f;
            lean(pose, chest, {rest_pitch + (moon ? 2.5f : 4.f) * wave,
                               (moon ? 3.f : 5.f) * wave, 2.f * std::cos(phase)});
        }
        if (clip == "Moon_Cast") {
            // Развести локти в начале жеста; в момент выпуска оставить
            // исходную ориентацию ладоней и направление лунных клинков.
            const float prepare = time < duration * .65f
                ? std::sin(oa::k_pi * time / (duration * .65f)) : 0.f;
            lean(pose, left_forearm, {-17.f * prepare, -7.f * prepare, 9.f * prepare});
            lean(pose, right_forearm, {-21.f * prepare, 7.f * prepare, -9.f * prepare});
        }
        if (clip == "Sun_Palm_Lance" || clip == "Sun_Twin_Seal" || clip == "Sun_Halo_Sweep") {
            // У призванных рук своя физическая траектория. Здесь движение
            // корпуса и пальцев самой принцессы читабельно показывает приказ.
            const float gesture = std::sin(phase * .5f);
            const float turn = clip == "Sun_Twin_Seal" ? 0.f : clip == "Sun_Halo_Sweep" ? 15.f : -13.f;
            lean(pose, chest, {-9.f * gesture, turn * gesture, 0.f});
            lean(pose, left_forearm, {-12.f * gesture, -9.f * gesture, 5.f * gesture});
            lean(pose, right_forearm, {-17.f * gesture, 12.f * gesture, -5.f * gesture});
        }
        if (moon) {
            lean(pose, cape, {5.f + 6.f * wave, 0.f, 2.f * wave});
            lean(pose, hem, {7.f * std::sin(phase - .8f), 2.f * wave, 3.f * wave});
        } else {
            lean(pose, coat, {4.f * wave, 0.f, 0.f});
            lean(pose, left_coat, {6.f * std::sin(phase - .6f), 0.f, -4.f * wave});
            lean(pose, right_coat, {6.f * std::sin(phase + .6f), 0.f, 4.f * wave});
        }
    }

private:
    oa::Skeleton skeleton;
    std::unordered_map<const Animation_Clip*, oa::Clip> clips;
    struct Leg {
        oa::IK_Chain chain;
        int foot = -1;
    };
    std::array<Leg, 2> legs;
    std::array<oa::Vec3, 2> rest_ankles{};
    std::array<float, 2> sole_offsets{std::numeric_limits<float>::infinity(),
                                     std::numeric_limits<float>::infinity()};
    bool rest_ready = false;
    int pelvis = -1, back = -1, chest = -1, cape = -1, hem = -1;
    int left_coat = -1, right_coat = -1, coat = -1;
    int left_forearm = -1, right_forearm = -1, guard_clavicle = -1, guard_shoulder = -1;

    static oa::Vec3 vector_of(glm::vec3 value) { return {value.x, value.y, value.z}; }
    static oa::Quat quaternion_of(glm::quat value) { return {value.x, value.y, value.z, value.w}; }
    static void lean(oa::Pose& pose, int joint, oa::Vec3 degrees) {
        if (joint >= 0) pose.local[joint].r = (pose.local[joint].r * oa::from_euler_xyz_deg(degrees)).normalized();
    }
    template<class T>
    static void append_keys(oa::Clip& clip, int bone, oa::Component component,
                            const std::vector<Anim_Key<T>>& keys) {
        if (keys.empty()) return;
        oa::Channel output;
        output.bone = bone;
        output.path = component;
        for (const auto& key : keys) {
            output.times.push_back(key.time);
            output.values.insert(output.values.end(), {key.value.x, key.value.y, key.value.z});
            if constexpr (std::is_same_v<T, glm::quat>) output.values.push_back(key.value.w);
        }
        clip.channels.push_back(std::move(output));
    }
};
