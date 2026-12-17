#include "mobs/Boss_State_Save.h"
#include "mobs/Celestial_Boss_Rules.h"
#include "mobs/Moon_Blade_Contact.h"
#include <cstdlib>
#include <iostream>

namespace {
void check(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}
}

int main() {
    using namespace Celestial_Boss_Rules;
    const std::array<float, 4> original{45.f, 0.f, 11.f, 45.f};
    std::array<float, 4> reserve{45.f, 0.f, 22.5f, 45.f};
    check(alive_count(original) == 3 && alive_count(reserve) == 3, "Неверное число щитов");
    check(damage_satellite(reserve, 0, moon_shield_damage(36.f, true)), "Дневной щит не принимает урон");
    check(reserve[0] == 22.5f, "36 урона должно снять половину дневного щита");
    check(damage_satellite(reserve, 0, moon_shield_damage(22.5f, false)), "Ночной урон не принят");
    check(!damage_satellite(reserve, 0, moon_shield_damage(100.f, true)), "Разбитый щит не должен оживать");
    check(moon_retime_attack(0, false, true) == 0, "Рассвет сдвинул начало паузы");
    check(moon_retime_attack(34, false, true) < 24, "Рассвет пропустил начало предупреждения");
    check(moon_retime_attack(35, false, true) == 24, "Потеря начала предупреждения");
    check(moon_retime_attack(52, false, true) == 41, "Потеря фазы предупреждения на рассвете");
    check(moon_retime_attack(41, true, false) == 52, "Потеря фазы предупреждения на закате");
    check(moon_retime_attack(42, true, true) == 42, "Пересчёт без смены времени суток");

    Boss_State_Save::Boss_Record record;
    record.kind = 3;
    record.name = "Луна";
    record.health = 300;
    record.parts = original;
    record.moon_shields = Boss_State_Save::Moon_Shield_Record{reserve, true};
    std::stringstream current;
    Boss_State_Save::write(current, record);
    Boss_State_Save::Boss_Record loaded;
    check(Boss_State_Save::read(current, loaded), "Новый формат сохранения не читается");
    check(loaded.moon_shields && loaded.moon_shields->daytime && loaded.moon_shields->reserves == reserve,
          "Потеря дневных щитов при загрузке");
    check(loaded.parts == original, "Потеря постоянных щитов при загрузке");

    record.moon_shields.reset();
    std::stringstream legacy;
    Boss_State_Save::write(legacy, record);
    check(Boss_State_Save::read(legacy, loaded) && !loaded.moon_shields, "Старый формат перестал читаться");

    for (const char* suffix : {" M 1 3 2 1", " M 2 3 2 1 0", " M 1 -1 2 1 0",
                               " M 1 0 2 1 46", " M 1 0 2 1 0 garbage", " X 1 0 2 1 0"}) {
        auto line = legacy.str();
        line.pop_back();
        std::stringstream damaged(line + suffix);
        check(!Boss_State_Save::read(damaged, loaded), "Ошибочное состояние дневных щитов принято");
    }

    using namespace Moon_Blade_Contact;
    const std::array<Vec3,3> vertices{{{-.5f, -.5f, 0}, {.5f, -.5f, 0}, {0, .5f, 0}}};
    const std::array<uint32_t,3> indices{0, 1, 2};
    const auto blade = build(std::span<const Vec3>(vertices), std::span<const uint32_t>(indices),
        .58f, 0.f, [](Vec3 position){ return position; });
    const Vec3 delta{0, 0, 1.05f}; // 21 блок/с при 20 тиках/с
    const oa::Translating_Box wall{{-.1f,-.2f,.3f}, {.1f,.2f,.4f}, {}};
    const oa::Translating_Box player{{-.1f,-.2f,.6f}, {.1f,.2f,.8f}, {}};
    const oa::Translating_Box dodging{{-.1f,-.2f,.6f}, {.1f,.2f,.8f}, {1.f,0.f,0.f}};
    const float hit = first_contact(blade, {}, delta, player);
    check(std::isfinite(hit), "Быстрое копьё прошло сквозь игрока");
    check(first_contact(blade, {}, delta, wall) < hit, "Копьё миновало стену перед игроком");
    check(!std::isfinite(first_contact(blade, {}, delta, dodging)), "Увернувшийся игрок всё равно получил удар");
}
