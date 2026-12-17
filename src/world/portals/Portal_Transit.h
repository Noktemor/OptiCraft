#pragma once
#include <algorithm>
#include <glm/vec3.hpp>
#include <iosfwd>
#include <optional>
#include <string>

class Portal_Transit {
public:
    struct Site {
        glm::ivec3 origin{0};
        bool along_z = false;
        bool end_portal = false;
        const std::string& type() const {
            static const std::string nether = "nether", end = "end";
            return end_portal ? end : nether;
        }
    };
    enum class Arrival_Stage { Verify_Exit = 1, Build_Return = 2 };
    struct Arrival {
        Arrival_Stage stage;
        Site site;
        // Центр поиска существующего портала фиксируется при прибытии.
        // Движение игрока и перезапуск не подменяют точку назначения.
        glm::ivec3 search_origin{0};
    };

    void clear() noexcept { *this = Portal_Transit{}; }
    void begin_arrival(bool via_portal, std::optional<Site> linked = {}) noexcept;
    void queue_return(Site site, glm::ivec3 search_origin) noexcept;
    const std::optional<Arrival>& arrival() const noexcept { return m_arrival; }
    void finish_arrival_work() noexcept { m_arrival.reset(); }
    bool build_due(float dt) noexcept;

    void queue_command(Site site) noexcept { m_command = site; }
    const std::optional<Site>& command() const noexcept { return m_command; }
    void finish_command() noexcept { m_command.reset(); }
    const std::string& command_type() const {
        static const std::string empty;
        return m_command ? m_command->type() : empty;
    }

    bool landing() const noexcept { return m_landing; }
    void wait_for_landing() noexcept { m_landing = true; }
    void protect_recovered_landing() noexcept { m_landing = true; m_exit_locked = true; reject_travel(); }
    void landed() noexcept { m_landing = false; }
    void tick_cooldown(float dt) noexcept { m_cooldown = std::max(0.f, m_cooldown - dt); }
    void renew_cooldown() noexcept { m_cooldown = 2.f; }
    void outside_portal() noexcept { m_exit_locked = false; m_contact_time = 0.f; }
    void reject_travel() noexcept { m_contact_time = 0.f; renew_cooldown(); }
    bool can_enter() const noexcept { return !m_exit_locked && m_cooldown <= 0.f; }
    void clear_contact() noexcept { m_contact_time = 0.f; }
    bool first_contact() const noexcept { return m_contact_time == 0.f; }
    bool integrate_contact(float dt) noexcept { m_contact_time += dt; return m_contact_time >= .8f; }

    // Сюда входят только обязательства прибытия. Отладочная команда и
    // секундные таймеры не восстанавливаются как новые действия игрока.
    void write(std::ostream& out, const std::string& dimension) const;
    bool read(std::istream& in, const std::string& expected_dimension);

private:
    std::optional<Arrival> m_arrival;
    std::optional<Site> m_command;
    float m_build_delay = 0.f, m_cooldown = 0.f, m_contact_time = 0.f;
    bool m_landing = false, m_exit_locked = false;
};
