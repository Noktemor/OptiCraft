#pragma once
#include <glm/glm.hpp>
#include <string>
#include "world/blocks/Block_Types.h"

// Один слот инвентаря/хотбара для отрисовки: иконка (координаты UV в текстурном атласе) + имя.
struct Hud_Inventory_Slot {
    glm::vec4 icon_uv{0.0f}; // (u0, v0, u1, v1), см. Texture_Atlas::get_uv_coords — плоская иконка
    std::string name;
    int count = 0;     // >1 — рисуем число поверх иконки (стак ресурсов в Survival)
    bool empty = false; // true — пустой слот (Survival: ещё не собрано), иконка не рисуется
    float durability = -1.0f; // 0..1 остаток прочности инструмента; < 0 — не инструмент или целый (полоска не рисуется)
    bool enchanted = false; // purple trim in item slots
    // Блок рисуется как изометрический куб с тремя гранями (как в Minecraft); предметы и
    // растения («крестики») остаются плоскими и используют icon_uv.
    bool as_cube = false;
    bool as_stairs = false; // ступеньки имеют отдельную ступенчатую изометрическую форму
    bool as_slab = false;   // плита ниже обычного куба
    Block_Shape icon_shape = Block_Shape::None; // специальная объемная форма (плиты, двери, кровати, рычаги и факелы)
    glm::vec4 uv_cube_top{0.0f};
    glm::vec4 uv_cube_left{0.0f};   // левая видимая грань (у печи/сундука здесь лицевая сторона)
    glm::vec4 uv_cube_right{0.0f};
    glm::vec4 uv_cube_bottom{0.0f}; // материал третьего компонента (ручка рычага)
    bool wayfarer_compass = false;
    bool solar_clock = false;
    glm::vec4 icon_tint{1.0f}; // RGB pigment modulation for neutral leather icon; ordinary slots remain white.
};

