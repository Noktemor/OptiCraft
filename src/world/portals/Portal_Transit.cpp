#include "world/portals/Portal_Transit.h"

#include "utils/configs/Config_World.h"
#include <iomanip>
#include <istream>
#include <ostream>

namespace {
constexpr char format[] = "OCPORTAL1";
bool valid_position(glm::ivec3 p) noexcept {
    // Оставляем место для геометрии рамки и проб соседних клеток.
    constexpr int limit = 32'000'000;
    return p.x >= -limit && p.x <= limit && p.z >= -limit && p.z <= limit &&
        p.y >= Config::world_min_y && p.y <= Config::world_max_y;
}
}

void Portal_Transit::begin_arrival(bool via_portal, std::optional<Site> linked) noexcept {
    m_arrival.reset();
    if (linked) m_arrival = Arrival{Arrival_Stage::Verify_Exit, *linked, linked->origin};
    m_build_delay = 0.f;
    m_contact_time = 0.f;
    m_exit_locked = via_portal;
    m_landing = true;
    renew_cooldown();
}

void Portal_Transit::queue_return(Site site, glm::ivec3 search_origin) noexcept {
    site.origin.y = std::clamp(site.origin.y, Config::world_min_y + (site.end_portal ? 1 : 0),
                               Config::world_max_y - (site.end_portal ? 0 : 4));
    search_origin.y = std::clamp(search_origin.y, Config::world_min_y, Config::world_max_y);
    m_arrival = Arrival{Arrival_Stage::Build_Return, site, search_origin};
    m_build_delay = 1.f;
}

bool Portal_Transit::build_due(float dt) noexcept {
    if (!m_arrival || m_arrival->stage != Arrival_Stage::Build_Return) return false;
    m_build_delay -= dt;
    if (m_build_delay > 0.f) return false;
    // Неуспешная попытка не снимает обязательство; ждём нужные чанки.
    m_build_delay = .5f;
    return true;
}

void Portal_Transit::write(std::ostream& out, const std::string& dimension) const {
    out << format << ' ' << std::quoted(dimension) << ' ' << int(m_exit_locked) << ' '
        << (m_arrival ? int(m_arrival->stage) : 0);
    if (m_arrival) {
        const auto& site = m_arrival->site;
        out << ' ' << site.origin.x << ' ' << site.origin.y << ' ' << site.origin.z
            << ' ' << int(site.along_z) << ' ' << int(site.end_portal)
            << ' ' << m_arrival->search_origin.x << ' ' << m_arrival->search_origin.y
            << ' ' << m_arrival->search_origin.z;
    }
    out << '\n';
}

bool Portal_Transit::read(std::istream& in, const std::string& expected_dimension) {
    std::string magic, dimension;
    int locked = 0, stage = 0;
    if (!(in >> magic >> std::quoted(dimension) >> locked >> stage) ||
        magic != format || dimension != expected_dimension ||
        (locked != 0 && locked != 1) || stage < 0 || stage > 2) return false;

    Portal_Transit staged;
    staged.m_exit_locked = locked != 0;
    if (stage) {
        Site site;
        glm::ivec3 center;
        int along = 0, end = 0;
        if (!(in >> site.origin.x >> site.origin.y >> site.origin.z >> along >> end
                 >> center.x >> center.y >> center.z) ||
            (along != 0 && along != 1) || (end != 0 && end != 1) ||
            !valid_position(site.origin) || !valid_position(center)) return false;
        site.along_z = along != 0;
        site.end_portal = end != 0;
        if (stage == int(Arrival_Stage::Build_Return)) {
            const int min_y = site.origin.y - (site.end_portal ? 1 : 0);
            const int max_y = site.origin.y + (site.end_portal ? 0 : 4);
            if (min_y < Config::world_min_y || max_y > Config::world_max_y) return false;
            staged.queue_return(site, center);
        } else {
            staged.m_arrival = Arrival{Arrival_Stage::Verify_Exit, site, center};
        }
        staged.wait_for_landing();
        staged.renew_cooldown();
    }
    in >> std::ws;
    if (!in.eof() || in.bad()) return false;
    *this = staged;
    return true;
}
