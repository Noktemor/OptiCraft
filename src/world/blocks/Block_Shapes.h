#ifndef OPTICRAFT_BLOCK_SHAPES_H
#define OPTICRAFT_BLOCK_SHAPES_H

// Геометрия блоков не-кубической формы (Block_Mesh_Type::Shaped). Блок — набор боксов в
// координатах внутри клетки [0,1]^3. Для большинства форм используется мешером
// и коллизией игрока; у двери мешер использует сплошную плоскость с вырезной текстурой.
//
//  * Slab: нижняя или верхняя половина клетки (Half_Block::upper_bit).
//  * Stairs: нижняя половина на всю клетку и верхняя половина со стороны, куда направлен meta
//    (Block_Meta::facing_*: -Z, +X, +Z, -X). Ступенька: со стороны "высокой" половины спуск на
//    полблока, дальше ещё полблока. Верхняя установка зеркалит боксы по высоте.

#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include "world/blocks/Block_Types.h"

struct Shape_Box {
    glm::vec3 lo{0.0f};
    glm::vec3 hi{1.0f};
};

// Заполняет out (до 16 боксов) и возвращает их число. Для Shape::None возвращает 0.
int shape_boxes(Block_Shape shape, uint8_t meta, Shape_Box out[16]);
// World meshing uses a single alpha-cutout slab for either door half. Physics
// and raycast keep the aperture boxes so an open window stays targetable through.
inline int shape_render_boxes(Block_Shape shape,uint8_t meta,Shape_Box out[16]) {
    return shape_boxes(shape,shape==Block_Shape::Door?uint8_t(meta&~8u):meta,out);
}

// Фигуры с точным хитбоксом (Button, Wire): луч прицела проходит мимо пустой части клетки, а подсветка
// рисуется по реальному боксу, а не по всей клетке.
inline bool shape_has_precise_hitbox(Block_Shape shape) {
    return shape != Block_Shape::None;
}

// Shape-specific persisted bit. Corner bits 2..4 are derived; water uses bit 7.
namespace Half_Block {
inline constexpr uint8_t upper_bit = 0x20u;
constexpr bool supported(Block_Shape shape) noexcept {
    return shape == Block_Shape::Slab || shape == Block_Shape::Stairs;
}
constexpr bool upper(uint8_t meta) noexcept { return (meta & upper_bit) != 0; }
// Clicking a floor puts the full half at the bottom; clicking a ceiling
// puts it at the top. A side face uses the actual hit height.
constexpr uint8_t placement(int face_y, float local_y) noexcept {
    return (face_y < 0 || (face_y == 0 && local_y > .5f)) ? upper_bit : 0u;
}
}

// Направление "высокой" стороны ступенек для meta: 0..3 (как Block_Meta::facing_*).
uint8_t stairs_high_side(uint8_t meta);

// Для Fence/Wall/Pane: биты 0..3 — подключения N,E,S,W. Один и тот же алгоритм
// применяется в GPU, raycast и физике (сосед может быть полнотелым кубом).
bool shapes_connect(Block_Shape own, Block_Shape neighbor, bool neighbor_full_cube);
uint8_t shape_connection_meta(Block_Shape own, bool north, bool east, bool south, bool west);

// Форма медного провода вычисляется из соседей без изменения сохранённых метаданных.
// Результат — компактный индекс на 8 бит: 81 напольная форма + 128 настенных.
// Четыре подъёма независимы и доступны мешерам, подсветке и прицеливанию.
uint8_t wire_shape_meta(uint8_t mount, const glm::ivec3& pos,
                        const std::function<Block_Types(glm::ivec3)>& type,
                        const std::function<uint8_t(glm::ivec3)>& meta);

// Противоположное направление (для установки: ступенька высокой стороной от игрока).
uint8_t opposite_facing(uint8_t meta);

// Вычисляет угол ступеньки по соседним ступенькам перед/за ней. Параметры содержат только
// наличие лестницы, её направление и половину; возвращает метаданные для shape_boxes().
uint8_t stairs_effective_meta(uint8_t meta, bool front_is_stairs, uint8_t front_meta,
                              bool back_is_stairs, uint8_t back_meta);

#endif //OPTICRAFT_BLOCK_SHAPES_H
