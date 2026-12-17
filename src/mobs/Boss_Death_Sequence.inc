// Включается из Boss.cpp, чтобы использовать ту же проверку корпуса и стен.
Boss_Tick_Result Boss::update_death(float dt, const Boss_Player_View& player,
                                  Chunk_Manager* chunks, Mob_Nav::System* navigation) {
    m_death_timer += dt;
    Boss_Tick_Result result;
    if (m_kind == Boss_Kind::Sun_Princess)
        result = update_solar_death(dt, player, chunks, navigation);
    else if (m_kind == Boss_Kind::Moon_Princess)
        update_lunar_death(dt, chunks);
    m_mob.update(dt);
    return result;
}

Boss_Tick_Result Boss::update_solar_death(float dt, const Boss_Player_View& player,
                                        Chunk_Manager* chunks, Mob_Nav::System* navigation) {
    using namespace Celestial_Death;
    if (m_death_finish_time >= 0.f) return {};
    m_death_timer=std::min(m_death_timer,solar_charge_seconds);
    if (player.alive) {
        const glm::vec3 target = player.position + glm::vec3(0.f, .24f, 0.f);
        const glm::vec3 delta = target - m_position;
        const float distance = glm::length(delta);
        face_towards(target);
        const float speed = 8.f + 8.f * ease(m_death_timer / solar_charge_seconds);
        // Не пролетаем сквозь цель или стены даже на максимальной скорости.
        if (distance > 1.15f) {
            const glm::vec3 to = m_position + delta * (std::min(speed * dt, distance - 1.15f) / distance);
            const glm::vec3 half_step = glm::mix(m_position, to, .5f);
            if (!chunks || (!body_blocked(*chunks, half_step, .70f, 3.8f) &&
                            !body_blocked(*chunks, to, .70f, 3.8f))) {
                m_position = to;
                m_mob.set_position(to);
            } else if (navigation) {
                fly_towards(dt, target, speed, chunks, navigation);
            }
        }
    }
    if (m_death_timer < solar_charge_seconds || !player.allow_solar_blast) return {};
    // Предлагаем взрыв владельцу мира. При неготовых чанках или
    // отказе записи снова предложим его в следующем тике, без выдачи лута.
    Boss_Tick_Result result;
    result.solar_death_blast = Solar_Blast{
        glm::ivec3(glm::floor(m_position + glm::vec3(0.f, 1.25f, 0.f))), player.night};
    return result;
}

void Boss::update_lunar_death(float dt, const Chunk_Manager* chunks) {
    using namespace Celestial_Death;
    if (m_death_finish_time >= 0.f) return;
    // Читаем землю под пятками, поясом и спиной, а не только под
    // исходной вертикальной позицией. Так тело может лечь на уступ.
    constexpr glm::vec3 support_points[] = {
        {-.18f, 0.f, -.05f}, {.18f, 0.f, -.05f},
        {-.39f, 1.32f, -.40f}, {.39f, 1.32f, -.40f},
        {-.34f, 2.17f, -.46f}, {.34f, 2.17f, -.46f},
        {0.f, 2.68f, -.30f}
    };
    const float yaw = glm::radians(m_mob.get_yaw_degrees());
    const glm::vec3 forward(std::sin(yaw), 0.f, std::cos(yaw));
    const glm::vec3 right(std::cos(yaw), 0.f, -std::sin(yaw));
    const auto point_at = [&](const glm::vec3& local, float root_y, float tilt) {
        const float angle = glm::radians(tilt);
        const float y = local.y - moon_pivot_y;
        const float z = local.z;
        const float local_depth = -y * std::sin(angle) + z * std::cos(angle);
        glm::vec3 point = m_position + right * local.x + forward * local_depth;
        point.y = root_y + moon_pivot_y + y * std::cos(angle) + z * std::sin(angle);
        return point;
    };
    float remaining = std::clamp(dt, 0.f, .25f);
    while (remaining > .00001f && m_death_finish_time < 0.f) {
        const float step = std::min(remaining, 1.f / 60.f);
        remaining -= step;
        const float old_angle = m_lunar_fall.backward_angle;
        const float next_y = m_position.y - m_lunar_fall.advance(step);
        float supported_y = next_y;
        std::optional<float> contact;
        for (const auto& local : support_points) {
            const auto next_point = point_at(local, next_y, m_lunar_fall.backward_angle);
            auto origin = next_point;
            origin.y = std::max(next_point.y, point_at(local, m_position.y, old_angle).y) + .04f;
            const auto floor = chunks ? Boss_Wave_Effect::ground_under(
                *chunks, origin, origin.y - next_point.y + .015f) : std::nullopt;
            if (!floor || *floor < next_point.y - .003f) continue;
            const float correction = next_y + *floor - next_point.y;
            if (correction >= supported_y - .003f) {
                supported_y = std::max(supported_y, correction);
                contact = *floor;
            }
        }
        m_position.y = supported_y;
        if (contact) {
            m_lunar_fall.downward_speed = 0.f;
            if (m_lunar_fall.backward_angle >= 90.f) {
                m_lunar_fall.settled_visual_y = m_position.y;
                m_position.y = *contact;
                m_death_finish_time = m_death_timer - remaining;
            }
        } else if (m_position.y <= static_cast<float>(Config::world_min_y) - 3.f) {
            // Для настоящей пустоты заканчиваем у нижней границы мира, а
            // не посреди воздуха по таймеру над обычным полом.
            m_position.y = static_cast<float>(Config::world_min_y);
            m_lunar_fall.settled_visual_y = m_position.y - (moon_pivot_y - .46f);
            m_lunar_fall.backward_angle = 90.f;
            m_death_finish_time = m_death_timer - remaining;
        }
    }
    auto visual = m_position;
    if (m_death_finish_time >= 0.f) visual.y = m_lunar_fall.settled_visual_y;
    m_mob.set_position(visual);
    m_mob.set_pitch_degrees(-m_lunar_fall.backward_angle);
}

void Boss::confirm_solar_blast() {
    if (m_kind==Boss_Kind::Sun_Princess && m_dying &&
        m_death_finish_time<0.f && m_death_timer>=Celestial_Death::solar_charge_seconds)
        m_death_finish_time=m_death_timer;
}

bool Boss::death_loot_ready() const {
    if (!m_dying) return false;
    if (m_kind == Boss_Kind::Sun_Princess) return m_death_finish_time >= 0.f;
    if (m_kind == Boss_Kind::Moon_Princess)
        return m_death_finish_time >= 0.f && m_death_timer - m_death_finish_time >= Celestial_Death::moon_settle_seconds;
    return true;
}

bool Boss::is_removable() const {
    if (!death_loot_ready()) return false;
    if (m_kind == Boss_Kind::Sun_Princess)
        return m_death_timer - m_death_finish_time >= Celestial_Death::solar_remain_seconds;
    if (m_kind == Boss_Kind::Moon_Princess)
        return m_death_timer - m_death_finish_time >= Celestial_Death::moon_settle_seconds + Celestial_Death::moon_remain_seconds;
    return m_death_timer >= 3.f;
}

std::optional<Celestial_Death::Solar_Light> Boss::solar_death_light() const {
    using namespace Celestial_Death;
    if (m_kind != Boss_Kind::Sun_Princess || !m_dying) return {};
    const float after = m_death_finish_time >= 0.f ? m_death_timer - m_death_finish_time : 0.f;
    const float intensity = light_intensity(m_death_timer, after);
    if (intensity <= 0.f) return {};
    return Solar_Light{m_position + glm::vec3(0.f, 1.6f, 0.f), solar_radius, intensity};
}
