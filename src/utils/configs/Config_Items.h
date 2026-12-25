#pragma once


namespace Config {
    // --- Выпавшие предметы ---------------------------------------------------------------
    // Обычная стопка и сфера опыта живут пять минут загруженной симуляции.
    constexpr float dropped_item_lifetime = 300.0f;
    // Летящий снаряд и стрела на кнопке сохраняют прежний срок владельца.
    constexpr float dropped_projectile_lifetime = 120.0f;
    // Сразу после выпадения предмет нельзя подобрать (как в Minecraft, 10 тиков).
    constexpr float dropped_item_pickup_delay = 0.5f;
    // Сторона хитбокса-куба предмета, блоков.
    constexpr float dropped_item_size = 0.25f;
    // Радиус подбора по горизонтали от центра игрока, блоков.
    constexpr float dropped_item_pickup_radius = 1.1f;
    // Скорость вращения на земле, рад/с (~ 1 оборот за 4 с).
    constexpr float dropped_item_spin_speed = 1.6f;
    // Предметы одного типа ближе этого расстояния сливаются в один стак.
    constexpr float dropped_item_merge_radius = 0.7f;
    // Ограничение только летящих снарядов; обычные ресурсы не вытесняются.
    constexpr int dropped_projectile_max_count = 300;

}
