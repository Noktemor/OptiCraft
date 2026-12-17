// Frozen pre-refactor reference algorithm; test-only.
void Chunk_Manager::relight_block_light_box(int x0, int y0, int z0, int x1, int y1, int z1) {
    const int nx = x1 - x0 + 1, ny = y1 - y0 + 1, nz = z1 - z0 + 1;
    auto at = [&](int x, int y, int z) {
        return (static_cast<size_t>(y - y0) * nz + static_cast<size_t>(z - z0)) * nx + static_cast<size_t>(x - x0);
    };
    auto in_box = [&](const Voxel_Cursor& c) {
        const int wx = c.cx * Config::chunk_size + c.lx;
        const int wy = c.cy * Config::chunk_height + c.ly;
        const int wz = c.cz * Config::chunk_size + c.lz;
        return wx >= x0 && wx <= x1 && wy >= y0 && wy <= y1 && wz >= z0 && wz <= z1;
    };

    // 1. Снимок прежних значений (чтобы потом найти реально изменившиеся клетки) и очистка куба.
    static thread_local std::vector<uint8_t> old_light;
    old_light.assign(static_cast<size_t>(nx) * ny * nz, 0);
    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* c, int cx, int cy, int cz, int xa, int xb, int ya, int yb, int za, int zb) {
            if (!c) return;
            const int bx = cx * Config::chunk_size, by = cy * Config::chunk_height, bz = cz * Config::chunk_size;
            for (int ly = ya; ly <= yb; ++ly)
                for (int lz = za; lz <= zb; ++lz)
                    for (int lx = xa; lx <= xb; ++lx) {
                        const uint8_t v = c->get_light(lx, ly, lz);
                        old_light[at(bx + lx, by + ly, bz + lz)] = v;
                        if (v) c->set_light(lx, ly, lz, 0);
                    }
        });

    Flat_Queue<Light_BFS_Node> queue;

    // 2a. Источники внутри куба.
    {
        const int cx0 = floor_div_chunk(x0, Config::chunk_size), cx1 = floor_div_chunk(x1, Config::chunk_size);
        const int cy0 = floor_div_chunk(y0, Config::chunk_height), cy1 = floor_div_chunk(y1, Config::chunk_height);
        const int cz0 = floor_div_chunk(z0, Config::chunk_size), cz1 = floor_div_chunk(z1, Config::chunk_size);
        for (int cy = cy0; cy <= cy1; ++cy)
            for (int cz = cz0; cz <= cz1; ++cz)
                for (int cx = cx0; cx <= cx1; ++cx) {
                    const auto it = m_light_sources.find({cx, cy, cz});
                    if (it == m_light_sources.end()) continue;
                    for (const uint16_t source : it->second) {
                        const glm::ivec3 world = light_source_world(cx, cy, cz, source);
                        if (world.x < x0 || world.x > x1 || world.y < y0 || world.y > y1 ||
                            world.z < z0 || world.z > z1) continue;
                        seed_light_source(*this, world, queue);
                    }
                }
    }

    // 2b. Свет, входящий в куб снаружи: клетки сразу за гранью куба не менялись, их значения верны.
    auto inflow = [&](int wx, int wy, int wz) {
        if (wy < Config::world_min_y || wy > Config::world_max_y) return;
        const Voxel_Cursor c = cursor_at(*this, wx, wy, wz);
        if (!c.chunk) return;
        const uint8_t level = c.chunk->get_light(c.lx, c.ly, c.lz);
        if (level > 1) queue.push({c, level});
    };
    for (int y = y0; y <= y1; ++y) {
        for (int z = z0; z <= z1; ++z) { inflow(x0 - 1, y, z); inflow(x1 + 1, y, z); }
        for (int x = x0; x <= x1; ++x) { inflow(x, y, z0 - 1); inflow(x, y, z1 + 1); }
    }
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) { inflow(x, y0 - 1, z); inflow(x, y1 + 1, z); }

    // 3. Распространение. Клетки вне куба менялись бы только при неконсистентных данных, но
    // отметить их всё равно нужно.
    Light_Dirty_Set dirty;
    run_block_light_bfs(*this, queue, [&](const Voxel_Cursor& c) {
        if (!in_box(c)) dirty.note(c.cx, c.cy, c.cz, c.lx, c.ly, c.lz);
    });

    // 4. Что изменилось внутри куба — те чанки и пересобираем.
    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* c, int cx, int cy, int cz, int xa, int xb, int ya, int yb, int za, int zb) {
            if (!c) return;
            const int bx = cx * Config::chunk_size, by = cy * Config::chunk_height, bz = cz * Config::chunk_size;
            for (int ly = ya; ly <= yb; ++ly)
                for (int lz = za; lz <= zb; ++lz)
                    for (int lx = xa; lx <= xb; ++lx) {
                        if (c->get_light(lx, ly, lz) != old_light[at(bx + lx, by + ly, bz + lz)]) {
                            dirty.note(cx, cy, cz, lx, ly, lz);
                        }
                    }
            c->compact_light();   // выровнявшийся свет снова занимает 1 байт, а не 32 КБ
        });
    for (const glm::ivec3& key : dirty.chunks) {
        if (Chunk* chunk = get_chunk(key.x, key.y, key.z)) chunk->mark_light_dirty();
    }
}
