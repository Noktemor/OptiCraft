#include "mobs/Mob.h"
#include <glm/gtc/type_ptr.hpp>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>

namespace {
constexpr glm::mat4 identity{1.f};

glm::mat4 joint_at(const Mob& mob, const char* name) {
    const int index = mob.bone_index(name);
    assert(index >= 0);
    glm::mat4 result;
    assert(mob.sample_joint_transforms(std::span{&index, 1}, mob.animation_time(),
           mob.get_position(), mob.get_yaw_degrees(), std::span{&result, 1}));
    return result;
}

float gap(const glm::mat4& a, const glm::mat4& b) {
    float value = 0.f;
    for (int c = 0; c < 4; ++c) {
        for (int row = 0; row < 4; ++row) {
            assert(std::isfinite(a[c][row]) && std::isfinite(b[c][row]));
            value = std::max(value, std::abs(a[c][row] - b[c][row]));
        }
    }
    return value;
}

void check_shared_pose(const Mob& mob, const char* joint_name) {
    Shader shader;
    const int index = mob.bone_index(joint_name);
    assert(index >= 0);
    Mob::GL_Draw gl;
    OptiCraft::Vulkan::EntityDraw vk;
    int gl_draws = 0, vk_draws = 0;
    {
        Mob::GL_Entity_Sink sink = [&](auto&& draw) {gl = std::move(draw); ++gl_draws;};
        Mob::Scoped_GL_Entity_Sink capture(sink);
        mob.render(shader, identity, identity, 1.f);
    }
    {
        Mob::EntitySink sink = [&](auto&& draw) {vk = std::move(draw); ++vk_draws;};
        Mob::ScopedEntitySink capture(sink);
        mob.render(shader, identity, identity, 1.f);
    }
    assert(gl_draws > 0 && vk_draws > 0 && gl.has_skin && vk.pose.options[0] > 0.f);
    assert(gl.animation && vk.animation);
    assert(gl.animation->joints.size() == vk.animation->joints.size());
    assert(gap(gl.bones[index], glm::make_mat4(vk.pose.bones[index].data())) < .00002f);
    const auto& inverse_bind = mob.model_asset()->get_bones()[index].inverse_bind_matrix;
    assert(gap(gl.transform * gl.bones[index] * glm::inverse(inverse_bind),
               joint_at(mob, joint_name)) < .00004f);
}

void knight() {
    for (const char* phase : {"Armor", "Cracked", "Fur"}) {
        Mob mob;
        assert(mob.load("assets/mobs/knight.glb", phase));
        mob.set_scale(2.5f);
        mob.enable_boss_motion(Boss_Motion_Profile::Knight);
        mob.play_animation("Idle");
        mob.seek_animation(.2f);
        const auto before = joint_at(mob, "Prop_Axe");
        mob.play_animation("Walk");
        assert(gap(before, joint_at(mob, "Prop_Axe")) < .00005f);
        constexpr float dt = .025f;
        for (int i = 0; i < 40; ++i) {
            const glm::vec3 displacement(0.f, 0.f, .125f);
            mob.advance_boss_stride(dt, displacement, {0.f, .16f});
            mob.update(dt);
            check_shared_pose(mob, "Left_Foot");
        }
        const auto walking_foot = joint_at(mob, "Left_Foot");
        Mob raw;
        assert(raw.load("assets/mobs/knight.glb", phase));
        raw.set_scale(2.5f);
        raw.play_animation("Walk");
        raw.seek_animation(mob.animation_time());
        assert(gap(walking_foot, joint_at(raw, "Left_Foot")) > .05f);
        mob.play_animation("Attack_Slash", false);
        raw.play_animation("Attack_Slash", false);
        const auto arm_in_pelvis = [&] {
            return glm::inverse(joint_at(mob, "Pelvis")) * joint_at(mob, "Right_Arm");
        };
        mob.seek_animation(.085f);
        const auto guard_a = arm_in_pelvis();
        const auto axe_a = joint_at(mob, "Prop_Axe");
        mob.seek_animation(.23f);
        const auto guard_b = arm_in_pelvis();
        const auto axe_b = joint_at(mob, "Prop_Axe");
        constexpr float epsilon = .0001f;
        for (int column = 0; column < 3; ++column)
            assert(glm::distance(glm::normalize(glm::vec3(guard_a[column])),
                                 glm::normalize(glm::vec3(guard_b[column]))) < epsilon);
        assert(gap(axe_a, axe_b) > .08f);
        mob.seek_animation(.105f);
        raw.seek_animation(.105f);
        assert(gap(joint_at(mob, "Prop_Axe"), joint_at(raw, "Prop_Axe")) > .05f);
        for (float time : {.27f, .37f, .54f}) {
            mob.seek_animation(time);
            raw.seek_animation(time);
            // Переход завершается до удара: в активном окне траектория лезвия прежняя.
            assert(gap(joint_at(mob, "Prop_Axe"), joint_at(raw, "Prop_Axe")) < .0002f);
            check_shared_pose(mob, "Prop_Axe");
        }
        mob.disable_boss_motion();
        mob.play_animation("Death_Kneel", false);
        raw.play_animation("Death_Kneel", false);
        mob.seek_animation(.5f);
        raw.seek_animation(.5f);
        assert(gap(joint_at(mob, "Head"), joint_at(raw, "Head")) < .00001f);
    }
}

void filter_edge_flicker() {
    Mob normal, noise;
    for (Mob* mob : {&normal,&noise}) {
        assert(mob->load("assets/mobs/knight.glb", "Armor"));
        mob->set_scale(2.12f);
        mob->enable_boss_motion(Boss_Motion_Profile::Knight);
        mob->play_animation("Idle");
        mob->play_animation("Walk");
    }
    float peak = 0.f;
    for (int tick=0;tick<32;++tick) {
        const glm::vec3 travel(0.f,0.f,.22f);
        normal.advance_boss_stride(.05f,travel,{0.f,0.f});
        // Щуп на ребре то видит нижний блок, то возвращает верхний.
        noise.advance_boss_stride(.05f,travel,{tick%2 ? -1.f : 0.f,0.f});
        for (Mob* mob : {&normal,&noise}) mob->update(.05f);
        const float a=joint_at(normal,"Pelvis")[3].y, b=joint_at(noise,"Pelvis")[3].y;
        peak=std::max(peak,std::abs(a-b));
    }
    std::cout<<"Подёргивание таза от одиночных чтений края: "<<peak<<" блока.\n";
    assert(peak < .04f);

    // Настоящий перепад держится несколько тактов и всё-таки меняет позу.
    for (int tick=0;tick<10;++tick) {
        normal.advance_boss_stride(.05f,{0.f,0.f,.22f},{0.f,0.f});
        noise.advance_boss_stride(.05f,{0.f,0.f,.22f},{-1.f,0.f});
        for (Mob* mob : {&normal,&noise}) mob->update(.05f);
    }
    assert(joint_at(normal,"Pelvis")[3].y-joint_at(noise,"Pelvis")[3].y > .55f);
}

void princess(Boss_Motion_Profile profile, const char* path, const char* variant,
              const char* idle, const char* attack, const char* clothing, const char* contact) {
    Mob mob, raw;
    assert(mob.load(path, variant) && raw.load(path, variant));
    mob.enable_boss_motion(profile);
    for (Mob* sample : {&mob, &raw}) {
        sample->set_position({3.f, 5.f, -12.f});
        sample->set_yaw_degrees(81.f);
        sample->set_roll_degrees(12.f);
        sample->play_animation(idle);
        sample->seek_animation(.5f);
    }
    assert(gap(joint_at(mob, clothing), joint_at(raw, clothing)) > .025f);
    const auto before = joint_at(mob, contact);
    mob.play_animation(attack, false);
    assert(gap(before, joint_at(mob, contact)) < .00005f);
    raw.play_animation(attack, false);
    for (float time : {.24f, .38f, .55f, .73f}) {
        mob.seek_animation(time);
        raw.seek_animation(time);
        check_shared_pose(mob, contact);
        if (profile == Boss_Motion_Profile::Sun)
            assert(gap(joint_at(mob, contact), joint_at(raw, contact)) < .0002f);
    }
    if (profile == Boss_Motion_Profile::Sun) {
        mob.play_animation("Sun_Twin_Seal", false);
        raw.play_animation("Sun_Twin_Seal", false);
        mob.seek_animation(.63f);
        raw.seek_animation(.63f);
        assert(gap(joint_at(mob, "Left_Hand_Wrist"), joint_at(raw, "Left_Hand_Wrist")) > .025f);
        check_shared_pose(mob, "Left_Hand_Wrist");
    }
    if (profile == Boss_Motion_Profile::Moon) {
        mob.seek_animation(.7f);
        raw.seek_animation(.7f);
        assert(gap(joint_at(mob, contact), joint_at(raw, contact)) > .025f);
    }
    mob.disable_boss_motion();
    mob.play_animation(idle);
    raw.play_animation(idle);
    mob.seek_animation(.35f);
    raw.seek_animation(.35f);
    assert(gap(joint_at(mob, clothing), joint_at(raw, clothing)) < .00001f);
}
} // namespace

int main() {
    knight();
    filter_edge_flicker();
    princess(Boss_Motion_Profile::Moon, "assets/mobs/moon_princess.glb", "Princess",
             "Moon_Idle", "Moon_Cast", "Cloth_Cape_Hem", "Right_Hand");
    for (const char* mode : {"Normal", "Fire"})
        princess(Boss_Motion_Profile::Sun, "assets/mobs/sun_princess.glb", mode,
                 "Sun_Idle", "Sun_Rising_Kick", "Cloth_Left_Hem", "Right_Foot_Ankle");
    std::cout << "OptiAnim: 3 фазы рыцаря, Луна, 2 костюма Солнца; позы GL/Vulkan и контактов совпали.\n";
}
