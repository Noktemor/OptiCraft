// Frozen pre-refactor reference algorithm; test-only.
void Chunk_Manager::relight_sky_light_box(int x0, int y0, int z0, int x1, int y1, int z1) {
    x0 = std::max(x0, std::numeric_limits<int>::min() + 16);
    x1 = std::min(x1, std::numeric_limits<int>::max() - 16);
    y0 = std::max(Config::world_min_y, y0);
    y1 = std::min(Config::world_max_y, y1);
    if (x0 > x1 || y0 > y1 || z0 > z1) return;

    const int nx = x1 - x0 + 1;
    const int ny = y1 - y0 + 1;
    const int nz = z1 - z0 + 1;
    auto at = [&](int x, int y, int z) {
        return (static_cast<size_t>(y - y0) * static_cast<size_t>(nz) +
                static_cast<size_t>(z - z0)) * static_cast<size_t>(nx) +
               static_cast<size_t>(x - x0);
    };
    auto in_box = [&](const Voxel_Cursor& c) {
        const int wx = c.cx * Config::chunk_size + c.lx;
        const int wy = c.cy * Config::chunk_height + c.ly;
        const int wz = c.cz * Config::chunk_size + c.lz;
        return wx >= x0 && wx <= x1 && wy >= y0 && wy <= y1 && wz >= z0 && wz <= z1;
    };

    // Снимок старого света нужен, чтобы помечать только чанки, в которых конечный свет
    // действительно поменялся. Само очищение не вызывает mesh rebuild.
    static thread_local std::vector<uint8_t> old_sky;
    old_sky.assign(static_cast<size_t>(nx) * static_cast<size_t>(ny) * static_cast<size_t>(nz), 0);
    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* chunk, int cx, int cy, int cz,
            int xa, int xb, int ya, int yb, int za, int zb) {
            if (!chunk) return;
            const int bx = cx * Config::chunk_size;
            const int by = cy * Config::chunk_height;
            const int bz = cz * Config::chunk_size;
            for (int ly = ya; ly <= yb; ++ly) {
                for (int lz = za; lz <= zb; ++lz) {
                    for (int lx = xa; lx <= xb; ++lx) {
                        const uint8_t value = chunk->get_sky_light(lx, ly, lz);
                        old_sky[at(bx + lx, by + ly, bz + lz)] = value;
                        if (value != 0) chunk->set_sky_light(lx, ly, lz, 0);
                    }
                }
            }
        });

    // Прямой солнечный свет восстанавливается из 2D heightmap. На каждый (x,z) ищется
    // только одна высота, а не выполняется повторный проход по блокам вверх от каждого
    // затронутого вокселя.
    static thread_local std::vector<int16_t> direct_top;
    direct_top.resize(static_cast<size_t>(nx) * static_cast<size_t>(nz));
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            direct_top[static_cast<size_t>(z - z0) * static_cast<size_t>(nx) +
                       static_cast<size_t>(x - x0)] = static_cast<int16_t>(sunlight_height_at(x, z));
        }
    }
    const bool has_sky = !m_world_generator || m_world_generator->get_dimension().has_sky_light;
    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* chunk, int cx, int cy, int cz,
            int xa, int xb, int ya, int yb, int za, int zb) {
            if (!chunk) return;
            const int by = cy * Config::chunk_height;
            for (int lz = za; lz <= zb; ++lz) {
                const int wz = cz * Config::chunk_size + lz;
                for (int lx = xa; lx <= xb; ++lx) {
                    const int wx = cx * Config::chunk_size + lx;
                    const int top = direct_top[static_cast<size_t>(wz - z0) * static_cast<size_t>(nx) +
                                               static_cast<size_t>(wx - x0)];
                    for (int ly = ya; ly <= yb; ++ly) {
                        const int wy = by + ly;
                        const uint8_t direct = (has_sky && wy > top) ? 15u : 0u;
                        if (direct != 0) chunk->set_sky_light(lx, ly, lz, direct);
                    }
                }
            }
        });

    const bool* sky_transparent = Block_Registry::get_instance().sky_transparent_table();
    Flat_Queue<Light_BFS_Node> queue;
    // Обычно пересчитывается коробка 31x31x31. Предварительное резервирование избавляет
    // BFS от серии мелких realloc во время первого распространения после правки блока.
    queue.data.reserve(std::min(old_sky.size(), static_cast<size_t>(32768)));
    static constexpr int hdx[4] = {1, -1, 0, 0};
    static constexpr int hdz[4] = {0, 0, 1, -1};
    auto try_seed = [&](const Voxel_Cursor& here, uint8_t level) {
        for (int d = 0; d < 4; ++d) {
            const Voxel_Cursor neighbor = step_cursor(here, hdx[d], 0, hdz[d], *this);
            if (!neighbor.chunk) continue;
            if (neighbor.chunk->get_sky_light(neighbor.lx, neighbor.ly, neighbor.lz) >= level - 1) continue;
            const Block_ID neighbor_id = static_cast<Block_ID>(
                neighbor.chunk->get_block(neighbor.lx, neighbor.ly, neighbor.lz));
            if (sky_transparent[neighbor_id]) {
                queue.push({here, level});
                return;
            }
        }
    };

    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* chunk, int cx, int cy, int cz,
            int xa, int xb, int ya, int yb, int za, int zb) {
            if (!chunk) return;
            for (int ly = ya; ly <= yb; ++ly) {
                for (int lz = za; lz <= zb; ++lz) {
                    for (int lx = xa; lx <= xb; ++lx) {
                        const uint8_t level = chunk->get_sky_light(lx, ly, lz);
                        if (level > 1) try_seed(Voxel_Cursor{cx, cy, cz, lx, ly, lz, chunk}, level);
                    }
                }
            }
        });

    // Сохранённый свет за границей коробки не очищался — он служит входящим источником.
    auto shell = [&](int wx, int wy, int wz, int dx, int dy, int dz) {
        if (wy < Config::world_min_y || wy > Config::world_max_y) return;
        const Voxel_Cursor from = cursor_at(*this, wx, wy, wz);
        if (!from.chunk) return;
        const uint8_t level = from.chunk->get_sky_light(from.lx, from.ly, from.lz);
        if (level <= 1) return;
        const Voxel_Cursor to = step_cursor(from, dx, dy, dz, *this);
        if (!to.chunk) return;
        const Block_ID id = static_cast<Block_ID>(to.chunk->get_block(to.lx, to.ly, to.lz));
        if (to.chunk->get_sky_light(to.lx, to.ly, to.lz) <
            Sky_Light_Rules::propagate(level, dy < 0, sky_transparent[id])) {
            queue.push({from, level});
        }
    };
    for (int y = y0; y <= y1; ++y) {
        for (int z = z0; z <= z1; ++z) {
            shell(x0 - 1, y, z, 1, 0, 0);
            shell(x1 + 1, y, z, -1, 0, 0);
        }
        for (int x = x0; x <= x1; ++x) {
            shell(x, y, z0 - 1, 0, 0, 1);
            shell(x, y, z1 + 1, 0, 0, -1);
        }
    }
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            shell(x, y0 - 1, z, 0, 1, 0);
            shell(x, y1 + 1, z, 0, -1, 0);
        }
    }

    Light_Dirty_Set dirty;
    while (!queue.empty()) {
        const Light_BFS_Node node = queue.front();
        queue.pop();
        if (node.level <= 1) continue;
        for (int d = 0; d < 6; ++d) {
            const Voxel_Cursor neighbor = step_cursor(node.at, k_dx6[d], k_dy6[d], k_dz6[d], *this);
            if (!neighbor.chunk) continue;
            const Block_ID id = static_cast<Block_ID>(
                neighbor.chunk->get_block(neighbor.lx, neighbor.ly, neighbor.lz));
            if (!sky_transparent[id]) continue;
            const uint8_t next = Sky_Light_Rules::propagate(node.level, k_dy6[d] < 0, sky_transparent[id]);
            if (next <= neighbor.chunk->get_sky_light(neighbor.lx, neighbor.ly, neighbor.lz)) continue;
            neighbor.chunk->set_sky_light(neighbor.lx, neighbor.ly, neighbor.lz, next);
            if (!in_box(neighbor)) {
                dirty.note(neighbor.cx, neighbor.cy, neighbor.cz,
                           neighbor.lx, neighbor.ly, neighbor.lz);
            }
            queue.push({neighbor, next});
        }
    }

    // Только фактически изменившийся свет в регионе и за его границей делает меш грязным.
    for_each_chunk_in_box(*this, x0, y0, z0, x1, y1, z1,
        [&](Chunk* chunk, int cx, int cy, int cz,
            int xa, int xb, int ya, int yb, int za, int zb) {
            if (!chunk) return;
            const int bx = cx * Config::chunk_size;
            const int by = cy * Config::chunk_height;
            const int bz = cz * Config::chunk_size;
            for (int ly = ya; ly <= yb; ++ly) {
                for (int lz = za; lz <= zb; ++lz) {
                    for (int lx = xa; lx <= xb; ++lx) {
                        if (chunk->get_sky_light(lx, ly, lz) != old_sky[at(bx + lx, by + ly, bz + lz)]) {
                            dirty.note(cx, cy, cz, lx, ly, lz);
                        }
                    }
                }
            }
            chunk->compact_light();
        });

    for (const glm::ivec3& pos : dirty.chunks) {
        if (Chunk* chunk = get_chunk(pos.x, pos.y, pos.z)) chunk->mark_light_dirty();
    }
}
