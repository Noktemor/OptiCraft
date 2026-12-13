void Dropped_Item_Manager::reference(Dropped_Item& item, float delta_time, const Chunk_Manager& chunk_manager) {
    // Оказался внутри твёрдого блока (например, игрок поставил блок прямо на предмет) —
    // выталкиваем вверх, иначе он застрял бы в стене навсегда.
    if (collides_at(item.position, chunk_manager)) {
        for (int i = 0; i < 8 && collides_at(item.position, chunk_manager); ++i) {
            item.position.y += 0.25f;
        }
        item.velocity = glm::vec3(0.0f);
    }

    const Block_Types block_at_center = chunk_manager.get_block_world(
        static_cast<int>(std::floor(item.position.x)),
        static_cast<int>(std::floor(item.position.y + k_half)),
        static_cast<int>(std::floor(item.position.z)));
    const bool in_liquid = get_block_props(block_at_center).state == Block_State::Liquid;

    if (in_liquid) {
        // В воде предмет медленно всплывает и почти не скользит.
        item.velocity.y += (1.2f - item.velocity.y) * std::min(1.0f, 4.0f * delta_time);
        const float water_drag = std::exp(-3.0f * delta_time);
        item.velocity.x *= water_drag;
        item.velocity.z *= water_drag;
    } else {
        item.velocity.y = std::max(Config::mob_max_fall_speed,
                                   item.velocity.y + Config::mob_gravity * delta_time);
        // Трение: по земле предмет быстро останавливается, в воздухе почти не тормозит.
        const float drag = std::exp(-(item.on_ground ? 10.0f : 0.4f) * delta_time);
        item.velocity.x *= drag;
        item.velocity.z *= drag;
    }
    if (std::abs(item.velocity.x) < 0.01f) item.velocity.x = 0.0f;
    if (std::abs(item.velocity.z) < 0.01f) item.velocity.z = 0.0f;

    // Быстро падающий предмет за один кадр может пролететь несколько блоков и «просочиться»
    // сквозь тонкий пол — двигаем его подшагами не длиннее ~0.2 блока.
    const float max_move = std::max({std::abs(item.velocity.x), std::abs(item.velocity.y),
                                     std::abs(item.velocity.z)}) * delta_time;
    const int steps = std::clamp(static_cast<int>(std::ceil(max_move / 0.2f)), 1, 12);
    const float h = delta_time / static_cast<float>(steps);

    bool touched_ground = false;
    for (int i = 0; i < steps; ++i) {
        glm::vec3 target = item.position;
        target.x += item.velocity.x * h;
        if (collides_at(target, chunk_manager)) item.velocity.x = 0.0f; else item.position.x = target.x;

        target = item.position;
        target.z += item.velocity.z * h;
        if (collides_at(target, chunk_manager)) item.velocity.z = 0.0f; else item.position.z = target.z;

        target = item.position;
        target.y += item.velocity.y * h;
        if (collides_at(target, chunk_manager)) {
            if (item.velocity.y < 0.0f) touched_ground = true;
            item.velocity.y = 0.0f;
        } else {
            item.position.y = target.y;
        }
    }
    item.on_ground = touched_ground;
}

