#include "mobs/Celestial_Death.h"
#include "utils/configs/Config_World.h"
#include <cassert>
#include <optional>
#include <iostream>

using namespace Celestial_Death;

// Изолированный стенд последовательности: плоский пол, необязательная
// стена, обычная запись положения и угла вместо GPU/модели.
enum class Boss_Kind { Sun_Princess, Moon_Princess, Other };
struct Chunk_Manager { bool wall = false; };
namespace Mob_Nav { struct System {}; }
namespace Boss_Wave_Effect {
std::optional<float> ground_under(const Chunk_Manager&, glm::vec3 p, float distance) {
    return p.y >= 0.f && p.y <= distance ? std::optional<float>(0.f) : std::nullopt;
}
}
bool body_blocked(const Chunk_Manager& chunks, glm::vec3 p, float, float) {
    return chunks.wall && p.x > 2.f;
}
struct Boss_Player_View { bool alive = true, night = false, allow_solar_blast = true; glm::vec3 position{}; };
struct Boss_Tick_Result { std::optional<Solar_Blast> solar_death_blast; };
struct Mob {
    glm::vec3 position{};
    float pitch = 0.f;
    void set_position(glm::vec3 p) { position = p; }
    float get_yaw_degrees() const { return 0.f; }
    void set_pitch_degrees(float p) { pitch = p; }
    void update(float) {}
};
struct Boss {
    Boss_Kind m_kind;
    glm::vec3 m_position;
    bool m_dying = true;
    float m_death_timer = 0.f, m_death_finish_time = -1.f;
    Mob m_mob;
    Lunar_Fall m_lunar_fall;
    void fly_towards(float, glm::vec3, float, Chunk_Manager*, Mob_Nav::System*) {}
    void face_towards(glm::vec3) {}
    Boss_Tick_Result update_death(float, const Boss_Player_View&, Chunk_Manager*, Mob_Nav::System*);
    Boss_Tick_Result update_solar_death(float, const Boss_Player_View&, Chunk_Manager*, Mob_Nav::System*);
    void update_lunar_death(float, const Chunk_Manager*);
    bool death_loot_ready() const;
    void confirm_solar_blast();
    bool is_removable() const;
    std::optional<Solar_Light> solar_death_light() const;
};
#include "mobs/Boss_Death_Sequence.inc"

int main() {
    assert(std::abs(std::pow(blast_radius(false)/4.f, 3.f)-20.f)<.001f);
    assert(std::abs(std::pow(blast_radius(true)/blast_radius(false), 3.f)-1.5f)<.001f);
    assert(blast_radius(true)<16.f);
    assert(blast_damage(true)>blast_damage(false));
    Chunk_Manager world;
    for (bool night : {false,true}) {
        Boss sun{Boss_Kind::Sun_Princess, {0.f,.24f,0.f}};
        Boss_Player_View player{true,night,false,{12.f,0.f,0.f}};
        float previous_light = 0.f;
        for (int tick=0; tick<50; ++tick) {
            assert(!sun.update_death(.05f,player,&world,nullptr).solar_death_blast);
            const auto light = sun.solar_death_light();
            assert(light && light->intensity>=previous_light);
            previous_light = light->intensity;
        }
        assert(previous_light>6.f && !sun.death_loot_ready());
        assert(std::abs(sun.m_position.x-(12.f-1.15f))<.01f);
        player.allow_solar_blast = true;
        const auto event = sun.update_death(.05f,player,&world,nullptr).solar_death_blast;
        assert(event && event->night==night && event->center.x==10 && !sun.death_loot_ready());
        // Неподтверждённый взрыв не завершает финал и предлагается снова.
        assert(sun.update_death(.05f,player,&world,nullptr).solar_death_blast && !sun.death_loot_ready());
        sun.confirm_solar_blast();
        assert(sun.death_loot_ready());
        for(int tick=0;tick<10;++tick)
            assert(!sun.update_death(.05f,player,&world,nullptr).solar_death_blast);
        assert(sun.is_removable()&&!sun.solar_death_light());
    }
    {
        Boss sun{Boss_Kind::Sun_Princess, {0.f,.24f,0.f}};
        world.wall = true;
        Boss_Player_View player{true,false,true,{12.f,0.f,0.f}};
        for(int tick=0; tick<40;++tick)
            if (sun.update_death(.05f,player,&world,nullptr).solar_death_blast) sun.confirm_solar_blast();
        assert(sun.m_position.x<=2.f && sun.death_loot_ready());
        world.wall = false;
    }

    const Boss_Player_View player;
    for (float height : {.03f, 8.f, 40.f}) {
        Boss moon{Boss_Kind::Moon_Princess, {3.f,height,4.f}};
        bool tilted_in_air = false;
        float previous_angle = 0.f;
        for (int tick=0; tick<300 && !moon.is_removable(); ++tick) {
            assert(!moon.update_death(.05f,player,&world,nullptr).solar_death_blast);
            assert(!moon.solar_death_light() && moon.m_mob.pitch <= previous_angle + .001f);
            previous_angle = moon.m_mob.pitch;
            if (moon.m_position.y > .15f && moon.m_mob.pitch < -5.f &&
                moon.m_death_finish_time < 0.f) tilted_in_air = true;
            if (moon.death_loot_ready()) assert(moon.m_position.y == 0.f && moon.m_mob.pitch == -90.f);
        }
        assert(moon.is_removable());
        if (height > 1.f) assert(tilted_in_air);
    }
    std::cout << "Celestial finale: movement, night energy, light ramp, one-shot budget, lunar descent and backward fall passed\n";
}
