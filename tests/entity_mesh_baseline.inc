void Dropped_Item_Manager::build_mesh_before(std::vector<Chunk_Vertex>& out, const Chunk_Manager& chunk_manager) const {
    // Смещения копий в стаке (как в Minecraft: чем больше стак, тем «толще» кучка).
    static const glm::vec3 k_copy_offsets[3] = {
        glm::vec3(0.0f), glm::vec3(0.09f, 0.0f, 0.07f), glm::vec3(-0.08f, 0.0f, -0.09f)
    };

    for (const Dropped_Item& item : m_items) {
        if (item.stack.is_empty()) continue;
        const Block_Properties& props = get_block_props(item.stack.type);
        const bool sprite = draws_as_sprite(props);
        const float render_half = (sprite ? k_render_sprite : k_render_cube) * 0.5f;

        const float t = m_time + item.phase;
        const float yaw = t * Config::dropped_item_spin_speed;
        const float cos_yaw = std::cos(yaw);
        const float sin_yaw = std::sin(yaw);

        // Покачивание вверх-вниз, как в Minecraft (0 .. 0.08 блока над землёй).
        const float bob = item.thrown?0.f:0.04f + 0.04f * std::sin(t * 2.6f);
        glm::vec3 center = item.position + glm::vec3(0.0f, render_half + 0.02f + bob, 0.0f);
        float scale = 1.0f;

        if (item.collecting) {
            // Летит к игроку и уменьшается — визуальный «всасывающий» эффект подбора.
            const float k = std::clamp(item.collect_time / k_collect_duration, 0.0f, 1.0f);
            const glm::vec3 from = item.collect_from + glm::vec3(0.0f, render_half, 0.0f);
            center = glm::mix(from, m_collect_target, k * k);
            scale = 1.0f - 0.5f * k;
        }

        // Свет берём из клетки предмета; у не загруженного чанка вернётся 0 (рисуется тускло).
        const float light = static_cast<float>(chunk_manager.get_packed_light_world(
            static_cast<int>(std::floor(center.x)),
            static_cast<int>(std::floor(center.y)),
            static_cast<int>(std::floor(center.z))));

        const int copies = item.stack.count <= 1 ? 1 : (item.stack.count <= 16 ? 2 : 3);
        const float h = render_half * scale;

        for (int copy = 0; copy < copies; ++copy) {
            const glm::vec3 c = center + k_copy_offsets[copy];

            if(item.thrown&&item.stack.type==Block_Types::Arrow&&glm::length(item.velocity)>.001f){
                const auto axis=glm::normalize(item.velocity);const auto ref=std::abs(axis.y)>.9f?glm::vec3(1,0,0):glm::vec3(0,1,0);
                const auto u=glm::normalize(glm::cross(axis,ref));const auto v=glm::cross(axis,u);
                // The texture arrow runs diagonally from lower left to upper right.
                for(auto side:{u,v}){auto right=(axis+side)*.26f,up=(axis-side)*.26f;
                    emit_quad(out,c-right-up,c+right-up,c+right+up,c-right+up,glm::normalize(glm::cross(right,up)),props.uv_top,light);}
                continue;
            }
            if (sprite) {
                // Плоский двусторонний спрайт (GL_CULL_FACE на время рисования предметов выключен).
                const glm::vec3 right = rotate_y(glm::vec3(h, 0.0f, 0.0f), cos_yaw, sin_yaw);
                const glm::vec3 up(0.0f, h, 0.0f);
                const glm::vec3 normal = rotate_y(glm::vec3(0.0f, 0.0f, 1.0f), cos_yaw, sin_yaw);
                emit_quad(out, c - right - up, c + right - up, c + right + up, c - right + up,
                          normal, props.uv_top, light);
                continue;
            }

            auto P = [&](float x, float y, float z) {
                return c + rotate_y(glm::vec3(x, y, z) * h, cos_yaw, sin_yaw);
            };
            auto N = [&](float x, float y, float z) {
                return rotate_y(glm::vec3(x, y, z), cos_yaw, sin_yaw);
            };
            const glm::vec4& side = props.uv_side;
            emit_quad(out, P(-1,-1, 1), P( 1,-1, 1), P( 1, 1, 1), P(-1, 1, 1), N(0, 0, 1), side, light);
            emit_quad(out, P( 1,-1,-1), P(-1,-1,-1), P(-1, 1,-1), P( 1, 1,-1), N(0, 0,-1), side, light);
            emit_quad(out, P( 1,-1, 1), P( 1,-1,-1), P( 1, 1,-1), P( 1, 1, 1), N(1, 0, 0), side, light);
            emit_quad(out, P(-1,-1,-1), P(-1,-1, 1), P(-1, 1, 1), P(-1, 1,-1), N(-1,0, 0), side, light);
            emit_quad(out, P(-1, 1, 1), P( 1, 1, 1), P( 1, 1,-1), P(-1, 1,-1), N(0, 1, 0), props.uv_top, light);
            emit_quad(out, P(-1,-1,-1), P( 1,-1,-1), P( 1,-1, 1), P(-1,-1, 1), N(0,-1, 0), props.uv_bottom, light);
        }
    }
}

